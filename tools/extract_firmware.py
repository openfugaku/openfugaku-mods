#!/usr/bin/env python3
"""Export the type-4 DAT header and bit-inverted payload for static analysis.

Format references: repos/fujihack-patcher/patcher.js and util.js.
This does not decompress sections, map RAM addresses, or produce flashable code.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = args.input.read_bytes()
    if len(data) < 532 or struct.unpack_from("<I", data)[0] != 4:
        parser.error("Expected a type-4 Fujifilm DAT with a 532-byte header")
    if args.input.resolve().is_relative_to(args.output.resolve()):
        parser.error("Output directory must not contain the original DAT")
    major, minor, checksum, device_type = struct.unpack_from("<4I", data, 516)
    model_code = data[4:516].decode("ascii")
    payload = data[532:].translate(bytes(255 - i for i in range(256)))
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "header.bin").write_bytes(data[:532])
    (args.output / "payload.bit-inverted.bin").write_bytes(payload)
    strings = []
    candidates = []
    pattern = re.compile(rb"hdmi|frame.?buffer|lcdevf|vglib|edid|x70|exr", re.I)
    for match in re.finditer(rb"[\x20-\x7e]{6,}", payload):
        line = f"0x{match.start():08x}\t{match.group().decode('ascii')}\n"
        strings.append(line)
        if pattern.search(match.group()):
            candidates.append(line)
    (args.output / "strings.ascii.tsv").write_text("".join(strings))
    (args.output / "display-string-candidates.tsv").write_text("".join(candidates))
    metadata = {
        "source": str(args.input),
        "source_size": len(data),
        "source_sha256": hashlib.sha256(data).hexdigest(),
        "format_type": 4,
        "header_size": 532,
        "version": f"{major:x}.{minor:02x}",
        "model_code_raw": model_code,
        "model_code_decoded": model_code[1::2].rstrip("0\x00"),
        "device_type": device_type,
        "header_checksum": f"0x{checksum:08x}",
        "checksum_validation": "not implemented; a naive payload byte sum does not match",
        "payload_size": len(payload),
        "payload_sha256": hashlib.sha256(payload).hexdigest(),
        "transform": "DAT[532:] XOR 0xff; compressed sections remain compressed",
        "offset_convention": "TSV offsets are payload offsets; add 532 for DAT offsets; not RAM addresses",
        "ascii_string_count": len(strings),
        "display_candidate_count": len(candidates),
    }
    (args.output / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n")
    print(json.dumps(metadata, indent=2))


if __name__ == "__main__":
    main()
