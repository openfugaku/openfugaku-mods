"""Turn on the XP5 speed loader's options in a card that fujimod built with that loader.

    python xp5_speed_card.py CARD_DIR LAYOUT_JSON OUT_DIR --flags lz4,hs,sdma

CARD_DIR holds the packager's marble_init.bin and ffboot.bin (and the update DAT, copied as
is). LAYOUT_JSON is sd-boot-v1-xp5-speed-loader.generated.json. The script finds the loader in
marble_init.bin by its untouched speed block (magic, ABI 1, no flags, no packed size), sets the
flags and, for lz4, replaces ffboot.bin by the packed file (speed.h):

    {u32 'FCZ1', u32 count, u32 packed[count]} + one raw LZ4 block per data run

The data runs are the RAM prefix between the request's zero runs, in order (count = zero runs
+ 1). The request's length and CRC stay those of the plain prefix: the loader checks that CRC
over the unpacked bytes. Every block is decompressed again here and must equal its run, the
zero runs must hold zeros, and the plain file must match the request's length and CRC.
Needs the Python lz4 package for lz4.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import sys
import zlib
from pathlib import Path

MAGIC = 0x3130445053324858  # "XH2SPD01"
FLAGS = {'lz4': 1, 'hs': 2, 'sdma': 4}
LZ4_MAGIC = 0x315A4346
STAGE_MAX = 0x0E000000
REQUEST_ABI = 3


def fail(message: str) -> None:
    sys.exit(f'xp5_speed_card: {message}')


def locate(marble: bytes, layout: dict) -> tuple[int, int]:
    """Return (program offset, speed block offset) in marble_init.bin."""
    template = struct.pack('<4Q', MAGIC, 1, 0, 0)
    hits = []
    start = marble.find(template)
    while start >= 0:
        hits.append(start)
        start = marble.find(template, start + 1)
    if len(hits) != 1:
        fail(f'{len(hits)} untouched speed blocks in marble_init.bin (needs exactly one; '
             'was this card built with the speed loader, and not already converted?)')
    program = hits[0] - layout['symbols']['setup_sd_speed']
    image = Path(layout['_bin']).read_bytes()
    # The packager edits bound fields only; the text after the prelude is the asset's.
    probe = slice(0x1100, 0x1200)
    if marble[program + probe.start:program + probe.stop] != image[probe]:
        fail('the speed block is not where the layout puts it in the loader')
    return program, hits[0]


def data_runs(total: int, zero: list[tuple[int, int]]) -> list[tuple[int, int]]:
    runs, at = [], 0
    for offset, size in zero:
        runs.append((at, offset - at))
        at = offset + size
    runs.append((at, total - at))
    return runs


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card', type=Path)
    parser.add_argument('layout', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--flags', default='', help='comma list of lz4, hs, sdma ("" = none)')
    args = parser.parse_args()

    names = [n for n in args.flags.split(',') if n]
    if any(n not in FLAGS for n in names):
        fail(f'unknown flag in {args.flags!r}')
    flags = sum(FLAGS[n] for n in set(names))
    if flags & FLAGS['sdma'] and not flags & FLAGS['lz4']:
        fail('sdma needs lz4 (the loader refuses it otherwise)')

    layout = json.loads(args.layout.read_text())
    layout['_bin'] = str(args.layout.with_suffix('.bin'))
    marble = bytearray((args.card / 'marble_init.bin').read_bytes())
    plain = (args.card / 'ffboot.bin').read_bytes()
    program, speed = locate(marble, layout)
    sym = layout['symbols']
    request = program + sym['setup_sd_request']
    abi, total, crc, _startup, _poll, stop, nzero = struct.unpack_from('<7Q', marble, request)
    zero = [struct.unpack_from('<2Q', marble, request + 56 + 16 * n) for n in range(nzero)]
    enabled = struct.unpack_from('<Q', marble, program + sym['setup_sd_card_boot'] + 8)[0]
    if abi != REQUEST_ABI or total != len(plain) or crc != zlib.crc32(plain):
        fail('the request does not describe this ffboot.bin')

    out_files = {}
    packed_bytes = 0
    if flags & FLAGS['lz4']:
        if enabled or stop:
            fail('lz4 needs a startup without card-resident setup and without a diagnostic stop')
        import lz4.block
        for offset, size in zero:
            if any(plain[offset:offset + size]):
                fail(f'zero run {offset:#x}+{size:#x} is not zero')
        blocks = []
        for start, size in data_runs(total, zero):
            raw = plain[start:start + size]
            if not size:
                blocks.append(b'')
                continue
            block = lz4.block.compress(raw, mode='high_compression', compression=12, store_size=False)
            if lz4.block.decompress(block, uncompressed_size=size) != raw:
                fail('LZ4 round trip failed')
            blocks.append(block)
        packed = (struct.pack('<II', LZ4_MAGIC, len(blocks))
                  + b''.join(struct.pack('<I', len(b)) for b in blocks) + b''.join(blocks))
        if len(packed) > STAGE_MAX:
            fail('packed file exceeds the DRAM stage')
        packed_bytes = len(packed)
        out_files['ffboot.bin'] = packed
        print(f'LZ4: {sum(s for _, s in data_runs(total, zero)):,} data bytes in {len(blocks)} runs '
              f'-> {len(packed):,} bytes (plain file {len(plain):,})')
    else:
        out_files['ffboot.bin'] = plain
    struct.pack_into('<4Q', marble, speed, MAGIC, 1, flags, packed_bytes)
    out_files['marble_init.bin'] = bytes(marble)

    args.out.mkdir(parents=True, exist_ok=False)
    for name, data in out_files.items():
        (args.out / name).write_bytes(data)
    for extra in sorted(args.card.iterdir()):
        if extra.name not in out_files and extra.is_file():
            shutil.copyfile(extra, args.out / extra.name)
    summary = {'flags': flags, 'flag_names': sorted(set(names)), 'packed_bytes': packed_bytes,
               'files': {p.name: {'size': p.stat().st_size,
                                  'sha256': hashlib.sha256(p.read_bytes()).hexdigest()}
                         for p in sorted(args.out.iterdir())}}
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
