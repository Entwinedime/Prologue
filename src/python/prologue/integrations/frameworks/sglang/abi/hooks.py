"""Install process-wide native hooks at plugin load, or scope a replacement to one call."""

import sys
from collections.abc import Callable
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from functools import partial
from inspect import getattr_static
from types import ModuleType

from prologue.integrations.frameworks.sglang.abi.registry import abi, resolve


@dataclass(frozen=True, slots=True)
class HookSpec:
    """Record the exact native symbol and the wrapper factory that owns its interception."""

    target: str
    callback: Callable
    mode: str = "around"

    def __post_init__(self):
        if self.mode not in {"around", "replace"} or not callable(self.callback):
            raise ValueError(f"invalid {self.mode} hook for {self.target}")
        if not all(part.isidentifier() for part in self.target.split(".")):
            raise ValueError(f"invalid native hook target {self.target!r}")


class HookTable:
    """Install the set of hooks supported by the selected upstream ABI as one profile."""

    def __init__(self, *specs):
        self.specs = specs

    @classmethod
    def group(cls, callbacks):
        return cls(*(HookSpec(target, callback) for target, callback in callbacks.items()))

    def install(self):
        profile = abi()
        if "native_hooks" not in profile.capabilities:
            raise ValueError(f"native hooks are unavailable in revision {profile.revision}")
        registry = resolve(profile.symbols.hook_registry)
        modes = resolve(profile.symbols.hook_type)

        # Native plugin loading defers target imports until all plugins have registered.
        for spec in self.specs:
            target = profile.hook_paths.get(spec.target, spec.target)
            registry.register(target, spec.callback, modes(spec.mode))

    @classmethod
    def around(cls, target, callback):
        cls(HookSpec(target, callback)).install()

    @classmethod
    def replace(cls, target, callback):
        cls(HookSpec(target, callback, "replace")).install()

    @staticmethod
    def apply(*, indexed=False):
        symbols = abi().symbols
        registry = resolve(symbols.hook_registry)
        if not indexed:
            registry.apply_hooks()
            return

        module, name = symbols.hook_propagation.rsplit(".", 1)
        owner = resolve(module)
        propagate = getattr(owner, name)
        setattr(owner, name, ModuleAliases(propagate, registry._hooks))
        try:
            registry.apply_hooks()
        finally:
            setattr(owner, name, propagate)

    @staticmethod
    @contextmanager
    def scoped(instance, *specs):

        # Restoring an inherited method means removing the instance override.
        with ExitStack() as restore:
            for spec in specs:
                name = spec.target
                original = getattr(instance, name)
                local = vars(instance).get(name)
                inherited = name not in vars(instance)
                callback = spec.callback if spec.mode == "replace" else partial(spec.callback, original)
                setattr(instance, name, callback)

                if inherited:
                    restore.callback(delattr, instance, name)
                else:
                    restore.callback(setattr, instance, name, local)

            yield


class ModuleAliases:
    """Index the native registry's identity-based propagation for one child startup."""

    def __init__(self, original_lookup, targets):
        self.original_lookup = original_lookup
        self.targets = tuple(target.split(".") for target in targets)
        self.modules = ()
        self.bindings = {}

    def loaded_targets(self):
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

    def refresh(self, original):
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

    def __call__(self, original, wrapper, source):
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
            try:
                setattr(module, name, wrapper)
            except (AttributeError, TypeError):
                continue
            updated.append((module, name))
            replaced += 1

        if isinstance(source, ModuleType):
            updated.extend((source, name) for name, value in vars(source).items() if value is wrapper)
        return replaced
