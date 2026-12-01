"""Install process-wide native hooks at plugin load, or scope a replacement to one call."""

import sys
from collections.abc import Callable, Iterable, Iterator, Mapping
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from functools import partial, wraps
from inspect import getattr_static
from logging import getLogger
from types import ModuleType
from typing import Any, Literal

from prologue.integrations.frameworks.sglang.abi.native_patch import (
    activation,
    native_attribute,
    require,
    resolve_native,
    verify_loaded,
)
from prologue.integrations.frameworks.sglang.abi.registry import abi

_logger = getLogger(__name__)


@contextmanager
def _restoring() -> Iterator[ExitStack]:
    cleanup = ExitStack()
    try:
        yield cleanup
    except BaseException as primary:
        try:
            cleanup.close()
        except BaseException as failure:
            raise BaseExceptionGroup("hook operation and cleanup failed", [primary, failure]) from None
        raise
    else:
        cleanup.close()


@dataclass(frozen=True, slots=True)
class HookSpec:
    """Record the exact native symbol and the wrapper factory that owns its interception."""

    target: str
    callback: Callable
    mode: Literal["around", "replace"] = "around"

    def __post_init__(self) -> None:
        if self.mode not in {"around", "replace"} or not callable(self.callback):
            raise ValueError(f"invalid {self.mode} hook for {self.target}")
        if not all(part.isidentifier() for part in self.target.split(".")):
            raise ValueError(f"invalid native hook target {self.target!r}")


class HookTable:
    """Install the set of hooks supported by the selected upstream ABI as one profile."""

    def __init__(self, *specs: HookSpec) -> None:
        self.specs = specs

    @classmethod
    def group(cls, callbacks: Mapping[str, Callable]) -> "HookTable":
        return cls(*(HookSpec(target, callback) for target, callback in callbacks.items()))

    def install(self) -> None:
        with activation():
            profile = abi()
            require("native_hooks" in profile.capabilities,
                    f"native hooks are unavailable in revision {profile.revision}")
            registry = resolve_native(profile.symbols.hook_registry)
            modes = resolve_native(profile.symbols.hook_type)
            self.gate_registry(registry)
            verify_loaded()
            for spec in self.specs:
                target = profile.hook_paths.get(spec.target, spec.target)
                registry.register(target, self.gated(spec.callback), modes(spec.mode))
                registry._prologue_targets.add(target)

    @staticmethod
    def gate_registry(registry: Any) -> None:
        if "_prologue_targets" in vars(registry):
            return
        registry._prologue_targets = set()
        apply = native_attribute(registry, "apply_hooks")

        @wraps(apply)
        def guarded_apply() -> None:
            with activation():
                verify_loaded()
                required = registry._prologue_targets
                if required:
                    hooks = native_attribute(registry, "_hooks")
                    for target, callbacks in sorted(hooks.items(), key=registry._target_sort_key):
                        if target in registry._patched:
                            continue
                        if target in required:
                            resolve_native(target)
                            registry._apply_target(target, callbacks)
                            registry._patched.add(target)
                        else:
                            try:
                                registry._apply_target(target, callbacks)
                                registry._patched.add(target)
                            except Exception:
                                _logger.exception("Failed to apply foreign hooks to %s", target)
                else:
                    apply()
                missing = required - registry._patched
                require(not missing, f"native hooks failed to install: {', '.join(sorted(missing))}")
                verify_loaded()

        registry.apply_hooks = staticmethod(guarded_apply)

    @staticmethod
    def gated(callback: Callable[..., Any]) -> Callable[..., Any]:
        @wraps(callback)
        def guarded(*args: Any, **kwargs: Any) -> Any:
            verify_loaded()
            return callback(*args, **kwargs)
        return guarded

    @classmethod
    def around(cls, target: str, callback: Callable) -> None:
        cls(HookSpec(target, callback)).install()

    @classmethod
    def replace(cls, target: str, callback: Callable) -> None:
        cls(HookSpec(target, callback, "replace")).install()

    @staticmethod
    def apply(*, indexed: bool = False) -> None:
        with activation():
            verify_loaded()
            symbols = abi().symbols
            registry = resolve_native(symbols.hook_registry)
            if not indexed:
                registry.apply_hooks()
                verify_loaded()
                return

            module, name = symbols.hook_propagation.rsplit(".", 1)
            owner = resolve_native(module)
            propagate = native_attribute(owner, name)
            with _restoring() as restore:
                setattr(owner, name, ModuleAliases(propagate, registry._hooks))
                restore.callback(setattr, owner, name, propagate)
                registry.apply_hooks()
            verify_loaded()

    @staticmethod
    @contextmanager
    def scoped(instance: Any, *specs: HookSpec) -> Iterator[None]:
        with _restoring() as restore:
            with activation():
                verify_loaded()
                originals = [(spec, native_attribute(instance, spec.target)) for spec in specs]
                for spec, original in originals:
                    require(callable(original), f"missing native scoped hook {spec.target}")
                for spec, original in originals:
                    name = spec.target
                    local = vars(instance)
                    callback = spec.callback if spec.mode == "replace" else partial(spec.callback, original)
                    if name in local:
                        restore.callback(setattr, instance, name, local[name])
                    else:
                        restore.callback(delattr, instance, name)
                    setattr(instance, name, HookTable.gated(callback))
            yield


class ModuleAliases:
    """Index the native registry's identity-based propagation for one child startup."""

    def __init__(self, original_lookup: Callable, targets: Iterable[str]) -> None:
        self.original_lookup = original_lookup
        self.targets = tuple(target.split(".") for target in targets)
        self.modules = ()
        self.bindings = {}

    def loaded_targets(self) -> Iterator[Callable]:
        for parts in self.targets:
            for end in range(len(parts) - 1, 0, -1):
                owner = sys.modules.get(".".join(parts[:end]))
                if owner is None:
                    continue

                # Resolve an already loaded target without importing or invoking any descriptor.
                for name in parts[end:]:
                    owner = getattr_static(owner, name, None)
                if isinstance(owner, (staticmethod, classmethod)):
                    owner = owner.__func__
                if callable(owner):
                    yield owner
                break

    def refresh(self, original: Callable) -> None:
        modules = tuple(sys.modules.values())
        if modules == self.modules:
            return

        # Imports can add aliases to existing modules. Reindex the active objects when the module set changes.
        self.modules = modules
        self.bindings = {id(value): (value, []) for value in (*self.loaded_targets(), original)}
        for module in modules:
            if isinstance(module, ModuleType):
                for name, value in vars(module).copy().items():
                    if (binding := self.bindings.get(id(value))) is not None:
                        binding[1].append((module, name))

    def __call__(self, original: object, wrapper: Callable, source: object) -> int:
        if not callable(original):
            self.modules = ()
            return self.original_lookup(original, wrapper, source)

        self.refresh(original)
        binding = self.bindings.get(id(original))
        if binding is None:

            # Native resolution may produce a target that static lookup cannot see.
            self.modules = ()
            return self.original_lookup(original, wrapper, source)

        replaced = 0
        _, updated = self.bindings.setdefault(id(wrapper), (wrapper, []))
        for module, name in binding[1]:
            if module is source or vars(module).get(name) is not original:
                continue
            # A foreign module may expose a read-only property backed by a stale namespace entry.
            descriptor = getattr_static(type(module), name, None)
            if isinstance(descriptor, property) and descriptor.fset is None:
                continue
            setattr(module, name, wrapper)
            updated.append((module, name))
            replaced += 1

        if isinstance(source, ModuleType):
            updated.extend((source, name) for name, value in vars(source).items() if value is wrapper)
        return replaced
