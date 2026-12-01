"""Resolve a native entry in the framework and device domain declared by its image."""

from prologue.integrations.bindings import route

_activation_failure: BaseException | None = None


def deactivate(error: BaseException) -> None:
    global _activation_failure
    if _activation_failure is None:
        _activation_failure = error


def activation_failure() -> BaseException | None:
    return _activation_failure


def entry(component, job=None):
    selected = route()
    if job is not None:
        selected.require_job(job)
    return selected.framework_module(component)
