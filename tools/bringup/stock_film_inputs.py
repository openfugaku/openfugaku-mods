"""Static stock-recipe tables paired from X70 1.10 to X30 1.03.

The contracts retain corpus family IDs, complete executable body ranges and
hashes. Relocated MOVW/MOVT pairs, explicit cfg-key immediates and BL
destinations may differ; indexing, selector depths and record shapes must match.
"""
from functools import lru_cache
from hashlib import sha256
import json
from pathlib import Path

from tools.bringup.locators.firmware_image import FirmwareImage

CONTRACTS = Path(__file__).with_name('stock_film_contracts.json')
# Single-instruction cfg keys differ between bodies, including alternate
# automatic/effect branches not selected by recipe(). Hashes pin their values;
# normalization preserves destination register and condition at these sites.
CFG_KEY_OFFSETS = {
    '0x109826c': (0x24,),
    '0x1098f4c': (0x90,),
    '0x109a790': (0x100, 0x14c, 0x19c, 0x1bc, 0x2b8, 0x2c4),
    '0x109ca90': (0x20,),
    '0x109d070': (0x30, 0x60, 0x70, 0x320, 0x330, 0x348, 0x34c),
}


def normalized(view, ranges, key_offsets=()):
    words = []
    for lo, hi in ranges:
        block = list(view.words(lo, (hi - lo) // 4))
        for offset in key_offsets:
            address = ranges[0][0] + offset
            if lo <= address < hi:
                index = (address - lo) // 4
                if block[index] & 0x0ff0f000 != 0x03000000:
                    raise ValueError('Stock cfg key is not a MOVW into r0')
                block[index] &= 0xfff0f000
        for index in range(len(block) - 1):
            low, high = block[index:index + 2]
            if (low & 0x0ff00000 == 0x03000000
                    and high & 0xfff0f000 == (low & 0xf000f000) | 0x03400000):
                block[index] &= 0xfff0f000
                block[index + 1] &= 0xfff0f000
        words.extend(word & 0xff000000 if word & 0x0f000000 == 0x0b000000 else word for word in block)
    return words

def pointer(view, address):
    low, high = view.words(address, 2)
    if (low & 0x0ff00000 != 0x03000000
            or high & 0xfff0f000 != (low & 0xf000f000) | 0x03400000):
        raise ValueError('Stock table lacks its MOVW/MOVT load')
    return ((low >> 4) & 0xf000) | (low & 0xfff) | (((high >> 4) & 0xf000) | (high & 0xfff)) << 16


@lru_cache(maxsize=2)
def layout(firmware):
    contract = json.loads(CONTRACTS.read_text())
    if contract['schema'] != 1 or firmware not in contract['bodies']:
        raise ValueError('No checked stock-film extraction layout for ' + firmware)
    body = contract['bodies'][firmware]
    source = contract['bodies']['x70-110']
    view, reference = FirmwareImage(firmware), FirmwareImage('x70-110')
    for image, declaration in ((view, body), (reference, source)):
        if image.entry['source']['sha256'] != declaration['firmware_sha256']:
            raise ValueError('Stock-film extraction firmware identity changed')
        for row in declaration['routines'].values():
            raw = b''.join(image.read(lo, hi - lo) for lo, hi in row['ranges'])
            if sha256(raw).hexdigest() != row['sha256']:
                raise ValueError('Stock-film extraction routine bytes changed')
    for name, row in body['routines'].items():
        original = source['routines'][name]
        if (row['family'] != original['family']
                or normalized(view, row['ranges'], CFG_KEY_OFFSETS.get(name, ()))
                != normalized(reference, original['ranges'], CFG_KEY_OFFSETS.get(name, ()))):
            raise ValueError('Stock-film extraction record/indexing shape differs: ' + name)
    for key, table in body['tables'].items():
        row = body['routines'][table['routine']]
        if pointer(view, row['address'] + table['offset']) != table['address']:
            raise ValueError('Stock-film extraction table load changed: ' + key)
    # configuration_lookup_profile's fallback literal points 12 bytes into
    # entry zero. The paired code proves stride 0x48, 9 bytes at +4, and
    # 28 halfwords starting at +0xe, for both bodies.
    entry = body['routines']['0x93851c']['address']
    ins, = view.instructions(entry + 0x118, 4)
    literal = ins.address + 8 + ins.operands[1].mem.disp
    if view.words(literal, 1)[0] != body['tables']['0xb624e8']['address'] + 12:
        raise ValueError('Stock-film curve fallback record changed')
    return body
