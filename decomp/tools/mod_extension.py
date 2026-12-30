"""Loadable extension images and the pack that holds them (lib/extension/DESIGN.md).

An extension is linked with --emit-relocs at LINK_BASE, out of branch range of
all stock and resident code, so GNU ld routes every call that leaves it through
an absolute long-branch stub. This module turns that ELF into the flat image
the camera loader relocates, and writes the pack.

Image, as loaded at a 64-byte aligned base (little-endian words):

    header (HEADER_BYTES), code and data, then the relocation list

The header gives the bytes copied from the file (header, code and data), the
zeroed bytes after them, and the relocation count. The list holds, for each
word to which the loader adds (base + HEADER_BYTES - LINK_BASE), its distance
in words from the one before (`relocation_list`). Words that address the uncached alias of the extension's shared
storage take the same delta.

Pack: header, one directory entry per extension id, then the images at
PACK_ALIGNMENT boundaries. The pack header carries the CRC32 of the resident
image's code and read-only data; the loader refuses a pack built for another
resident image.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import struct
import sys
import zlib
from pathlib import Path

from elftools.elf.constants import SH_FLAGS
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

LINK_BASE = 0x30000000
UNCACHED = 0x40000000
HEADER_BYTES = 64
PACK_ALIGNMENT = 512
PACK_HEADER_BYTES = 32
ENTRY_BYTES = 12

IMAGE_MAGIC = 0x45584D46  # "FMXE"
SAFE_MAGIC = 0x55504D46   # "FMPU"
PACK_MAGIC = 0x50584D46   # "FMXP"
VERSION = 1
IMAGE_VERSION = 2

EXPORTS = "fm_extension_exports"
INIT = "fm_extension_init"
FINI = "fm_extension_fini"
ROOTS = (EXPORTS, INIT, FINI)
# Registration sections the extension link keeps as gc roots (image() refuses them).
KEEP = ("fm_ev_*", "fm_work", ".xpp.*", ".x70mod.[!s]*", ".x70mod.s[!h]*")

REFUSED = ".fm_extension_refused"

# Output sections an extension may contain; the linker script names them.
SECTIONS = (".text", ".rodata", ".data", ".x70mod.shared", ".bss")

R_ARM_NONE, R_ARM_ABS32, R_ARM_REL32 = 0, 2, 3
R_ARM_CALL, R_ARM_JUMP24, R_ARM_V4BX = 28, 29, 40
R_ARM_THM_CALL, R_ARM_THM_JUMP24 = 10, 30
BRANCHES = (R_ARM_CALL, R_ARM_JUMP24)
THUMB_BRANCHES = (R_ARM_THM_CALL, R_ARM_THM_JUMP24)
# GNU ld's names for the stubs it adds; their address words have no relocation entry.
STUBS = ("_veneer", "_from_arm", "_from_thumb")

_IMAGE_HEADER = struct.Struct("<11I20x")
_PACK_HEADER = struct.Struct("<6I8x")
_ENTRY = struct.Struct("<3I")
assert _IMAGE_HEADER.size == HEADER_BYTES and _PACK_HEADER.size == PACK_HEADER_BYTES


class ExtensionError(Exception):
    pass


@dataclass(frozen=True)
class Image:
    identifier: int
    payload: bytes          # header, code and data
    zeroed: int
    relocations: tuple[int, ...]
    exports: int
    init: int
    fini: int
    alignment: int

    def data(self, magic: int = IMAGE_MAGIC) -> bytes:
        header = _IMAGE_HEADER.pack(magic, IMAGE_VERSION, self.identifier, len(self.payload), self.zeroed,
                                    len(self.relocations), LINK_BASE, self.exports, self.init, self.fini,
                                    self.alignment)
        return header + self.payload[HEADER_BYTES:] + relocation_list(self.relocations)


def relocation_list(offsets) -> bytes:
    """The distances in words between sorted offsets, seven bits a byte, low bits first, filled to a word."""
    out, last = bytearray(), HEADER_BYTES
    for offset in offsets:
        gap, last = (offset - last) // 4, offset
        while gap > 127:
            out.append(gap & 127 | 128)
            gap >>= 7
        out.append(gap)
    return bytes(out) + bytes(-len(out) % 4)


def linker_script(uncached_alias: int = UNCACHED) -> str:
    """The extension link: code, data, shared storage, then zeroed storage."""
    return "\n".join([
        "SECTIONS {",
        f"  . = 0x{LINK_BASE:08x};",
        "  .text : { *(.text .text.*) }",
        "  .rodata : { *(.rodata .rodata.*) }",
        "  .data : { *(.data .data.*) }",
        f"  __fm_extension_uncached_alias = 0x{uncached_alias:08x};",
        f"  __fm_extension_shared_load = ALIGN({32 if uncached_alias else 64});",
        "  .x70mod.shared (__fm_extension_uncached_alias | __fm_extension_shared_load) : AT(__fm_extension_shared_load)"
        " { *(.x70mod.shared .x70mod.shared.*) }",
        "  . = __fm_extension_shared_load + SIZEOF(.x70mod.shared);",
        "  .bss : { *(.bss .bss.* COMMON) }",
        "  /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*)"
        " *(.debug*) *(.x70mod.stack_recursion) *(.x70mod.stack_task) }",
        # Registrations (hook records, event subscribers, work, settings and
        # menu declarations) are gc roots here, so --gc-sections cannot drop
        # one silently, and image() refuses them; so does any other section
        # left over. A bare KEEP(*(*)) would make every section a root.
        f"  {REFUSED} 0 (INFO) : {{ KEEP(*({' '.join(KEEP)})) *(*) }}",
        "}",
        "",
    ])


def link_flags(safe: bool = False) -> tuple[str, ...]:
    """Extension link flags. A safe image resolves every call inside itself."""
    if safe:
        return ("--gc-sections", "--emit-relocs", "--no-undefined", f"--undefined={EXPORTS}")
    return ("--gc-sections", "--emit-relocs", *(f"--undefined={name}" for name in ROOTS))


def _load_address(section, uncached_alias: int) -> int:
    address = section["sh_addr"]
    return address & ~uncached_alias if section.name == ".x70mod.shared" else address


def _symbols(elf):
    table = elf.get_section_by_name(".symtab")
    if table is None:
        raise ExtensionError("extension ELF has no symbol table")
    return table


def thumb_destination(address: int, first: int, second: int) -> int:
    """Where the Thumb-2 BL, BLX or B.W at `address` goes."""
    sign = first >> 10 & 1
    i1, i2 = 1 ^ (second >> 13 & 1) ^ sign, 1 ^ (second >> 11 & 1) ^ sign
    value = sign << 24 | i1 << 23 | i2 << 22 | (first & 0x3FF) << 12 | (second & 0x7FF) << 1
    pc = address + 4
    if second & 0xD000 == 0xC000:           # BLX: an ARM function, from the aligned PC
        pc &= ~3
    return pc + (value ^ 0x1000000) - 0x1000000


def image(path: Path, identifier: int, *, safe: bool = False) -> Image:
    with open(path, "rb") as stream:
        elf = ELFFile(stream)
        symtab = _symbols(elf)
        alias_symbol = symtab.get_symbol_by_name("__fm_extension_uncached_alias")
        uncached_alias = alias_symbol[0]["st_value"] if alias_symbol else UNCACHED
        if uncached_alias not in (0, UNCACHED):
            raise ExtensionError("unknown extension shared-storage alias")
        refused = elf.get_section_by_name(REFUSED)
        if refused is not None and refused["sh_size"]:
            raise ExtensionError("the extension contains input sections it cannot have (hooks, event "
                                 "subscribers, work, settings or other linker-collected records); "
                                 f"the link map lists them under {REFUSED}")
        allocated = [section for section in elf.iter_sections()
                     if section["sh_flags"] & SH_FLAGS.SHF_ALLOC and section["sh_size"]]
        # A safe image is read-only in User mode. Its writable data is the
        # caller-provided output aperture, not image storage.
        allowed = {".text", ".rodata"} if safe else set(SECTIONS)
        foreign = sorted({section.name for section in allocated} - allowed)
        if foreign:
            if safe:
                raise ExtensionError("safe extension has writable or zeroed image storage: " +
                                     ", ".join(foreign))
            raise ExtensionError("sections an extension cannot contain (hooks, event subscribers, "
                                 "work, settings or other linker-collected records): " + ", ".join(foreign))
        loaded = [section for section in allocated if section["sh_type"] != "SHT_NOBITS"]
        zeroed = [section for section in allocated if section["sh_type"] == "SHT_NOBITS"]
        if safe and zeroed:
            raise ExtensionError("safe extension has writable or zeroed image storage: " +
                                 ", ".join(section.name for section in zeroed))
        if [section.name for section in zeroed] not in ([], [".bss"]):
            raise ExtensionError("only .bss may be zero-initialized")
        end = max((_load_address(section, uncached_alias) + section["sh_size"] for section in loaded),
                  default=LINK_BASE)
        flat = bytearray(end - LINK_BASE)
        for section in loaded:
            start = _load_address(section, uncached_alias) - LINK_BASE
            if start < 0:
                raise ExtensionError(f"{section.name} lies below the link base")
            flat[start:start + section["sh_size"]] = section.data()
        bss_end = end
        if zeroed:
            bss = zeroed[0]
            if bss["sh_addr"] < end:
                raise ExtensionError(".bss overlaps loaded bytes")
            bss_end = bss["sh_addr"] + bss["sh_size"]
        limit = LINK_BASE + (bss_end - LINK_BASE)

        def inside(value: int) -> bool:
            return LINK_BASE <= value < limit or (uncached_alias | LINK_BASE) <= value < (uncached_alias | limit)

        sections = list(elf.iter_sections())
        relocations = set()
        for table in elf.iter_sections():
            if not isinstance(table, RelocationSection):
                continue
            target = sections[table["sh_info"]]
            if not target["sh_flags"] & SH_FLAGS.SHF_ALLOC or not target["sh_size"]:
                continue
            if target["sh_type"] == "SHT_NOBITS":
                raise ExtensionError(f"relocation against zeroed {target.name}")
            for relocation in table.iter_relocations():
                kind = relocation["r_info_type"]
                address = relocation["r_offset"]
                if target.name == ".x70mod.shared":
                    address &= ~uncached_alias
                offset = address - LINK_BASE
                if kind in (R_ARM_NONE, R_ARM_V4BX):
                    continue
                if not 0 <= offset <= len(flat) - 4:
                    raise ExtensionError(f"relocation at {relocation['r_offset']:#x} outside the image")
                word = struct.unpack_from("<I", flat, offset)[0]
                if kind == R_ARM_ABS32:
                    if inside(word):
                        if offset % 4:
                            raise ExtensionError(f"unaligned relocated word at {relocation['r_offset']:#x}")
                        relocations.add(offset + HEADER_BYTES)
                elif kind in BRANCHES:
                    displacement = ((word & 0xFFFFFF) ^ 0x800000) - 0x800000
                    destination = address + 8 + 4 * displacement
                    if not LINK_BASE <= destination < end:
                        raise ExtensionError(f"direct branch at {relocation['r_offset']:#x} leaves the extension")
                elif kind in THUMB_BRANCHES:
                    destination = thumb_destination(address, word & 0xFFFF, word >> 16)
                    if not LINK_BASE <= destination < end:
                        raise ExtensionError(f"direct branch at {relocation['r_offset']:#x} leaves the extension")
                elif kind == R_ARM_REL32:
                    if not inside((word + address) & 0xFFFFFFFF):
                        raise ExtensionError(f"PC-relative word at {relocation['r_offset']:#x} leaves the extension")
                else:
                    raise ExtensionError(f"relocation type {kind} at {relocation['r_offset']:#x} depends on "
                                         "the load address (compile with -mword-relocations)")

        # A tail call between ARM and Thumb code inside the extension goes through a stub with the
        # function's address in its last word.
        for symbol in symtab.iter_symbols():
            offset = symbol["st_value"] + symbol["st_size"] - 4 - LINK_BASE
            if not symbol.name.endswith(STUBS) or symbol["st_size"] < 8 or not 0 <= offset <= len(flat) - 4:
                continue
            if inside(struct.unpack_from("<I", flat, offset)[0]):
                if offset % 4:
                    raise ExtensionError(f"unaligned stub word in {symbol.name}")
                relocations.add(offset + HEADER_BYTES)

        symbols = {symbol.name: symbol for symbol in symtab.iter_symbols()
                   if symbol.name and (symbol.name in ROOTS or
                                       (safe and symbol["st_shndx"] == "SHN_UNDEF"))}

        if safe:
            undefined = sorted(name for name, symbol in symbols.items()
                               if symbol["st_shndx"] == "SHN_UNDEF")
            if undefined:
                raise ExtensionError("safe extension imports symbols: " + ", ".join(undefined))

        def offset_of(name: str, required: bool = False) -> int:
            symbol = symbols.get(name)
            if symbol is None or symbol["st_shndx"] == "SHN_UNDEF":
                if required:
                    raise ExtensionError(f"extension does not define {name}")
                return 0
            value = symbol["st_value"]
            if not LINK_BASE <= value < end:
                raise ExtensionError(f"{name} is not in the extension's loaded bytes")
            return value - LINK_BASE + HEADER_BYTES

        alignment = max([8, *(section["sh_addralign"] for section in allocated)])
        if alignment > HEADER_BYTES:
            raise ExtensionError(f"section alignment {alignment} exceeds {HEADER_BYTES}")
        init = offset_of(INIT)
        fini = offset_of(FINI)
        if safe and (init or fini):
            raise ExtensionError("safe extension defines fm_extension_init or fm_extension_fini")
        loaded = end - LINK_BASE + HEADER_BYTES
        if safe and (loaded + 31) // 32 * 32 + 8 > 0x10000:
            raise ExtensionError("safe extension exceeds the 64 KiB aperture")
        return Image(identifier, bytes(HEADER_BYTES) + bytes(flat), bss_end - end, tuple(sorted(relocations)),
                     offset_of(EXPORTS, True), init, fini, alignment)


def imports(objects: list[Path]) -> list[str]:
    """Global symbols the extension objects use and do not define, sorted."""
    used, defined = set(), set()
    for path in objects:
        with open(path, "rb") as stream:
            for symbol in _symbols(ELFFile(stream)).iter_symbols():
                if not symbol.name or symbol["st_info"]["bind"] == "STB_LOCAL":
                    continue
                (used if symbol["st_shndx"] == "SHN_UNDEF" else defined).add(symbol.name)
    return sorted(used - defined)


def stock_symbols(checked: dict, resident_elf: Path, objects: list[Path]) -> dict[str, int]:
    """Stock addresses of the extension's imports the resident ELF does not define.

    The resident link defines only the stock names its own objects use; the
    extension link reads the resident ELF's symbols and these definitions."""
    with open(resident_elf, "rb") as stream:
        defined = {symbol.name for symbol in _symbols(ELFFile(stream)).iter_symbols()
                   if symbol.name and symbol["st_shndx"] != "SHN_UNDEF"}
    compiler = set(checked.get("compiler_symbols", ()))
    stock = dict(checked["symbols"])
    return {name: stock[name] for name in imports(objects)
            if name in stock and name not in defined and name not in compiler and not name.startswith("__aeabi_")}


def resident_crc(elf_path: Path) -> tuple[int, int]:
    """CRC32 and byte count of the resident image's code and read-only data."""
    with open(elf_path, "rb") as stream:
        elf = ELFFile(stream)
        symbols = {symbol.name: symbol["st_value"] for symbol in _symbols(elf).iter_symbols()
                   if symbol.name in ("__x70mod_region_start", "__x70mod_rodata_end",
                                      "__x70mod_data_region_start", "__x70mod_data_region_ro_end")}
        # The linker script's ENTRY() makes the region start local. The
        # lowest allocated section address is the same link base.
        sections = [section for section in elf.iter_sections()
                    if section["sh_flags"] & SH_FLAGS.SHF_ALLOC and section["sh_size"]
                    and section["sh_type"] != "SHT_NOBITS"]
        if "__x70mod_region_start" not in symbols:
            symbols["__x70mod_region_start"] = min(section["sh_addr"] for section in sections)
        crc = size = 0
        for start, end in resident_ranges(symbols):
            data = bytearray(end - start)
            for section in sections:
                address = section["sh_addr"]
                low, high = max(start, address), min(end, address + section["sh_size"])
                if low < high:
                    data[low - start:high - start] = section.data()[low - address:high - address]
            crc = zlib.crc32(data, crc)
            size += len(data)
    return crc, size


def resident_ranges(symbols: dict[str, int]) -> tuple[tuple[int, int], ...]:
    """In loader hash order. A split image has no padding between regions."""
    code_start = symbols["__x70mod_region_start"]
    code_end = symbols.get("__x70mod_rodata_end")
    data_start = symbols.get("__x70mod_data_region_start", 0)
    data_end = symbols.get("__x70mod_data_region_ro_end", 0)
    if (code_end is None or code_end < code_start or data_end < data_start
            or data_end > data_start and data_start < code_end and code_start < data_end):
        raise ExtensionError("invalid resident CRC ranges")
    return ((code_start, code_end), (data_start, data_end)) if data_end > data_start else ((code_start, code_end),)


def pack(images: dict[int, bytes], crc: int, resident_bytes: int) -> bytes:
    count = max(images, default=-1) + 1
    offset = PACK_HEADER_BYTES + ENTRY_BYTES * count
    entries, body = [], bytearray()
    for identifier in range(count):
        data = images.get(identifier)
        if data is None:
            entries.append((0, 0, 0))
            continue
        position = -(-offset // PACK_ALIGNMENT) * PACK_ALIGNMENT
        body += bytes(position - offset) + data
        entries.append((position, len(data), zlib.crc32(data)))
        offset = position + len(data)
    directory = b"".join(_ENTRY.pack(*entry) for entry in entries)
    header = _PACK_HEADER.pack(PACK_MAGIC, VERSION, crc, resident_bytes, count, zlib.crc32(directory))
    return header + directory + body


def memory_bytes(image: bytes) -> int:
    """Room for both the on-card image and the relocated, zeroed image."""
    _, _, _, loaded, zeroed, *_ = _IMAGE_HEADER.unpack_from(image)
    return max(len(image), loaded + zeroed)


def describe(data: bytes) -> str:
    magic, version, crc, resident_bytes, count, directory_crc = _PACK_HEADER.unpack_from(data)
    if magic != PACK_MAGIC:
        raise ExtensionError("not an extension pack")
    lines = [f"pack v{version}: resident CRC32 {crc:08x} over {resident_bytes} bytes, {count} entries"]
    for identifier in range(count):
        offset, size, image_crc = _ENTRY.unpack_from(data, PACK_HEADER_BYTES + ENTRY_BYTES * identifier)
        if not size:
            lines.append(f"  {identifier}: absent")
            continue
        fields = _IMAGE_HEADER.unpack_from(data, offset)
        _, _, image_id, loaded, zeroed, relocations, _, exports, init, fini, alignment = fields
        lines.append(f"  {identifier}: {size} bytes at {offset:#x}, CRC32 {image_crc:08x}; id {image_id}, "
                     f"loaded {loaded}, zeroed {zeroed}, {relocations} relocations, exports +{exports:#x}, "
                     f"init +{init:#x}, fini +{fini:#x}, alignment {alignment}")
    return "\n".join(lines)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    convert = commands.add_parser("image", help="linked extension ELF to an image")
    convert.add_argument("--safe", action="store_true", help="build a User-mode safe image")
    convert.add_argument("elf", type=Path)
    convert.add_argument("identifier", type=int)
    convert.add_argument("output", type=Path)
    packer = commands.add_parser("pack", help="images to a pack for one resident image")
    packer.add_argument("resident", type=Path, help="the resident mods.elf")
    packer.add_argument("output", type=Path)
    packer.add_argument("images", nargs="*", help="ID=PATH")
    retain = commands.add_parser("imports", help="ld --undefined arguments that keep the extension's imports")
    retain.add_argument("output", type=Path)
    retain.add_argument("objects", nargs="*", type=Path)
    provide = commands.add_parser("stock-symbols", help="ld --defsym arguments for the extension's stock imports")
    provide.add_argument("checked", type=Path, help="the checked target's symbols")
    provide.add_argument("resident", type=Path, help="the resident mods.elf")
    provide.add_argument("output", type=Path)
    provide.add_argument("objects", nargs="*", type=Path)
    show = commands.add_parser("dump", help="describe a pack")
    show.add_argument("pack", type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == "image":
            convert_image = image(args.elf, args.identifier, safe=args.safe)
            args.output.write_bytes(convert_image.data(SAFE_MAGIC if args.safe else IMAGE_MAGIC))
        elif args.command == "pack":
            images = {}
            for item in args.images:
                identifier, _, path = item.partition("=")
                images[int(identifier)] = Path(path).read_bytes()
            args.output.write_bytes(pack(images, *resident_crc(args.resident)))
        elif args.command == "imports":
            text = "".join(f'"--undefined={name}"\n' for name in imports(args.objects))
            if not args.output.is_file() or args.output.read_text() != text:
                args.output.write_text(text)
        elif args.command == "stock-symbols":
            import json
            from decomp.tools.mod_ninja_link import write_link_symbols
            write_link_symbols(args.output, stock_symbols(json.loads(args.checked.read_text()),
                                                          args.resident, args.objects))
        else:
            print(describe(args.pack.read_bytes()))
    except ExtensionError as error:
        print(f"{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
