#!/usr/bin/env python3
"""Create an ARM ELF for Ghidra from the recovered X70 section map."""
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]

def main(out=ROOT / "firmware/mapped"):
    """Write x70-110.elf beside the unpacked sections in `out`."""
    manifest = json.loads((out / "manifest.json").read_text())
    segments = []
    for section in manifest["sections"]:
        segments.append((section["name"], section["address"],
                         (out / Path(section["file"]).name).read_bytes(), section["size"],
                         7 if section.get("executable", True) else 6))
    for section in manifest["unmapped_BSS"]:
        segments.append((f'bss_{section["address"]:x}', section["address"], b"", section["size"], 6))
    segments.sort(key=lambda s: s[1])
    ident = b"\x7fELF\x01\x01\x01" + bytes(9)
    header = struct.pack("<16sHHIIIIIHHHHHH", ident, 2, 40, 1, 0x93e578,
                         52, 0, 0x05000000, 52, 32, len(segments), 0, 0, 0)
    program_headers = bytearray()
    body = bytearray()
    position = (len(header) + 32 * len(segments) + 0xfff) & ~0xfff
    body.extend(bytes(position - len(header) - 32 * len(segments)))
    for name, address, data, size, flags in segments:
        program_headers.extend(struct.pack("<8I", 1, position, address, address,
                                          len(data), size, flags, 1))
        body.extend(data)
        position += len(data)
        padding = (-position) & 0xfff
        body.extend(bytes(padding))
        position += padding
    output = out / "x70-110.elf"
    output.write_bytes(header + program_headers + body)
    print(output)


if __name__ == "__main__":
    main()
