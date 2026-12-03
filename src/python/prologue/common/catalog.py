"""Locate the shared performance vocabulary in a checkout or installed wheel."""

import json
import sys
from pathlib import Path
from typing import cast

from prologue.common.capture import JsonObject


def load_catalog_document(path: Path | None = None) -> JsonObject:
    if path is None:
        roots = Path(__file__).resolve().parents
        asset = Path("share/prologue/performance_catalog.json")
        candidates = (
            *(root / "src/shared" / asset.name for root in roots),
            *(root / asset for root in roots),
            Path(sys.prefix) / asset,
        )
        path = next((candidate for candidate in candidates if candidate.is_file()), None)
        if path is None:
            raise FileNotFoundError(asset)

    with path.open(encoding="utf-8") as source:
        return cast(JsonObject, json.load(source))
