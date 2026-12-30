#!/usr/bin/env python3
"""Unpack the pinned X100VI 1.31 DAT and export static film-simulation evidence.

No firmware execution or camera access. Outputs are regenerable and belong in
ignored .tools/. Runtime addresses below are static inner-header mappings;
they have not been checked against a camera RAM capture.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]

from tools import firmware_registry
from tools.firmware_lz import decompress

REGISTRY = firmware_registry.load("x100vi-131")
SOURCE_SHA256 = REGISTRY["source"]["sha256"]
# DAT offsets, decoded hashes, and declared initialized lengths where known,
# from firmware/x100vi/1.31/firmware.json.
STREAMS = [(int(s["dat_offset"], 0), s["sha256"],
            int(s["base"], 0) if s.get("executable") else None,
            int(s["initialized_size"], 0) if s.get("executable") else None)
           for s in REGISTRY["unpack"]["streams"]]
LABELS = [
    "STD", "F1b", "F1c", "F2", "B_AND_W", "SEPIA", "CHROME",
    "MONO_N_FILTER", "MONO_R_FILTER", "MONO_Y_FILTER", "MONO_G_FILTER",
    "NEGA_COL_1", "NEGA_COL_2", "CLASSIC_CHROME", "ACROS_N_FILTER",
    "ACROS_R_FILTER", "ACROS_Y_FILTER", "ACROS_G_FILTER", "ETERNA",
    "SUPERIA", "BLEACH_BYPASS", "AMERICAN_NEW_COLOR", "REALA",
]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def make_elf(regions):
    """Minimal ELF64 for static Ghidra import; not a bootable camera image."""
    header = struct.pack("<16sHHIQQQIHHHHHH",
                         b"\x7fELF\x02\x01\x01" + bytes(9), 2, 183, 1,
                         0x307104c, 64, 0, 0, 64, 56, len(regions), 0, 0, 0)
    position = (64 + 56 * len(regions) + 4095) & ~4095
    body = bytearray(bytes(position - 64 - 56 * len(regions)))
    headers = bytearray()
    for base, data in regions:
        headers.extend(struct.pack("<IIQQQQQQ", 1, 7, position, base, base,
                                   len(data), len(data), 4096))
        body.extend(data)
        position += len(data)
        padding = (-position) & 4095
        body.extend(bytes(padding))
        position += padding
    return header + headers + body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path,
                        default=firmware_registry.source_path(REGISTRY))
    parser.add_argument("--output", type=Path,
                        default=ROOT / ".tools/x100vi-131")
    args = parser.parse_args()
    source = args.input.read_bytes()
    if sha(source) != SOURCE_SHA256:
        parser.error("Only the hash-pinned official X100VI 1.31 image is supported")
    if struct.unpack_from("<5I", source, 516) != (1, 0x31, 1, 5, 0x8c19cb28):
        raise ValueError("Unexpected outer-header words")
    if args.input.resolve().is_relative_to(args.output.resolve()):
        parser.error("Output must not contain the original DAT")
    args.output.mkdir(parents=True, exist_ok=False)
    # Whole-file inversion retains DAT offsets. Header bytes are not interpreted
    # through this transform. The native image offset 0x2bc remains provisional.
    inverted = source.translate(bytes(255 - n for n in range(256)))
    manifest = {"source_sha256": sha(source), "source_size": len(source),
                "format_type": 8, "version": "1.31", "streams": [],
                "limits": "Static extraction; no checksum/signature validation, RAM verification, or execution"}
    regions = {}
    for offset, digest, base, initialized in STREAMS:
        decoded, header = decompress(inverted[offset:])
        if sha(decoded) != digest:
            raise ValueError(f"Decoded hash mismatch at DAT {offset:#x}")
        name = f"stream-{offset:08x}"
        (args.output / f"{name}.bin").write_bytes(decoded)
        strings = []
        for match in re.finditer(rb"[ -~]{5,}", decoded):
            address = f"0x{base + match.start():08x}" if base is not None else "unmapped"
            strings.append(f"0x{match.start():08x}\t{address}\t{match.group().decode('ascii')}\n")
        (args.output / f"{name}-strings.tsv").write_text("".join(strings))
        if base is not None:
            words = struct.unpack_from("<8Q", decoded)
            if words[0] != 0 or words[1:3] != (base, initialized) or words[7] != 0xaaaaffff:
                raise ValueError("Unexpected mapped inner header")
            # Only map bytes actually present within the declared initialized
            # extent: the first stream is 0x5b8 shorter than its declaration.
            regions[base] = decoded[:initialized]
        manifest["streams"].append(dict(DAT_offset=offset, name=name,
            sha256=digest, runtime_base=base, initialized_size=initialized, **header))
    (args.output / "x100vi-131.elf").write_bytes(make_elf(sorted(regions.items())))

    import capstone
    disassembler = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    main_base = 0x2b8f000
    main = regions[main_base]
    table = struct.unpack_from("<23h", main, 0x36346c0 - main_base)
    rows = []
    for enum, (label, entry) in enumerate(zip(LABELS, table)):
        target = 0x30713e8 + entry * 4
        block = main[target - main_base:target - main_base + 16]
        if target == 0x3071614:
            value, fallback = 1, True
        else:
            # Validate the exact store block, then decode its MOVZ immediate.
            if block[:4].hex() != "60020891" or block[8:12].hex() != "01d001b8":
                raise ValueError(f"Unexpected selector store at {target:#x}")
            word = struct.unpack_from("<I", block, 4)[0]
            if word & 0xffe0001f != 0x52800001:
                raise ValueError("Expected MOVZ w1, immediate")
            value, fallback = (word >> 5) & 0xffff, False
        rows.append(dict(enum=enum, label="MODE_FSIM_" + label,
                         block_address=hex(target), processing_id=value,
                         error_fallback=fallback))
    (args.output / "film-selector.json").write_text(json.dumps(rows, indent=2) + "\n")
    for name, start, end, base in [
        ("film_sim_enum_name", 0x1203874, 0x1203a50, 0x11c1000),
        ("develop_parameter_builder", 0x307104c, 0x30725e4, main_base),
        ("paf_sub0_init", 0x335f098, 0x335f128, main_base),
        ("paf_sub1_init", 0x335f128, 0x335f1b8, main_base),
    ]:
        raw = regions[base][start-base:end-base]
        instructions = list(disassembler.disasm(raw, start))
        if sum(len(i.bytes) for i in instructions) != len(raw):
            raise ValueError(f"Incomplete disassembly of {name}")
        (args.output / f"{name}.asm").write_text("".join(
            f"{i.address:08x} {i.bytes.hex()} {i.mnemonic:8} {i.op_str}".rstrip() + "\n"
            for i in instructions))
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps({"output": str(args.output), "decoded_streams": len(STREAMS),
                      "selector_entries": len(rows), "source_sha256": SOURCE_SHA256}, indent=2))


if __name__ == "__main__":
    main()
