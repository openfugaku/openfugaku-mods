"""Registry-backed source, binding and stock identities for matching builds."""
from dataclasses import dataclass, replace
from functools import cached_property
import hashlib
import json
import os
from pathlib import Path
import re
from typing import NewType
from enum import StrEnum

if __package__:
    from . import build_cpu
else:
    from decomp.tools import build_cpu


FirmwareAddress = NewType("FirmwareAddress", int)
ByteCount = NewType("ByteCount", int)


class FunctionMatch(StrEnum):
    OK = "OK"
    NONMATCHING = "NONM"
    NOW_MATCHING = "NOWOK"
    DIFFERENT = "DIFF"
    UNVERIFIED = "UNVERIFIED"


class FirmwareId(str):
    def __new__(cls, value):
        if not isinstance(value, str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]*", value):
            raise ValueError(f"invalid firmware id: {value!r}")
        return super().__new__(cls, value)


class UnitId(str):
    def __new__(cls, value):
        if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", value):
            raise ValueError(f"invalid unit id: {value!r}")
        return super().__new__(cls, value)


class FunctionName(str):
    def __new__(cls, value):
        if not isinstance(value, str) or not re.fullmatch(r"(?:[A-Za-z_]\w*:)?[A-Za-z_]\w*", value):
            raise ValueError(f"invalid function name: {value!r}")
        return super().__new__(cls, value)

    @classmethod
    def from_section(cls, section: str):
        if not section.startswith(".text."):
            raise ValueError(f"not a function section: {section!r}")
        name, separator, scope = section[6:].partition("..")
        return cls(f"{scope}:{name}" if separator else name)

    @property
    def c_name(self):
        return FunctionName(self.rsplit(":", 1)[-1])


class Sha256(str):
    def __new__(cls, value):
        if not isinstance(value, str) or not re.fullmatch(r"[0-9a-f]{64}", value):
            raise ValueError(f"invalid SHA-256: {value!r}")
        return super().__new__(cls, value)


@dataclass(frozen=True)
class StockInput:
    unit_id: UnitId
    section: UnitId
    base: FirmwareAddress
    path: Path
    size: ByteCount
    sha256: Sha256

    def __post_init__(self):
        if (type(self.base) is not int or type(self.size) is not int
                or self.base < 0 or self.size <= 0 or self.base + self.size > 1 << 64):
            raise ValueError(f"invalid stock range: {self.unit_id}/{self.section}")

    def identity(self):
        # The registry names stock sections from the checkout root, so an
        # identity that a second checkout can compare spells the same file the
        # same way instead of carrying this checkout's absolute path.
        from tools import firmware_registry
        try:
            path = self.path.relative_to(firmware_registry.ROOT).as_posix()
        except ValueError:
            path = os.fspath(self.path)
        return dict(unit=self.unit_id, section=self.section, base=self.base,
                    path=path, size=self.size, sha256=self.sha256)


@dataclass(frozen=True)
class SourceFunctionRoots:
    source: Path
    functions: tuple[FunctionName, ...]
    sha256: Sha256

    def __post_init__(self):
        if (not isinstance(self.source, Path) or self.source.is_absolute()
                or not self.source.parts or ".." in self.source.parts
                or self.source.suffix != ".c"):
            raise ValueError(f"invalid root source path: {self.source}")
        if (not isinstance(self.functions, tuple)
                or any(not isinstance(name, FunctionName) for name in self.functions)
                or len(set(self.functions)) != len(self.functions)):
            raise ValueError(f"invalid function roots: {self.source}")
        if not isinstance(self.sha256, Sha256):
            raise ValueError(f"invalid root source hash: {self.source}")

    def identity(self):
        return dict(source=self.source.as_posix(), functions=sorted(self.functions), sha256=self.sha256)


@dataclass(frozen=True)
class BuildUnit:
    name: UnitId
    sources: str
    symbols: str
    stock: tuple[StockInput, ...]
    defines: str
    skip_unmapped: bool = False
    discard_unreferenced_data: bool = False
    explicit_function_roots: tuple[SourceFunctionRoots, ...] = ()

    def __post_init__(self):
        if not self.stock:
            raise ValueError(f"{self.name}: no executable stock inputs")
        ordered = sorted(self.stock, key=lambda item: item.base)
        for left, right in zip(ordered, ordered[1:]):
            if left.base + left.size > right.base:
                raise ValueError(f"{self.name}: overlapping stock units "
                                 f"{left.unit_id}/{left.section} and {right.unit_id}/{right.section}")
        identities = [(item.unit_id, item.section) for item in self.stock]
        if len(identities) != len(set(identities)):
            raise ValueError(f"{self.name}: duplicate stock unit/section identity")
        sources = [row.source for row in self.explicit_function_roots]
        if len(sources) != len(set(sources)):
            raise ValueError(f"{self.name}: duplicate root source")

    def configuration(self):
        return dict(sources=self.sources, symbols=self.symbols, defines=self.defines,
                    skip_unmapped=self.skip_unmapped,
                    discard_unreferenced_data=self.discard_unreferenced_data,
                    explicit_function_roots={row.source.as_posix(): row.functions
                                             for row in sorted(self.explicit_function_roots,
                                                               key=lambda row: row.source.as_posix())},
                    binaries=[(item.base, str(item.path)) for item in self.stock],
                    stock=[item.identity() for item in self.stock])


@dataclass(frozen=True)
class FunctionRange:
    unit_id: UnitId
    section: UnitId
    name: FunctionName
    address: FirmwareAddress
    size: ByteCount
    sha256: Sha256
    stock_sha256: Sha256

    def __post_init__(self):
        if (type(self.address) is not int or type(self.size) is not int
                or self.address < 0 or self.address % 4 or self.size <= 0 or self.size % 4
                or self.address + self.size > 1 << 64):
            raise ValueError(f"invalid contiguous ARM function range: {self.name}")

    def identity(self):
        return dict(unit=self.unit_id, section=self.section, name=self.name, address=self.address,
                    size=self.size, sha256=self.sha256, stock_sha256=self.stock_sha256)


@dataclass(frozen=True)
class BuildTarget:
    firmware_id: FirmwareId
    source_sha256: Sha256
    units: tuple[BuildUnit, ...]
    complete_symbol_index: bool
    requires_function_ranges: bool
    function_ranges: tuple[FunctionRange, ...] = ()
    architecture: str = "arm32"
    cpu: str = "exr2"

    @property
    def toolchain(self):
        return build_cpu.resolve(self.cpu).toolchain

    def __post_init__(self):
        if self.architecture not in ("arm32", "aarch64"):
            raise ValueError(f"unsupported matching-build architecture: {self.architecture}")
        limit = 1 << (64 if self.architecture == "aarch64" else 32)
        if any(stock.base + stock.size > limit for unit in self.units for stock in unit.stock):
            raise ValueError("stock mapping exceeds the target address space")

    def unit(self, name):
        identifier = UnitId(name)
        for unit in self.units:
            if unit.name == identifier:
                return unit
        raise ValueError(f"{self.firmware_id}: unknown build unit {name!r}")

    def identity(self, unit):
        selected = self.unit(unit)
        stocks = {(item.unit_id, item.section) for item in selected.stock}
        return dict(firmware=self.firmware_id, source_sha256=self.source_sha256,
                    unit=selected.name, architecture=self.architecture, cpu=self.cpu, toolchain=self.toolchain,
                    stock=[item.identity() for item in selected.stock],
                    requires_function_ranges=self.requires_function_ranges,
                    discard_unreferenced_data=selected.discard_unreferenced_data,
                    explicit_function_roots=[row.identity() for row in sorted(
                        selected.explicit_function_roots, key=lambda row: row.source.as_posix())],
                    function_ranges=[row.identity() for row in self.function_ranges
                                     if (row.unit_id, row.section) in stocks])

    @cached_property
    def _cache_keys(self):
        return {unit.name: hashlib.sha256(
            json.dumps(self.identity(unit.name), sort_keys=True).encode()).hexdigest()
            for unit in self.units}

    def cache_key(self, unit):
        selected = self.unit(unit)
        return self._cache_keys[selected.name]

    @cached_property
    def _function_ranges_by_address(self):
        indexed = {}
        for row in self.function_ranges:
            indexed.setdefault(row.address, []).append(row)
        return {address: tuple(rows) for address, rows in indexed.items()}

    def function_range(self, unit: UnitId, address: FirmwareAddress):
        selected = self.unit(unit)
        stocks = {(item.unit_id, item.section) for item in selected.stock}
        return next((row for row in self._function_ranges_by_address.get(address, ())
                     if (row.unit_id, row.section) in stocks), None)


def requested_firmware(arguments, environment):
    """Select the target before importing a build graph, without an X70 mapping."""
    import argparse
    parser = argparse.ArgumentParser(add_help=False)
    default_firmware = environment.get("DECOMP_FIRMWARE")
    if not default_firmware:
        for path in Path("out/decomp/sessions").glob("*/active.json"):
            default_firmware = path.parent.name
            break
    parser.add_argument("--firmware", default=default_firmware or "x70-110")
    return parser.parse_known_args(arguments)[0].firmware


def _boot_rom_unit(registry, entry) -> BuildUnit:
    ledger = f"firmwares/{entry['id']}/bootrom"
    record = json.loads((registry.ROOT / "decomp" / ledger / "rom.json").read_text())
    if record.get("firmware") != entry["id"]:
        raise ValueError(f"{entry['id']}: the boot ROM record belongs to a different firmware")
    name = UnitId("bootrom")
    stock = StockInput(name, name, FirmwareAddress(record["base"]), registry.in_place_boot_rom(entry),
                       ByteCount(record["size"]), Sha256(record["sha256"]))
    return BuildUnit(name, f"{ledger}/src", f"{ledger}/symbols", (stock,), f"-Isrc/{ledger}/src",
                     discard_unreferenced_data=True)


def resolve_target(firmware_id: FirmwareId, repository: Path) -> BuildTarget:
    identifier = FirmwareId(firmware_id)
    from tools import firmware_registry as registry, stock_facts
    try:
        entry = registry.load(identifier)
    except registry.RegistryError as error:
        raise ValueError(str(error)) from error

    def stock(mapped_unit, names=None):
        try:
            manifest = registry.mapped_manifest(entry, unit=mapped_unit, verify_sizes=False)
        except registry.RegistryError as error:
            raise ValueError(str(error)) from error
        sections = [section for section in manifest["sections"]
                    if section.get("executable", True) and (names is None or section["name"] in names)]
        if names is not None and {section["name"] for section in sections} != set(names):
            raise ValueError(f"{identifier}/{mapped_unit}: missing stock sections {names}")
        return tuple(StockInput(UnitId(mapped_unit), UnitId(section["name"]),
                                FirmwareAddress(registry.number(section["address"])), registry.ROOT / section["file"],
                                ByteCount(registry.number(section["size"])), Sha256(section["sha256"]))
                     for section in sections)

    cpu = build_cpu.for_firmware(entry)
    configured = entry.get("decomp", {}).get("build")
    if configured is not None:
        if configured.get("schema") != 1 or configured.get("requires_function_ranges") is not True:
            raise ValueError(f"{identifier}: configured builds require schema 1 and checked function ranges")
        if "toolchain" in configured:
            raise ValueError("compiler selection belongs to the CPU profile, not the firmware build")
        prefix = Path(registry.path(entry, "ledger")).relative_to(registry.ROOT / "decomp")
        units = []
        for name, values in configured["units"].items():
            source, symbols = Path(values["sources"]), Path(values["symbols"])
            if any(path.is_absolute() or ".." in path.parts for path in (source, symbols)):
                raise ValueError(f"{identifier}/{name}: source paths must stay inside its ledger")
            selected_stock = tuple(item for selection in values["stock"]
                                   for item in stock(selection["unit"], selection.get("sections")))
            units.append(BuildUnit(UnitId(name), (prefix / source).as_posix(), (prefix / symbols).as_posix(), selected_stock,
                                   values.get("defines", ""),
                                   discard_unreferenced_data=values.get("discard_unreferenced_data", True)))
        if not units or len({unit.name for unit in units}) != len(units):
            raise ValueError(f"{identifier}: unique nonempty build units required")
        return BuildTarget(identifier, Sha256(entry["source"]["sha256"]), tuple(units),
                           complete_symbol_index=False, requires_function_ranges=True,
                           architecture=cpu.architecture, cpu=cpu.identifier)
    if identifier == "x70-110":
        units = (
            BuildUnit(UnitId("kernel0"), "kernel/src", "kernel/kernel0.symbols.txt",
                      stock("main", ("kernel0",)), "-DKERNEL_CORE=0 -Isrc/kernel/src"),
            BuildUnit(UnitId("kernel1"), "kernel/src", "kernel/kernel1.symbols.txt",
                      stock("main", ("kernel1",)), "-DKERNEL_CORE=1 -Isrc/kernel/src", True),
            BuildUnit(UnitId("app"), "app", "app/symbols",
                      stock("main", ("section4", "section5", "overlay48", "overlay4a", "overlay4b")), "-Isrc/app"),
        )
        # The boot ROM is in no update file. Only its decompilation builds it, from a camera's copy.
        if stock_facts.selected() is None:
            units += (_boot_rom_unit(registry, entry),)
    elif identifier == "xm1-150":
        prefix = f"firmwares/{identifier}"
        raw_units = {item["name"] for item in entry["unpack"].get("raw_units", [])}
        app_units = [unit for unit in registry.unit_names(entry) if unit not in raw_units]
        units = (
            BuildUnit(UnitId("kernel0"), f"{prefix}/kernel0/src", f"{prefix}/symbols/kernel0.txt",
                      stock("kernel0"), f"-DKERNEL_CORE=0 -Isrc/{prefix}/kernel0/src",
                      discard_unreferenced_data=True),
            BuildUnit(UnitId("kernel1"), f"{prefix}/kernel1/src", f"{prefix}/symbols/kernel1.txt",
                      stock("kernel1"), f"-DKERNEL_CORE=1 -Isrc/{prefix}/kernel1/src",
                      discard_unreferenced_data=True),
            BuildUnit(UnitId("app"), f"{prefix}/app", f"{prefix}/symbols/app",
                      tuple(item for unit in app_units for item in stock(unit)), f"-Isrc/{prefix}/app",
                      discard_unreferenced_data=True),
        )
        units = load_source_function_roots(repository, identifier, units)
    else:
        raise ValueError(f"no matching-build configuration for {identifier}")
    return BuildTarget(identifier, Sha256(entry["source"]["sha256"]), units,
                       complete_symbol_index=identifier == FirmwareId("x70-110"),
                       requires_function_ranges=identifier == FirmwareId("xm1-150"),
                       architecture=cpu.architecture, cpu=cpu.identifier)


def load_source_function_roots(repository: Path, firmware: FirmwareId,
                               units: tuple[BuildUnit, ...]) -> tuple[BuildUnit, ...]:
    canonical = Path(repository) / "decomp/firmwares" / firmware
    path = canonical / "promotion.json"
    if not path.exists():
        return units
    try:
        document = json.loads(path.read_text())
        if type(document["schema"]) is not int or document["schema"] != 1 or document["firmware"] != firmware:
            raise ValueError("ownership belongs to a different firmware or schema")
        if not isinstance(document["files"], dict) or not isinstance(document["groups"], list):
            raise ValueError("invalid ownership files or groups")
        selected = {unit.name: unit for unit in units}
        roots = {unit.name: [] for unit in units}
        seen = set()
        for group in document["groups"]:
            unit = selected[UnitId(group["build_unit"])]
            raw_source = group["source"]
            if not isinstance(raw_source, str):
                raise ValueError("invalid owned source path")
            source = Path(raw_source)
            if (source.is_absolute() or ".." in source.parts or source.as_posix() != raw_source
                    or source.suffix != ".c"):
                raise ValueError(f"invalid owned source path: {raw_source}")
            source_path = canonical / source
            source_tree = Path(repository) / "decomp" / unit.sources
            if (not source_path.resolve().is_relative_to(source_tree.resolve())
                    or not source_tree.resolve().is_relative_to(canonical.resolve())):
                raise ValueError(f"owned source escapes build unit: {source}")
            relative = source_path.relative_to(source_tree)
            if raw_source in seen:
                raise ValueError(f"duplicate owned source: {source}")
            seen.add(raw_source)
            digest = Sha256(document["files"][raw_source])
            if hashlib.sha256(source_path.read_bytes()).hexdigest() != digest:
                raise ValueError(f"owned source hash mismatch: {source}")
            proven = group["proven_functions"]
            retained = group["retained_functions"]
            if not isinstance(proven, list) or not isinstance(retained, list):
                raise ValueError(f"invalid owned function lists: {source}")
            names = tuple(FunctionName(name) for name in proven)
            retained_names = tuple(FunctionName(name) for name in retained)
            if (not names or len(set(names)) != len(names)
                    or len(set(retained_names)) != len(retained_names)
                    or any(":" in name for name in (*names, *retained_names))
                    or not set(names).issubset(retained_names)):
                raise ValueError(f"invalid proven function identities: {source}")
            bindings = {}
            if not isinstance(group["function_bindings"], list):
                raise ValueError(f"invalid owned function bindings: {source}")
            for binding in group["function_bindings"]:
                name = FunctionName(binding["name"])
                address = binding["address"]
                if (name in bindings or type(address) is not int or address % 4
                        or not any(item.base <= address < item.base + item.size for item in unit.stock)):
                    raise ValueError(f"invalid owned function binding: {source}/{name}")
                bindings[name] = address
            for name in names:
                matches = [binding for binding in bindings
                           if binding == name or binding == f"{source.stem}:{name}"]
                if not matches or len({bindings[binding] for binding in matches}) != 1:
                    raise ValueError(f"missing or conflicting proven function binding: {source}/{name}")
            roots[unit.name].append(SourceFunctionRoots(relative, tuple(sorted(names)), digest))
        owned_sources = {name for name in document["files"] if Path(name).suffix == ".c"}
        if seen != owned_sources:
            raise ValueError("owned C files and root groups differ")
        return tuple(replace(unit, explicit_function_roots=tuple(sorted(
            roots[unit.name], key=lambda row: row.source.as_posix()))) for unit in units)
    except (OSError, KeyError, TypeError, ValueError) as error:
        raise ValueError(f"{path}: invalid source root context: {error}") from error


def verify_stock(target: BuildTarget, unit: UnitId | None = None):
    units = (target.unit(unit),) if unit is not None else target.units
    for selected in units:
        for item in selected.stock:
            if item.unit_id == "bootrom":
                # Resolving the target only names the capture; fetch and check it here.
                from tools import firmware_registry as registry
                registry.boot_rom_path(registry.load(target.firmware_id))
            with item.path.open("rb") as file:
                if item.path.stat().st_size != item.size or hashlib.file_digest(file, "sha256").hexdigest() != item.sha256:
                    raise ValueError(f"{target.firmware_id}/{item.unit_id}/{item.section}: stock differs from registry manifest: {item.path}")


def load_function_ranges(target: BuildTarget, path: Path) -> BuildTarget:
    from tools.workspace import lfs
    document = json.loads(path.read_text())
    if (document["schema"] != 1 or FirmwareId(document["firmware"]) != target.firmware_id
            or Sha256(document["source_sha256"]) != target.source_sha256):
        raise ValueError(f"{path}: function ranges belong to a different firmware")
    stock = {(item.unit_id, item.section): item for unit in target.units for item in unit.stock}
    rows = []
    contents = {}
    for value in document["functions"]:
        row = FunctionRange(UnitId(value["unit"]), UnitId(value["section"]), FunctionName(value["name"]),
                            FirmwareAddress(value["address"]), ByteCount(value["size"]),
                            Sha256(value["sha256"]), Sha256(value["stock_sha256"]))
        item = stock.get((row.unit_id, row.section))
        if (item is None or row.stock_sha256 != item.sha256
                or row.address < item.base or row.address + row.size > item.base + item.size):
            raise ValueError(f"{path}: invalid or unpinned function range {row.name}")
        if item.unit_id == "bootrom" and lfs.unfetched(item.path):
            # Mod builds select this target without the capture and never build
            # the boot ROM. verify_stock fetches it or refuses the unit first.
            rows.append(row)
            continue
        if item.path not in contents:
            contents[item.path] = item.path.read_bytes()
        data = memoryview(contents[item.path])[row.address - item.base:row.address - item.base + row.size]
        if hashlib.sha256(data).hexdigest() != row.sha256:
            raise ValueError(f"{path}: function range hash mismatch for {row.name}")
        rows.append(row)
    for unit in target.units:
        identities = {(item.unit_id, item.section) for item in unit.stock}
        selected = sorted((row for row in rows if (row.unit_id, row.section) in identities), key=lambda row: row.address)
        if len({row.name for row in selected}) != len(selected):
            raise ValueError(f"{path}: duplicate function names in {unit.name}")
        for left, right in zip(selected, selected[1:]):
            if left.address + left.size > right.address:
                raise ValueError(f"{path}: overlapping function ranges {left.name} and {right.name}")
    return replace(target, function_ranges=tuple(rows))
