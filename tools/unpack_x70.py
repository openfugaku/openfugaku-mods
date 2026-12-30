#!/usr/bin/env python3
"""Decode the two X70 v1.10 LZ streams and export mapped ARM sections.

Recovered from FPUPDATE.DAT: a 20-byte stream header then literal/match
tokens. A token below 128 copies that many literal bytes. A token >=128
and the following byte encode an 11-bit backward distance and 4-bit length:
distance = ((token & 127) << 4) | (second >> 4), length = second & 15.
Overlapping copies are intentional. Reject invalid/truncated streams.
"""
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
from tools import firmware_lz


def main(*, out=ROOT / "firmware/mapped", export_strings=True, token_decoder=None):
    """Write every section, their manifest and strings to `out`; recorded paths name firmware/mapped."""
    from tools.firmware_bytes import read_inverted
    source_sha256 = "7dd5b358a66f38d1fc7dad899a77d35fe4e6ed0edd0ed1d04fbca512d5dc8fd6"
    # Firmware flash-storage begins at DAT+0x25c; preserve the exact mapped extent.
    source = ROOT / "firmware/original/FPUPDATE.DAT"
    flash_storage = read_inverted(source, sha256=source_sha256, size=source.stat().st_size,
                          offset=0x25c, length=0x32a0000)
    out.mkdir(parents=True, exist_ok=True)
    sections = []

    def save(name, data, address, offset, extra=None):
        (out / f"{name}.bin").write_bytes(data)
        meta = {"name": name, "file": f"firmware/mapped/{name}.bin",
                "address": address, "size": len(data),
                "native_flash_offset": offset, "DAT_offset": offset + 0x25c,
                "sha256": hashlib.sha256(data).hexdigest()}
        meta.update(extra or {})
        sections.append(meta)

    save("boot", flash_storage[0x40000:0x60000], 0, 0x40000)
    save("kernel0", flash_storage[0x80000:0x8dba0], 0x40000, 0x80000)
    save("kernel1", flash_storage[0xa0000:0xadb80], 0xd0000, 0xa0000)
    save("resources2", flash_storage[0x10a0000:0x12e23e4], 0x130000, 0x10a0000,
         {"executable": False})
    save("resources3", flash_storage[0x1660000:0x16e4294], 0x640000, 0x1660000,
         {"executable": False})
    save("section_table", flash_storage[0x140000:0x140400], 0x8a0000, 0x140000,
         {"executable": False})
    for number, offset, base in [(4, 0x160000, 0x8a0400), (5, 0x320000, 0xf586a0)]:
        data, header = firmware_lz.decompress(memoryview(flash_storage)[offset:], token_decoder=token_decoder)
        if struct.unpack_from("<I", data, 4)[0] != base or data[28:32] != b"\xff\xff\xaa\xaa":
            raise ValueError("Unexpected decoded section header")
        save(f"section{number}", data, base, offset, {"compression": header})
    # Section6 is loaded as one contiguous flash-storage range 0x660000..0xc00000
    # at RAM 0x19a0000. load_overlay_sections() (0x94aca8) gets its flash-storage bytes
    # base/length from descriptor6 and its RAM destination from the overlay
    # group descriptor. overlay_load_progress() (0x9d9800) notifies users
    # as their subranges arrive. Preserve the three named subranges here.
    save("overlay48", flash_storage[0x660000:0x961500], 0x19a0000, 0x660000)
    save("overlay4a", flash_storage[0x980000:0x99d340], 0x1cc0000, 0x980000)
    save("overlay4b", flash_storage[0x9a0000:0xbffc40], 0x1ce0000, 0x9a0000)
    (out / "manifest.json").write_text(json.dumps({
        "source_sha256": source_sha256,
        "elf": "firmware/mapped/x70-110.elf",
        "native_flash_DAT_offset": 0x25c,
        "sections": sections,
        "unmapped_BSS": [
            {"address": 0xbe0960, "size": 0x377d40},
            {"address": 0x1514160, "size": 0x473000},
        ],
        "notes": "Static map, not validated by a camera RAM dump. The decompressed section4 is 0x340560 bytes, while its inner header and section descriptor declare 0x340588; BSS begins at the decoded end 0xbe0960. Firmware checksum is not validated.",
    }, indent=2) + "\n")
    if export_strings:
        lines = []
        for section in sections:
            data = (out / Path(section["file"]).name).read_bytes()
            for match in re.finditer(rb"[\x20-\x7e]{4,}", data):
                lines.append(f'{section["name"]}\t0x{section["address"] + match.start():08x}\t{match.group().decode("ascii")}\n')
        (out / "strings.tsv").write_text("".join(lines))
    for section in sections:
        print(f'{section["name"]}: {section["address"]:#010x} + {section["size"]:#x}')


if __name__ == "__main__":
    main()
