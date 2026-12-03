"""Install process-wide native hooks at plugin load, or scope a replacement to one call."""

import sys
from collections.abc import Callable, Iterator, Mapping
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from enum import StrEnum
from functools import partial
from inspect import getattr_static
from types import ModuleType
from typing import Any, Self

from .symbols import SYMBOLS, resolve


class HookMode(StrEnum):
    AROUND = "around"
    REPLACE = "replace"


@dataclass(frozen=True, slots=True)
class HookSpec:
    """Record the exact native symbol and the wrapper factory that owns its interception."""

    target: str
    callback: Callable
    mode: HookMode = HookMode.AROUND


class HookTable:
    """Register hooks on the pinned upstream ABI."""

    def __init__(self, *specs: HookSpec) -> None:
        self.specs = specs

    @classmethod
    def group(cls, callbacks: Mapping[str, Callable]) -> Self:
        return cls(*(HookSpec(target, callback) for target, callback in callbacks.items()))

    def install(self) -> None:
        registry = resolve(SYMBOLS.hook_registry)
        modes = resolve(SYMBOLS.hook_type)

        # Native plugin loading defers target imports until all plugins have registered.
        for spec in self.specs:
            registry.register(spec.target, spec.callback, modes(spec.mode))

    @classmethod
    def around(cls, target: str, callback: Callable) -> None:
        cls(HookSpec(target, callback)).install()

    @classmethod
    def replace(cls, target: str, callback: Callable) -> None:
        cls(HookSpec(target, callback, HookMode.REPLACE)).install()

    @staticmethod
    def apply(*, indexed: bool = False) -> None:
        registry = resolve(SYMBOLS.hook_registry)
        if not indexed:
            registry.apply_hooks()
            return

        module, name = SYMBOLS.hook_propagation.rsplit(".", 1)
        owner = resolve(module)
        propagate = getattr(owner, name)
        setattr(owner, name, ModuleAliases(propagate, registry._hooks))
        try:
            registry.apply_hooks()
        finally:
            setattr(owner, name, propagate)

    @staticmethod
    @contextmanager
    def scoped(instance: Any, *specs: HookSpec) -> Iterator[None]:
        # Restoring an inherited method means removing the instance override.
        with ExitStack() as restore:
            for spec in specs:
                name = spec.target
                original = getattr(instance, name)
                local = vars(instance).get(name)
                inherited = name not in vars(instance)
                callback = spec.callback if spec.mode == HookMode.REPLACE else partial(spec.callback, original)
                setattr(instance, name, callback)

                if inherited:
                    restore.callback(delattr, instance, name)
                else:
                    restore.callback(setattr, instance, name, local)

            yield


class ModuleAliases:
    """Index the native registry's identity-based propagation for one child startup."""

    def __init__(self, original_lookup: Callable[..., int], targets: Mapping[str, object]) -> None:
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

    def __call__(self, original: Any, wrapper: Callable, source: ModuleType | type) -> int:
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

        match source:
            case ModuleType():
                updated.extend((source, name) for name, value in vars(source).items() if value is wrapper)
        return replaced
