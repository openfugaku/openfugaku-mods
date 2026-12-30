#!/usr/bin/env python3
"""Recover verified X100VI 1.31 factory film-zone inputs and shared X70 curve.

Offline only. This is a partial parameter export, not a complete film recipe.
The key/value lookups follow 0x3147d00; original bytes and hashes are retained
in every result. Outputs belong in an ignored build directory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from tools.extract_x100vi import ROOT, SOURCE_SHA256, STREAMS, LABELS
from tools.film_sim_recipes import Firmware, DEFAULT_ELF, curve, film_index

CFG_DAT = 0x6602bc
CFG_SIZE = 0x254910
MAIN_BASE = 0x2b8f000
FILM_MAP = {1: 5, 3: 4, 4: 2, 7: 2, 8: 2, 9: 2, 10: 2, 5: 3, 6: 1,
            11: 6, 12: 7, 13: 8, 14: 16, 15: 18, 16: 17, 17: 19,
            18: 9, 19: 10, 20: 11, 21: 12, 22: 13}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def recover(source, main, x70):
    if sha(source) != SOURCE_SHA256 or sha(main) != STREAMS[3][1]:
        raise ValueError('Expected hash-pinned X100VI 1.31 source and decoded main')
    inverted = source.translate(bytes(255 - n for n in range(256)))
    cfg = inverted[CFG_DAT:CFG_DAT + CFG_SIZE]
    if cfg[0x202:0x204] != b'\x55\xaa' or cfg[-4:] != b'\x00\x00\xaa\xaa':
        raise ValueError('Unexpected factory configuration signatures')
    # Validate the actual switch jump table, including its non-linear ACROS order.
    table = main[0x3672d48-MAIN_BASE:0x3672d48-MAIN_BASE+22]
    for enum, entry in enumerate(table, 1):
        signed = entry if entry < 128 else entry-256
        address = 0x314ef08 + signed * 4
        word = struct.unpack_from('<I', main, address-MAIN_BASE)[0]
        if word & 0xffe0001f != 0x52800001:
            raise ValueError(f'Unexpected film-index instruction at {address:#x}')
        if (word >> 5) & 65535 != FILM_MAP.get(enum, 0):
            raise ValueError(f'Film-index mismatch for enum {enum}')

    def key(address):
        return struct.unpack_from('<I', main, address-MAIN_BASE)[0]

    def values(table_address, index, count, width):
        keys = [key(table_address + (index*count+i)*4) for i in range(count)]
        if any(k+width > len(cfg) for k in keys):
            raise ValueError('Configuration key outside factory defaults')
        vals = [int.from_bytes(cfg[k:k+width], 'little') for k in keys]
        return {'table_address': hex(table_address), 'keys': [hex(k) for k in keys],
                'raw_values': vals}

    films = []
    for enum, label in enumerate(LABELS):
        index = FILM_MAP.get(enum, 0)
        filt = {9: 1, 10: 3, 8: 2}.get(enum, 0)
        selector_key = key(0x3672540 + filt*4 if index == 2 else 0x36724f0 + index*4)
        selector = cfg[selector_key]
        row = {'enum': enum, 'label': label, 'processing_index': index,
               'monochrome_filter': filt, 'zone_selector_key': hex(selector_key),
               'zone_selector': selector, 'x70_processing_index': film_index(enum) if enum < 14 else None}
        if 1 <= selector <= 15:
            slot = selector-1
            row['zone_banks'] = []
            for boundaries, corrections, gains in [(0x3672400,0x36721a0,0x36722d0),
                                                   (0x36727b0,0x3672550,0x3672680)]:
                c = values(corrections, slot, 5, 2)
                # Follow stock's nonzero-upper-bits sign extension at 0x3148034.
                c['signed_values'] = [((v | 0xfc00) - 65536 if v & 0xfc00 else v)
                                      for v in c['raw_values']]
                row['zone_banks'].append({'boundaries': values(boundaries,slot,4,2),
                                         'corrections': c, 'gains': values(gains,slot,5,2)})
        else:
            row['zone_banks'] = None
            row['zone_default'] = {'boundaries':[32,64,128,256], 'corrections':[0]*5,
                                   'gains':[256]*5, 'flag':int(selector == 0)}
        films.append(row)
    c = curve(x70, 1)
    blob = bytes(c['segment_log2']) + struct.pack('<28H', *c['points'])
    hits=[]; position=0
    while (position := inverted.find(blob, position)) >= 0:
        hits.append(hex(position)); position += 1
    if hits != ['0x668583']:
        raise ValueError(f'Unexpected shared-curve matches: {hits}')
    return {'source_sha256':SOURCE_SHA256, 'main_sha256':sha(main),
            'factory_cfg':{'DAT_offset':hex(CFG_DAT),'size':CFG_SIZE,'sha256':sha(cfg),
                           'flash_reader':'0x156ad04','initializer':'0x1569ddc'},
            'x70_elf_sha256':sha(x70.bytes), 'films':films,
            'shared_curve':{'x70_record_address':'0xb624e8', 'X100VI_DAT_exponents':'0x668583',
                            'X100VI_DAT_points':'0x66858c','block_sha256':sha(blob),**c},
            'limits':'Factory defaults, not camera RAM; zone semantics and full tone/matrix recipes remain incomplete; no firmware execution or camera writes.'}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path,default=ROOT/'firmware/x100vi/1.31/original/FPUPDATE.DAT')
    p.add_argument('--decoded',type=Path,default=ROOT/'.tools/x100vi-131-final')
    p.add_argument('--x70-elf',type=Path,default=DEFAULT_ELF)
    p.add_argument('--output',type=Path,required=True)
    a=p.parse_args()
    result=recover(a.source.read_bytes(),(a.decoded/'stream-010e02bc.bin').read_bytes(),Firmware(a.x70_elf))
    a.output.parent.mkdir(parents=True,exist_ok=True)
    with a.output.open('x') as f: json.dump(result,f,indent=2);f.write('\n')
    print(json.dumps({'output':str(a.output),'films':len(result['films']),
                      'factory_cfg':result['factory_cfg'],'shared_curve':result['shared_curve']['block_sha256']},indent=2))

if __name__ == '__main__':
    main()
