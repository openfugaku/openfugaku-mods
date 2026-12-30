"""Memory footprint by owner, source file and output section of a linked mod image.

The final link writes a map: GNU ld's for the arm32 toolchain, ld.lld's for
AArch64. Every input section kept after
--gc-sections appears there with its address, size and object file. Objects
belong to mods and libraries (the builder's `(owner, path)` pairs), so the map
gives each owner's code, read-only data, initialized data and zeroed storage
in the region and its spill ranges. Large objects come from the final ELF's
symbol table, local symbols included, attributed by address.
"""
from __future__ import annotations

import bisect
import re
from dataclasses import dataclass, field
from pathlib import PurePath

CATEGORIES = ("code", "rodata", "data", "bss")
LARGE_OBJECT_BYTES = 8 * 1024
# A static buffer this large is resident from power-on in every image of a
# release body. Each one is listed, with its reason, in RESIDENT_RATCHET;
# anything else borrows spare memory while it is used.
RESIDENT_BYTES = 16 * 1024
RESIDENT_RATCHET = "decomp/mods/ratchets/resident-buffers.txt"

_REGION_SECTIONS = {
    ".text": "code", ".rodata": "rodata", ".data": "data", ".got": "data", ".x70mod.shared": "data", ".bss": "bss",
    ".x70mod.cold_text": "code", ".x70mod.text_region": "code", ".x70mod.data_text": "code",
}
_INPUT = re.compile(r"^ (\S+)\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*)$")
_CONTINUATION = re.compile(r"^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*)$")
_NAME_ONLY = re.compile(r"^ (\S+)\s*$")
_ARCHIVE_MEMBER = re.compile(r"^(.*?)\(([^()]+)\)$")
_FILL = re.compile(r"^ \*fill\*\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)")
_ASSIGNMENT = re.compile(r"^\s+0x[0-9a-fA-F]+\s+([A-Za-z_][A-Za-z0-9_]*) = \.\s*$")
_DATA_STATEMENT = re.compile(r"^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(?:BYTE|SHORT|LONG|QUAD|SQUAD) ")
RESERVED_FILL_BYTES = 256
# ld.lld: VMA, LMA, size and alignment, then an output section, or an input
# section or script command indented 8 columns, or a symbol indented 16.
_LLD_ROW = re.compile(r"^\s*([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)\s+\d+ (.*)$")
_LLD_INPUT = re.compile(r"^(.+):\((\S+)\)$")
_LLD_NAMED = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*) = ")


def region_category(output_section):
    """Footprint category of a region output section, or None outside the region."""
    base = re.sub(r"\.spill(?:\.\d+)?$", "", output_section)
    return _REGION_SECTIONS.get(base)


@dataclass
class Placement:
    owner: str
    category: str
    address: int
    size: int
    section: str
    file: str | None = None


@dataclass
class Footprint:
    owners: dict = field(default_factory=dict)
    files: dict = field(default_factory=dict)
    sections: dict = field(default_factory=dict)
    placements: list = field(default_factory=list)
    large: list = field(default_factory=list)

    def total(self, owner):
        return sum(self.owners[owner].values())

    @classmethod
    def from_placements(cls, placements):
        result = cls(placements=placements)
        for placement in placements:
            sizes = result.owners.setdefault(placement.owner, dict.fromkeys(CATEGORIES, 0))
            sizes[placement.category] += placement.size
            result.sections[placement.section] = result.sections.get(placement.section, 0) + placement.size
            if placement.file is not None:
                owner_files = result.files.setdefault(placement.owner, {})
                file_sizes = owner_files.setdefault(placement.file, dict.fromkeys(CATEGORIES, 0))
                file_sizes[placement.category] += placement.size
        return result


def _owner_for(path, owners):
    owner = owners.get(path)
    if owner is not None:
        return owner
    member = _ARCHIVE_MEMBER.match(path)
    if member:
        archive = member[1].rsplit("/", 1)[-1]
        return archive[3:-2] if archive.startswith("lib") and archive.endswith(".a") else archive
    return "unattributed"


def _input_file(path, object_root):
    member = _ARCHIVE_MEMBER.match(path)
    if member:
        return f"{PurePath(member[1]).name}({member[2]})"
    path = PurePath(path)
    if object_root is not None and path.suffix == ".o" and path.is_relative_to(object_root):
        return path.relative_to(object_root).with_suffix("").as_posix()
    return path.name


def parse_map(text, objects, *, object_root=None):
    """Placements of kept input sections. `objects` is [(owner, path)].

    Space the linker script reserves (`name = .; . = . + N`) is attributed to
    `linker: name`; alignment padding to `alignment padding`. `object_root`
    identifies compiler outputs whose paths mirror the staged sources."""
    owners = {str(path): owner for owner, path in objects}
    placements = []
    output = None
    pending = None
    started = False
    reserved = None
    for line in text.splitlines():
        if not started:
            started = line.startswith("Linker script and memory map")
            continue
        if line and not line[0].isspace():
            output = line.split()[0]
            pending = None
            continue
        category = region_category(output) if output else None
        assignment = _ASSIGNMENT.match(line)
        if assignment:
            reserved = assignment[1]
            continue
        fill = _FILL.match(line)
        if fill:
            size = int(fill[2], 16)
            if category is not None and size:
                owner = (f"linker: {reserved}" if size >= RESERVED_FILL_BYTES and reserved
                         else "alignment padding")
                placements.append(Placement(owner, category, int(fill[1], 16), size, output))
            pending = None
            continue
        statement = _DATA_STATEMENT.match(line)
        if statement:
            if category is not None and reserved:
                placements.append(Placement(f"linker: {reserved}", category,
                                            int(statement[1], 16), int(statement[2], 16), output))
            pending = None
            continue
        match = _INPUT.match(line)
        if match:
            name, address, size, path = match[1], int(match[2], 16), int(match[3], 16), match[4].strip()
            pending = None
        elif pending is not None and (match := _CONTINUATION.match(line)):
            name, address, size, path = pending, int(match[1], 16), int(match[2], 16), match[3].strip()
            pending = None
        else:
            name_only = _NAME_ONLY.match(line)
            pending = name_only[1] if name_only and not name_only[1].startswith("*") else None
            continue
        # Merged string sections list their pre-merge input at address 0;
        # the merged bytes appear under the section that kept them. Object
        # paths may contain spaces; ld's own annotations are not inputs.
        if (category is None or not size or not address or name.startswith("*")
                or path == "linker stubs" or path.startswith("load address ")):
            continue
        placements.append(Placement(_owner_for(path, owners), category, address, size,
                                    output, _input_file(path, object_root)))
    return placements


def is_lld_map(text):
    return text.lstrip().startswith("VMA")


def parse_lld_map(text, objects, *, object_root=None):
    """`parse_map` for an ld.lld map.

    lld prints no fill rows. A script command that moves the location counter
    has the bytes it skipped as its size; bytes between two rows of an output
    section that no row covers are alignment padding."""
    owners = {str(path): owner for owner, path in objects}
    placements = []
    output = category = reserved = None
    cursor = 0

    def pad(address):
        if category is not None and cursor and address > cursor:
            placements.append(Placement("alignment padding", category, cursor, address - cursor, output))

    for line in text.splitlines()[1:]:
        row = _LLD_ROW.match(line)
        if not row:
            continue
        address, size, rest = int(row[1], 16), int(row[2], 16), row[3]
        if rest.startswith(" " * 16):
            continue
        if not rest.startswith(" " * 8):
            if rest and "=" not in rest:
                output, category, reserved, cursor = rest.strip(), region_category(rest.strip()), None, address
            continue
        if category is None:
            continue
        rest = rest.strip()
        entry = _LLD_INPUT.match(rest)
        if entry is None:
            named = _LLD_NAMED.match(rest)
            if named:
                reserved = named[1]
            if size and rest.startswith("."):
                owner = (f"linker: {reserved}" if size >= RESERVED_FILL_BYTES and reserved
                         else "alignment padding")
                pad(address)
                placements.append(Placement(owner, category, address, size, output))
                cursor = address + size
            continue
        if not size or entry[1] == "<internal>":
            continue
        pad(address)
        placements.append(Placement(_owner_for(entry[1], owners), category, address, size,
                                    output, _input_file(entry[1], object_root)))
        cursor = address + size
    return placements


def large_objects(elf_bytes, placements, minimum=LARGE_OBJECT_BYTES):
    """[(bytes, owner, symbol, category)] for symbols of at least `minimum` bytes."""
    from decomp.tools.mod_elf import load_elf
    ordered = sorted(placements, key=lambda placement: placement.address)
    starts = [placement.address for placement in ordered]
    found = {}
    for symbol in load_elf(elf_bytes).iter_symbols():
        size, address = symbol["st_size"], symbol["st_value"]
        if size < minimum or symbol["st_info"]["type"] not in ("STT_OBJECT", "STT_FUNC"):
            continue
        index = bisect.bisect_right(starts, address) - 1
        if index < 0:
            continue
        placement = ordered[index]
        if address >= placement.address + placement.size:
            continue
        found[(address, symbol.name)] = (size, placement.owner, symbol.name, placement.category)
    return sorted(found.values(), key=lambda item: (-item[0], item[1], item[2]))


def footprint(map_text, objects, elf_bytes, *, object_root=None):
    parse = parse_lld_map if is_lld_map(map_text) else parse_map
    result = Footprint.from_placements(parse(map_text, objects, object_root=object_root))
    result.large = large_objects(elf_bytes, result.placements)
    return result


PLACEMENT_GAP_BYTES = 64


def placement_rows(placements):
    """[address, size, owner, category, section, file] per kept input section, by address.

    Contiguous code of one file is one row (an owner's functions are laid out per
    object file); alignment padding is left out. Data, one row per variable with
    `-fdata-sections`, so a symbol of the final ELF finds its owner by address."""
    rows = []
    for placement in sorted(placements, key=lambda item: item.address):
        if placement.owner == "alignment padding":
            continue
        row = [placement.address, placement.size, placement.owner, placement.category, placement.section,
               placement.file]
        last = rows[-1] if rows else None
        if (last and placement.category == "code" and last[2:] == row[2:]
                and 0 <= placement.address - (last[0] + last[1]) <= PLACEMENT_GAP_BYTES):
            last[1] = placement.address + placement.size - last[0]
        else:
            rows.append(row)
    return rows


def placements_json(result):
    """`placements.json`: where every owner's bytes sit in the final image, for tools that
    attribute an address to an owner (`tools/dev/mem_bench`)."""
    return dict(columns=["address", "size", "owner", "category", "section", "file"],
                rows=placement_rows(result.placements))


def report(result):
    """Text table: one row per owner, largest first, then large objects."""
    lines = [f"footprint {'owner':<40} {'code':>9} {'rodata':>9} {'data':>9} {'bss':>9} {'total':>9}"]
    totals = dict.fromkeys(CATEGORIES, 0)
    for owner in sorted(result.owners, key=lambda name: (-result.total(name), name)):
        sizes = result.owners[owner]
        for category in CATEGORIES:
            totals[category] += sizes[category]
        lines.append(f"footprint {owner:<40} " + " ".join(f"{sizes[c]:>9}" for c in CATEGORIES)
                     + f" {result.total(owner):>9}")
    lines.append(f"footprint {'TOTAL':<40} " + " ".join(f"{totals[c]:>9}" for c in CATEGORIES)
                 + f" {sum(totals.values()):>9}")
    for size, owner, name, category in result.large:
        lines.append(f"footprint large {size:>9} {category:<6} {owner}: {name}")
    return "\n".join(lines)


def resident_allowances(text):
    """{(owner, symbol): bytes} from the resident ratchet: `owner symbol bytes reason` per line."""
    allowed = {}
    for number, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split(None, 3)
        if len(fields) < 4 or not fields[2].isdigit():
            raise ValueError(f"{RESIDENT_RATCHET}:{number}: expected `owner symbol bytes reason`")
        allowed[fields[0], fields[1]] = int(fields[2])
    return allowed


def release_resident(large, mods, selection):
    """The static buffers of `large` a release image holds. A link of a release
    body may add development mods a release never ships (shared test runtimes,
    check-only mods); their buffers are not the release's. Libraries and the
    selection's mods count."""
    development = set(mods) - set(selection)
    return [entry for entry in large if entry[1] not in development]


def resident_problems(large, allowed):
    """Static buffers of RESIDENT_BYTES or more that the ratchet does not list, or that grew."""
    problems = []
    for size, owner, name, category in large:
        if category not in ("data", "bss") or size < RESIDENT_BYTES:
            continue
        symbol = name.split(".", 1)[0]  # a function-local static's .NNNN suffix
        limit = allowed.get((owner, symbol))
        if limit is None:
            problems.append(f"{owner}: {name} is {size} bytes of static storage; reserve it from "
                            f"spare-memory while it is used, or list it in {RESIDENT_RATCHET} with its reason")
        elif size > limit:
            problems.append(f"{owner}: {name} grew to {size} bytes, over the {limit} {RESIDENT_RATCHET} allows")
    return problems


def as_json(result):
    """The footprint as build output, with source paths relative to the staging root."""
    return dict(owners=result.owners, files=result.files, sections=result.sections,
                large=[dict(bytes=size, owner=owner, symbol=name, category=category)
                       for size, owner, name, category in result.large])
