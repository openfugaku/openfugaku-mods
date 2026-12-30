"""JSON documents whose objects never repeat a key.

The standard reader keeps the last of two equal keys and drops the first
without a word; a hand-edited manifest with a repeated key then means
something other than what it says. Manifests are read here instead.
"""
from __future__ import annotations

import json
from pathlib import Path


class DuplicateKeyError(ValueError):
    def __init__(self, source, key: str):
        super().__init__(f"{source}: duplicate key {key!r}")
        self.source = source
        self.key = key


def loads(text: str | bytes, *, source) -> object:
    """Parse `text`, naming `source` when an object repeats a key."""
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise DuplicateKeyError(source, key)
            result[key] = value
        return result
    return json.loads(text, object_pairs_hook=unique)


def load(path: Path | str) -> object:
    path = Path(path)
    return loads(path.read_text(), source=path)
