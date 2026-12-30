"""Build, check and read the committed function-bound slices.

The contract is in ``tools/function_bounds/README.md``.  A slice holds the
``functions.tsv`` columns CI needs from every exported unit of one firmware;
the stamp records every input that can change those columns.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path
from typing import Iterable, Mapping, NamedTuple, Sequence



ROOT = Path(__file__).resolve().parents[2]
SLICE_NAME = "function-bounds.generated.tsv"
STAMP_NAME = "function-bounds.generated.json"
SCHEMA = 1
SLICE_COLUMNS = ("unit", "entry", "end", "name", "body_ranges", "segment", "thunk")
CORPUS_COLUMNS = ("entry", "end", "name", "body_ranges", "segment", "thunk")
LFS_POINTER_PREFIX = b"version https://git-lfs.github.com/spec/v1\n"


class FunctionBoundsError(RuntimeError):
    """A slice, stamp, or corpus export does not satisfy the documented contract."""


class FunctionBound(NamedTuple):
    """One row of a firmware's function-bound slice."""

    unit: str
    entry: int
    end: int
    name: str
    body_ranges: str
    segment: str
    thunk: bool


@dataclass(frozen=True)
class Artifact:
    path: Path
    size: int
    sha256: str


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _mapping_digest(mapping: Mapping[str, str]) -> str:
    return _sha256(json.dumps(dict(mapping), sort_keys=True).encode())


def _lfs_pointer_oid(path: Path) -> str | None:
    """The object SHA-256 in a Git LFS pointer, or None for ordinary content."""
    with path.open("rb") as stream:
        head = stream.read(256)
    if not head.startswith(LFS_POINTER_PREFIX):
        return None
    for line in head.decode("utf-8", "replace").splitlines():
        if line.startswith("oid sha256:"):
            oid = line.split(":", 1)[1].strip()
            if len(oid) == 64 and all(character in "0123456789abcdef" for character in oid):
                return oid
    raise FunctionBoundsError(f"{path}: malformed Git LFS pointer")


def object_sha256(path: Path) -> str:
    """The object's SHA-256, read from an LFS pointer when that is all there is.

    A materialized LFS file hashes to the pointer's object id, so a stamp is
    stable whether or not the LFS content has been fetched.
    """
    pointer = _lfs_pointer_oid(path)
    if pointer is not None:
        return pointer
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def database_digest(directory: Path, name: str) -> str:
    """A Ghidra project's digest, matching export_arm_corpus.project_digest."""
    directory = Path(directory)
    files = [directory / f"{name}.gpr"]
    files.extend(sorted((directory / f"{name}.rep").rglob("*")))
    digests = {str(path.relative_to(directory)): object_sha256(path)
               for path in files if path.is_file()}
    return _mapping_digest(digests)


def ghidra_version() -> str:
    """The release named by the pinned installer in tools/ci/ghidra.py."""
    from tools.ci import ghidra

    url, _, _ = ghidra.pinned_asset()
    name = ghidra.destination(url).name
    prefix, suffix = "ghidra_", "_PUBLIC"
    if not (name.startswith(prefix) and name.endswith(suffix)):
        raise FunctionBoundsError(f"{name}: unexpected pinned Ghidra directory name")
    return name[len(prefix):-len(suffix)]


def _load_entry(entry: Mapping[str, object] | str) -> dict:
    if isinstance(entry, str):
        from tools import firmware_registry

        return firmware_registry.load(entry)
    if "_dir" not in entry:
        raise FunctionBoundsError("firmware registry entry has no _dir")
    return dict(entry)


def _entry_dir(entry: Mapping[str, object]) -> Path:
    return Path(entry["_dir"])


def slice_path(entry: Mapping[str, object]) -> Path:
    """The slice a build reads: the committed one, or the published function ranges."""
    from tools import stock_facts

    return stock_facts.firmware_file(entry, SLICE_NAME)


def input_files(entry: Mapping[str, object]) -> tuple[Path, ...]:
    """What a build that reads function ranges declares: the slice, and the stamp of a committed one."""
    from tools import stock_facts

    return (slice_path(entry),) if stock_facts.selected() else (slice_path(entry), _entry_dir(entry) / STAMP_NAME)


def _relative(path: Path, root: Path) -> str:
    try:
        return path.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return path.as_posix()


def _unit_names(entry: Mapping[str, object]) -> tuple[str, ...]:
    from tools import firmware_registry

    return tuple(firmware_registry.unit_names(entry))


def located_units(entry: Mapping[str, object]) -> frozenset[str]:
    """Units that the firmware's published symbol rows name: every `facts.json` fact
    whose value holds a `symbols` mapping of located rows."""
    from tools import stock_facts

    path = stock_facts.firmware_file(entry, "facts.json")
    if not path.is_file():
        return frozenset()
    found = set()
    for item in json.loads(path.read_text()).get("facts", {}).values():
        value = item.get("value") if isinstance(item, dict) else None
        rows = value.get("symbols") if isinstance(value, dict) else None
        if isinstance(rows, dict):
            found.update(row["unit"] for row in rows.values()
                         if isinstance(row, dict) and isinstance(row.get("unit"), str))
    return frozenset(found)


def selected_units(entry: Mapping[str, object], *, mod_targets: Iterable[str] | None = None,
                   unit_names: Iterable[str] | None = None,
                   located: Iterable[str] | None = None) -> tuple[str, ...]:
    """Every unit of a mod target; otherwise main and each unit a published symbol row names.

    A located row is re-derived from the bounds of its unit, so a body that is
    not yet a mod target still ships the bounds its published rows rely on.
    """
    names = tuple(unit_names) if unit_names is not None else _unit_names(entry)
    if mod_targets is None:
        from tools.ci.inputs import mod_targets as targets

        mod_targets = targets()
    if entry["id"] in set(mod_targets):
        return names
    named = set(located_units(entry) if located is None else located)
    return tuple(unit for unit in names if unit == "main" or unit in named)


def _is_overlay(entry: Mapping[str, object], unit: str) -> bool:
    if unit == "main" or entry.get("unpack", {}).get("independent_streams"):
        return False
    raw = {spec["name"] for spec in entry.get("unpack", {}).get("raw_units", [])}
    return unit not in raw


def export_code_files(entry: Mapping[str, object], units: Sequence[str], *, root: Path = ROOT) -> dict[str, str]:
    """The exporter, its Ghidra scripts, and the unpacker that produced the input."""
    root = Path(root)
    names = ["tools/export_arm_corpus.py", "tools/index_arm_corpus.py", "tools/arm_corpus.py",
             "tools/X70Setup.java", "tools/X70CorpusExport.java"]
    if any(_is_overlay(entry, unit) for unit in units):
        names.extend(("tools/FirmwareOverlaySetup.java", "tools/FirmwareOverlayRepair.java"))
    unpack = entry.get("unpack", {})
    names.extend(unpack.get("tools", ()))
    names.extend(("tools/firmware_registry.py", "tools/prepared_inputs.py"))
    result = {}
    for name in dict.fromkeys(names):
        path = root / name
        if not path.is_file():
            raise FunctionBoundsError(f"export code input is missing: {name}")
        result[name] = object_sha256(path)
    return result


def name_files(entry: Mapping[str, object], units: Sequence[str], *, root: Path = ROOT) -> dict[str, str]:
    """Checked-in name files the exporter applies as function seeds."""
    root = Path(root)
    paths = []
    ledger = entry.get("paths", {}).get("ledger")
    if ledger:
        paths.append(root / ledger / "symbols.tsv")
    if entry["id"] == "x70-110" and "main" in units:
        paths.append(root / "decomp/app/symbols/00-corpus.txt")
    return {_relative(path, root): object_sha256(path) for path in paths if path.is_file()}


def ghidra_databases(entry: Mapping[str, object], units: Sequence[str], *, root: Path = ROOT) -> dict[str, str]:
    """Ghidra databases whose names the export copies.

    The X70 corpus is exported from the saved X70Mapped project so its names
    and boundaries stay the hand-recovered analysis rather than a fresh pass
    over the same ELF.  The other registered exports start from their ELF.
    """
    root = Path(root)
    if entry["id"] != "x70-110" or "main" not in units:
        return {}
    directory = root / "research/ghidra-project"
    return {"research/ghidra-project/X70Mapped": database_digest(directory, "X70Mapped")}


def stamp(entry: Mapping[str, object], units: Sequence[str] | None = None, *, root: Path = ROOT) -> dict:
    """The inputs that can change one firmware's slice."""
    entry = _load_entry(entry)
    units = tuple(selected_units(entry) if units is None else units)
    code = export_code_files(entry, units, root=root)
    return {
        "schema": SCHEMA,
        "firmware": entry["id"],
        "units": list(units),
        "source_sha256": entry["source"]["sha256"],
        "ghidra": ghidra_version(),
        "ghidra_databases": ghidra_databases(entry, units, root=root),
        "export_code": {"digest": _mapping_digest(code), "files": code},
        "name_files": name_files(entry, units, root=root),
    }


def _corpus_dir(entry: Mapping[str, object], unit: str, root: Path) -> Path:
    from tools import firmware_registry

    return firmware_registry.unit_path(entry, "corpus", unit)


def _export_command(entry: Mapping[str, object], unit: str) -> str:
    return (f"python tools/export_arm_corpus.py --firmware {entry['id']} "
            f"--unit {unit} --assembly-only")


def check_export(entry: Mapping[str, object], unit: str, *, root: Path = ROOT) -> dict:
    """Refuse a corpus export whose recorded provenance is not current."""
    entry = _load_entry(entry)
    root = Path(root)
    report_path = _corpus_dir(entry, unit, root) / "export.json"
    if not report_path.is_file():
        raise FunctionBoundsError(f"{entry['id']}:{unit}: no corpus export; run {_export_command(entry, unit)}")
    try:
        report = json.loads(report_path.read_text())
    except json.JSONDecodeError as error:
        raise FunctionBoundsError(f"{report_path}: invalid export provenance: {error}") from error
    label = f"{entry['id']}:{unit}"
    if report.get("status") != "complete":
        raise FunctionBoundsError(f"{label}: export status is {report.get('status')!r}; run {_export_command(entry, unit)}")
    if report.get("firmware_sha256") != entry["source"]["sha256"]:
        raise FunctionBoundsError(f"{label}: firmware source changed; run {_export_command(entry, unit)}")
    version = ghidra_version()
    if report.get("ghidra") != version:
        raise FunctionBoundsError(f"{label}: Ghidra {version} differs from the export's {report.get('ghidra')}; "
                                  f"run {_export_command(entry, unit)}")
    exporter = object_sha256(root / "tools/X70CorpusExport.java")
    if report.get("exporter_sha256") != exporter:
        raise FunctionBoundsError(f"{label}: tools/X70CorpusExport.java changed; run {_export_command(entry, unit)}")
    if _is_overlay(entry, unit):
        for key, name in (("overlay_setup_sha256", "tools/FirmwareOverlaySetup.java"),
                          ("overlay_repair_sha256", "tools/FirmwareOverlayRepair.java")):
            if report.get(key) != object_sha256(root / name):
                raise FunctionBoundsError(f"{label}: {name} changed; run {_export_command(entry, unit)}")
    tools = (report.get("corpus_tools") or {}).get("sha256", {})
    for name in ("export_arm_corpus.py", "index_arm_corpus.py", "arm_corpus.py"):
        if name in tools and tools[name] != object_sha256(root / "tools" / name):
            raise FunctionBoundsError(f"{label}: tools/{name} changed; run {_export_command(entry, unit)}")
    if entry["id"] == "x70-110" and unit == "main":
        database = database_digest(root / "research/ghidra-project", "X70Mapped")
        if report.get("analysis_snapshot_sha256") != database:
            raise FunctionBoundsError(f"{label}: research/ghidra-project/X70Mapped changed; "
                                      f"run {_export_command(entry, unit)}")
        source = report.get("source_project")
        expected = (root / "research/ghidra-project/X70Mapped.gpr").resolve()
        if not source or Path(source).resolve() != expected:
            raise FunctionBoundsError(f"{label}: export did not use research/ghidra-project/X70Mapped.gpr; "
                                      f"run {_export_command(entry, unit)}")
    return report


def _corpus_rows(entry: Mapping[str, object], unit: str, *, root: Path = ROOT) -> Iterable[tuple[str, ...]]:
    path = _corpus_dir(entry, unit, root) / "functions.tsv"
    if not path.is_file():
        raise FunctionBoundsError(f"{entry['id']}:{unit}: missing {path}; run {_export_command(entry, unit)}")
    with path.open(newline="") as stream:
        header = stream.readline().rstrip("\r\n").split("\t")
        missing = set(CORPUS_COLUMNS) - set(header)
        if missing:
            raise FunctionBoundsError(f"{path}: missing columns {', '.join(sorted(missing))}")
        positions = [header.index(column) for column in CORPUS_COLUMNS]
        for line in stream:
            fields = line.rstrip("\r\n").split("\t")
            if len(fields) != len(header):
                raise FunctionBoundsError(f"{path}: malformed TSV row for {unit}")
            yield tuple(fields[position] for position in positions)


def slice_data(entry: Mapping[str, object], units: Sequence[str] | None = None, *, root: Path = ROOT) -> bytes:
    """The uncompressed TSV for one firmware, sorted by unit then entry."""
    entry = _load_entry(entry)
    units = tuple(selected_units(entry) if units is None else units)
    rows = [(unit, *values) for unit in units for values in _corpus_rows(entry, unit, root=root)]
    rows.sort(key=lambda row: (row[0], int(row[1], 16)))
    text = "\t".join(SLICE_COLUMNS) + "\n"
    text += "".join("\t".join(row) + "\n" for row in rows)
    return text.encode()


def _atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f"{path.name}.{os.getpid()}.tmp")
    try:
        temporary.write_bytes(data)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def _committed(entry: Mapping[str, object]) -> tuple[dict, dict[str, list[tuple[str, ...]]]]:
    """The committed stamp and slice rows by unit."""
    directory = _entry_dir(entry)
    stamp_path, slice_path = directory / STAMP_NAME, directory / SLICE_NAME
    if not stamp_path.is_file() or not slice_path.is_file():
        raise FunctionBoundsError(f"{entry['id']}: a unit rebuild needs a committed slice; "
                                  f"run {_build_command(entry['id'])}")
    rows: dict[str, list[tuple[str, ...]]] = {}
    lines = slice_path.read_text().splitlines()
    if not lines or lines[0].split("\t") != list(SLICE_COLUMNS):
        raise FunctionBoundsError(f"{slice_path}: unexpected slice header")
    for line in lines[1:]:
        fields = tuple(line.split("\t"))
        if len(fields) != len(SLICE_COLUMNS):
            raise FunctionBoundsError(f"{slice_path}: malformed slice row")
        rows.setdefault(fields[0], []).append(fields)
    return json.loads(stamp_path.read_text()), rows


def _unit_rebuild(entry: Mapping[str, object], rebuild: Sequence[str], *, root: Path) -> tuple[bytes, dict]:
    """Slice and stamp after re-exporting only `rebuild`.

    Every other selected unit keeps its committed rows, and the stamp keeps
    its committed inputs because those rows were not regenerated; only its
    unit list changes. A later full build replaces both.
    """
    committed, rows = _committed(entry)
    requested = set(rebuild)
    names = _unit_names(entry)
    unknown = requested - set(names)
    if unknown:
        raise FunctionBoundsError(f"{entry['id']}: unknown unit {', '.join(sorted(unknown))}")
    units = tuple(unit for unit in names if unit in requested or unit in set(selected_units(entry)))
    kept = [unit for unit in units if unit not in requested]
    missing = [unit for unit in kept if unit not in (committed.get("units") or [])]
    if missing:
        raise FunctionBoundsError(f"{entry['id']}: the committed slice has no rows for "
                                  f"{', '.join(missing)}; rebuild them too")
    for unit in requested:
        check_export(entry, unit, root=root)
    selected = [row for unit in kept for row in rows.get(unit, [])]
    selected += [(unit, *values) for unit in units if unit in requested
                 for values in _corpus_rows(entry, unit, root=root)]
    selected.sort(key=lambda row: (row[0], int(row[1], 16)))
    text = "\t".join(SLICE_COLUMNS) + "\n" + "".join("\t".join(row) + "\n" for row in selected)
    return text.encode(), dict(committed, units=list(units))


def build_one(entry: Mapping[str, object] | str, units: Sequence[str] | None = None,
              *, root: Path = ROOT, rebuild: Sequence[str] | None = None) -> list[Artifact]:
    """Write one firmware's slice and stamp.

    With `rebuild`, only those units' rows come from their exports (see
    `_unit_rebuild`); `units` cannot be given with it.
    """
    entry = _load_entry(entry)
    if rebuild:
        if units is not None:
            raise FunctionBoundsError("a unit rebuild selects its own units")
        data, document = _unit_rebuild(entry, rebuild, root=root)
    else:
        units = tuple(selected_units(entry) if units is None else units)
        for unit in units:
            check_export(entry, unit, root=root)
        data = slice_data(entry, units, root=root)
        document = stamp(entry, units, root=root)
    stamp_bytes = (json.dumps(document, indent=2, sort_keys=True) + "\n").encode()
    directory = _entry_dir(entry)
    artifacts = [Artifact(directory / SLICE_NAME, len(data), _sha256(data)),
                 Artifact(directory / STAMP_NAME, len(stamp_bytes), _sha256(stamp_bytes))]
    _atomic_write(artifacts[0].path, data)
    _atomic_write(artifacts[1].path, stamp_bytes)
    return artifacts


def _format_artifact(artifact: Artifact) -> str:
    return f"{artifact.path}: {artifact.size} bytes, sha256 {artifact.sha256}"


def build(firmware_ids: Sequence[str], *, root: Path = ROOT,
          rebuild: Sequence[str] | None = None) -> list[Artifact]:
    """Build each named firmware and print the files it wrote."""
    if rebuild and len(firmware_ids) != 1:
        raise FunctionBoundsError("--unit rebuilds the units of one firmware")
    artifacts = []
    for firmware_id in firmware_ids:
        for artifact in build_one(firmware_id, root=root, rebuild=rebuild):
            print(_format_artifact(artifact))
            artifacts.append(artifact)
    return artifacts


def _changed_inputs(committed: Mapping[str, object], current: Mapping[str, object]) -> list[str]:
    changes = []
    if committed.get("schema") != current["schema"]:
        changes.append("stamp schema")
    if committed.get("firmware") != current["firmware"]:
        changes.append("firmware id")
    if committed.get("units") != current["units"]:
        changes.append(f"units (now {', '.join(current['units']) or 'none'})")
    if committed.get("source_sha256") != current["source_sha256"]:
        changes.append("firmware source SHA-256")
    if committed.get("ghidra") != current["ghidra"]:
        changes.append(f"pinned Ghidra version (now {current['ghidra']})")
    for key, current_value in current["ghidra_databases"].items():
        if (committed.get("ghidra_databases") or {}).get(key) != current_value:
            changes.append(f"Ghidra database {key}")
    for key in committed.get("ghidra_databases") or {}:
        if key not in current["ghidra_databases"]:
            changes.append(f"Ghidra database {key}")
    committed_code = (committed.get("export_code") or {}).get("files", {})
    current_code = current["export_code"]["files"]
    for key, value in current_code.items():
        if committed_code.get(key) != value:
            changes.append(f"export code {key}")
    for key in committed_code:
        if key not in current_code:
            changes.append(f"export code {key}")
    committed_names = committed.get("name_files") or {}
    for key, value in current["name_files"].items():
        if committed_names.get(key) != value:
            changes.append(f"name file {key}")
    for key in committed_names:
        if key not in current["name_files"]:
            changes.append(f"name file {key}")
    return changes


def _build_command(firmware_id: str) -> str:
    return f"python -m tools.function_bounds build {firmware_id}"


def check_one(entry: Mapping[str, object] | str, units: Sequence[str] | None = None,
              *, root: Path = ROOT) -> dict:
    """Fail when one firmware's committed stamp is out of date."""
    entry = _load_entry(entry)
    units = tuple(selected_units(entry) if units is None else units)
    directory = _entry_dir(entry)
    stamp_path = directory / STAMP_NAME
    if not stamp_path.is_file():
        raise FunctionBoundsError(f"{entry['id']}: missing {stamp_path.name}; run {_build_command(entry['id'])}")
    try:
        committed = json.loads(stamp_path.read_text())
    except json.JSONDecodeError as error:
        raise FunctionBoundsError(f"{stamp_path}: invalid stamp: {error}") from error
    current = stamp(entry, units, root=root)
    changes = _changed_inputs(committed, current)
    if changes:
        raise FunctionBoundsError(f"{entry['id']}: stamp is out of date: {', '.join(changes)}. "
                                  f"Run {_build_command(entry['id'])}")
    slice_path = directory / SLICE_NAME
    if not slice_path.is_file():
        raise FunctionBoundsError(f"{entry['id']}: missing {slice_path.name}; run {_build_command(entry['id'])}")
    return current


def all_firmwares() -> list[str]:
    from tools.ci.inputs import registered_firmware

    return list(registered_firmware())


def check(firmware_ids: Sequence[str] | None = None, *, root: Path = ROOT) -> int:
    """Check every stamp, reporting every stale firmware at once."""
    ids = list(all_firmwares() if firmware_ids is None else firmware_ids)
    errors = []
    for firmware_id in ids:
        try:
            check_one(firmware_id, root=root)
        except FunctionBoundsError as error:
            errors.append(str(error))
    if errors:
        raise FunctionBoundsError("\n".join(errors))
    return len(ids)


@lru_cache(maxsize=64)
def _slice_rows(path_text: str, mtime_ns: int, size: int) -> tuple[FunctionBound, ...]:
    path = Path(path_text)
    lines = path.read_text().splitlines()
    if tuple(lines[0].split("\t")) != SLICE_COLUMNS:
        raise FunctionBoundsError(f"{path}: unexpected slice columns")
    rows = []
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != len(SLICE_COLUMNS):
            raise FunctionBoundsError(f"{path}: malformed slice row")
        rows.append(FunctionBound(fields[0], int(fields[1], 16), int(fields[2], 16), fields[3],
                                  fields[4], fields[5], fields[6] == "true"))
    return tuple(rows)


def read(entry: Mapping[str, object] | str, unit: str) -> list[FunctionBound]:
    """Return one unit's rows from the firmware's committed slice."""
    entry = _load_entry(entry)
    path = slice_path(entry)
    if not path.is_file():
        raise FileNotFoundError(f"{path}: run {_build_command(entry['id'])}")
    status = path.stat()
    rows = _slice_rows(str(path), status.st_mtime_ns, status.st_size)
    return [row for row in rows if row.unit == unit]


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="python -m tools.function_bounds",
                                     description="Build, check or read function-bound slices.")
    commands = parser.add_subparsers(dest="command", required=True)
    build_parser = commands.add_parser("build", help="write slices and stamps from local corpus exports")
    build_parser.add_argument("firmware", nargs="+", help="registered firmware id")
    build_parser.add_argument("--unit", action="append", dest="units",
                              help="regenerate only this unit's rows and keep the other committed rows "
                                   "(repeatable; one firmware)")
    commands.add_parser("check", help="recompute every committed stamp")
    arguments = parser.parse_args(argv)
    try:
        if arguments.command == "build":
            build(arguments.firmware, rebuild=arguments.units)
        else:
            count = check()
            print(f"function bounds: {count} stamps current")
    except FunctionBoundsError as error:
        print(f"function_bounds: {error}", file=sys.stderr)
        return 1
    return 0
