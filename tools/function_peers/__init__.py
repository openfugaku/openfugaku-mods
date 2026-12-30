"""Build and read committed x70-to-target function peer slices.

Mod asset generators pair a named X70 function with its selected-firmware
counterpart.  PR CI has no family index, so each mod target keeps the checked
peer rows that pairing needs in a small plain-text slice.
"""
from __future__ import annotations

import csv
from functools import lru_cache
import hashlib
import json
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[2]
SLICE_NAME = "function-peers.generated.tsv"
STAMP_NAME = "function-peers.generated.json"
SCHEMA = 1
CORRECTIONS_NAME = "function-peers.corrections.tsv"
CORRECTION_FIELDS = ("reference_entry", "rejected_entry", "other_entry", "evidence")
REFERENCE = "x70-110"
FIELDS = ("reference_unit", "reference_entry", "other_unit", "other_entry")


class FunctionPeersError(RuntimeError):
    """A peer slice or stamp does not satisfy the documented contract."""


class FunctionPeer(NamedTuple):
    reference_unit: str
    reference_entry: int
    other_unit: str
    other_entry: int


def slice_path(entry) -> Path:
    from tools import stock_facts

    return stock_facts.firmware_file(entry, SLICE_NAME)


def stamp_path(entry) -> Path:
    return Path(entry["_dir"]) / STAMP_NAME


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


@lru_cache(maxsize=8)
def _index_sha256(path: str, mtime_ns: int, size: int) -> str:
    """The family index digest, without re-reading it for every target."""
    return _sha256(Path(path))


def _index_digest(path: Path) -> str:
    stat = path.stat()
    return _index_sha256(str(path), stat.st_mtime_ns, stat.st_size)


def _code_digests() -> dict[str, str]:
    names = ("tools/function_peers/__init__.py", "tools/function_peers/__main__.py",
             "tools/corpus.py")
    return {name: _sha256(ROOT / name) for name in names}


def read(entry) -> tuple[FunctionPeer, ...]:
    """One target's committed peers, sorted by reference entry and target."""
    path = slice_path(entry)
    if not path.is_file():
        raise FileNotFoundError(path)
    rows = []
    with path.open(newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        if tuple(reader.fieldnames or ()) != FIELDS:
            raise FunctionPeersError(f"{path}: unexpected columns {reader.fieldnames!r}")
        for row in reader:
            try:
                rows.append(FunctionPeer(row["reference_unit"], int(row["reference_entry"], 16),
                                         row["other_unit"], int(row["other_entry"], 16)))
            except (KeyError, TypeError, ValueError) as error:
                raise FunctionPeersError(f"{path}: malformed peer row") from error
    return tuple(rows)


def _render(rows) -> str:
    lines = ["\t".join(FIELDS)]
    for row in rows:
        lines.append(f"{row.reference_unit}\t{row.reference_entry:08x}\t{row.other_unit}\t{row.other_entry:08x}")
    return "\n".join(lines) + "\n"


def corrections(entry) -> tuple[tuple[int, int, int, str], ...]:
    """Hand-authored fixes to wrong index pairs: (reference, rejected, replacement, evidence).

    Each row drops the index pair (reference, rejected) and pairs the main-unit
    reference with the replacement, in the unit the index found the rejected entry
    in; the evidence names the strings or addresses that settle it.  An empty
    replacement only drops the pair."""
    path = Path(entry["_dir"]) / CORRECTIONS_NAME
    if not path.is_file():
        return ()
    rows = []
    with path.open(newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        if tuple(reader.fieldnames or ()) != CORRECTION_FIELDS:
            raise FunctionPeersError(f"{path}: unexpected columns {reader.fieldnames!r}")
        for row in reader:
            try:
                replacement = int(row["other_entry"], 16) if row["other_entry"] else -1
                rows.append((int(row["reference_entry"], 16), int(row["rejected_entry"], 16),
                             replacement, row["evidence"]))
            except (KeyError, TypeError, ValueError) as error:
                raise FunctionPeersError(f"{path}: malformed correction row") from error
    return tuple(rows)


def _apply_corrections(entry, result) -> list[FunctionPeer]:
    result = list(result)
    for reference, rejected, replacement, _ in corrections(entry):
        found = [row for row in result if (row.reference_unit, row.reference_entry,
                                           row.other_entry) == ("main", reference, rejected)]
        if len(found) != 1:
            raise FunctionPeersError(
                f"{entry['id']}: correction rejects {reference:08x}->{rejected:08x}, "
                "which the family index does not pair exactly once")
        result.remove(found[0])
        if replacement >= 0:
            result.append(found[0]._replace(other_entry=replacement))
    return result


def peers(entry, *, index=None) -> tuple[FunctionPeer, ...]:
    """The target's pairs with the X70 reference from the family index."""
    from tools import corpus

    index = index or corpus.open_index()
    result = []
    for pair in index.pairs(REFERENCE, entry["id"]):
        reference, other = pair["reference"], pair["other"]
        result.append(FunctionPeer(reference["unit"], reference["address"],
                                   other["unit"], other["address"]))
    result = _apply_corrections(entry, set(result))
    return tuple(sorted(set(result), key=lambda row: (row.reference_entry, row.other_unit, row.other_entry)))


def build(entry, *, index=None, index_path: Path | None = None) -> dict:
    """Write one target's peer slice and stamp; return the stamp."""
    from tools import corpus

    index_path = Path(index_path or corpus.INDEX)
    index = index or corpus.open_index(index_path)
    rows = peers(entry, index=index)
    path, stamp = slice_path(entry), stamp_path(entry)
    text = _render(rows)
    path.write_text(text)
    document = dict(schema=SCHEMA, reference=REFERENCE,
                    families_sha256=_index_digest(index_path),
                    code=_code_digests(), slice_sha256=hashlib.sha256(text.encode()).hexdigest())
    stamp.write_text(json.dumps(document, indent=2, sort_keys=True) + "\n")
    return document


def apply_corrections(entry) -> dict:
    """Apply the target's corrections to its committed slice and refresh the stamp.

    For a machine whose family index cannot reproduce the committed pairs; the stamp
    keeps the index digest the pairs came from.  A later `build` applies the same
    corrections to a fresh index, so both routes give the same slice."""
    stamp = stamp_path(entry)
    document = json.loads(stamp.read_text())
    rows = sorted(set(_apply_corrections(entry, read(entry))),
                  key=lambda row: (row.reference_entry, row.other_unit, row.other_entry))
    text = _render(rows)
    slice_path(entry).write_text(text)
    document.update(code=_code_digests(), slice_sha256=hashlib.sha256(text.encode()).hexdigest())
    stamp.write_text(json.dumps(document, indent=2, sort_keys=True) + "\n")
    return document


def check() -> None:
    """Verify every committed stamp and slice; compare the index when present."""
    from tools import firmware_registry
    from tools import corpus

    code = _code_digests()
    index_path = Path(corpus.INDEX)
    index_sha256 = _index_digest(index_path) if index_path.is_file() else None
    for firmware_id, entry in firmware_registry.entries().items():
        path, stamp_path_ = slice_path(entry), stamp_path(entry)
        if not path.is_file() and not stamp_path_.is_file():
            continue
        if not path.is_file() or not stamp_path_.is_file():
            raise FunctionPeersError(f"{firmware_id}: peer slice and stamp must both exist")
        document = json.loads(stamp_path_.read_text())
        if document.get("schema") != SCHEMA or document.get("code") != code:
            raise FunctionPeersError(f"{firmware_id}: peer stamp code inputs changed")
        if document.get("slice_sha256") != _sha256(path):
            raise FunctionPeersError(f"{firmware_id}: peer slice differs from its stamp")
        if index_sha256 is not None and document.get("families_sha256") != index_sha256:
            raise FunctionPeersError(
                f"{firmware_id}: family index changed; run python -m tools.function_peers build {firmware_id}")
