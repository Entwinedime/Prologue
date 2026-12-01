"""Load the selected observation plugin only for a worker with an active session."""

import os
from pathlib import Path

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import read_json
from prologue.workers.registry import deactivate, entry


def install() -> None:
    """Register the installed framework observation plugin inside the native process selected by the worker."""

    session = os.environ.get("PROLOGUE_GRAPH_SESSION")
    if not session:
        return

    # The upstream plugin can load outside any capture, including a CPU-only worker.
    try:
        try:
            description = read_json(Path(session))
        except (OSError, ValueError) as error:
            raise ContractError(ErrorCode.UNSUPPORTED_ABI, "cannot read native activation session") from error
        entry("observation.plugin", description).install(description)
    except BaseException as error:
        deactivate(error)
        raise
