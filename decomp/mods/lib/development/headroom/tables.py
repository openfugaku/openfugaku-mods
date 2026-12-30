"""The headroom view's register words in the shared film-stage encoding, and the C table each generation compiles.

parameters.json names the provisional white point in black-subtracted 14-bit model units and the nominal live
white balance unit. They are model inputs, not measurements of a sensor.
"""
import hashlib
import json
from pathlib import Path

from decomp.mods.lib.development.headroom import curve
from emulator import film_stage

DIRECTORY = Path(__file__).resolve().parent
OUTPUTS = ('headroom_tables.h', 'headroom_tables.c', 'headroom_provenance.json')
INPUTS = (Path(__file__).resolve(), DIRECTORY / 'curve.py', DIRECTORY / 'parameters.json',
          Path(film_stage.__file__).resolve())


def parameters():
    return json.loads((DIRECTORY / 'parameters.json').read_text())


def words(width_codes):
    """{film bank offset: word}: the log curve over segments of 16 << code, unit white balance, identity color."""
    p = parameters()
    white = p['white_u14'] / 4
    if not 0 < white <= 4095 or not 0 < p['nominal_wb_unity'] <= 256:
        raise ValueError('Invalid provisional headroom parameters')
    points = curve.log_curve([16 << code for code in width_codes], white=white, strength=p['log_strength'])
    result = film_stage.encode(
        [[1024, 0, 0], [0, 1024, 0], [0, 0, 1024]], width_codes, points,
        [1024, 0, 1024, 0], [64, 128, 192, 240], [(0, 256)]*5)
    # The live WB multiplier's absolute scale is provisional. Never carry a
    # selected WB or exposure amplification into this display-only rendition.
    unity = p['nominal_wb_unity']
    result.update({0x200: unity | unity << 16, 0x204: unity})
    result.update({offset: 512 | 512 << 16 for offset in range(0x304, 0x330, 4)})
    return result


def write_tables(out, registers, *, base, width_codes, masks=None, include=None):
    """Write the word table; a generation supplies its register geometry and field masks."""
    out.mkdir(parents=True, exist_ok=True)
    if masks is not None and set(masks) != set(registers):
        raise ValueError('Headroom masks must cover exactly the emitted words')
    fields = 'address, value, mask' if masks is not None else 'address, value'
    operation = ('(stock & ~headroom_words[index].mask) | '
                 '(headroom_words[index].value & headroom_words[index].mask)' if masks is not None
                 else 'headroom_words[index].value')
    (out / 'headroom_tables.h').write_text(
        '#ifndef HEADROOM_TABLES_H\n#define HEADROOM_TABLES_H\n'
        f'#define HEADROOM_WORD_COUNT {len(registers)}u\n'
        f'struct headroom_word {{ unsigned int {fields}; }};\n'
        'extern const struct headroom_word headroom_words[HEADROOM_WORD_COUNT];\n'
        'static inline unsigned int headroom_table_word(unsigned int address, unsigned int stock)\n'
        '{\n    unsigned int low = 0, high = HEADROOM_WORD_COUNT;\n'
        '    /* The words are in address order, and a publication asks for every live one, some from an interrupt. */\n'
        '    while (low < high) {\n'
        '        const unsigned int index = (low + high) / 2u;\n'
        '        if (headroom_words[index].address == address)\n'
        f'            return {operation};\n'
        '        if (headroom_words[index].address < address) low = index + 1u;\n'
        '        else high = index;\n'
        '    }\n'
        '    return stock;\n}\n'
        '#endif\n')
    entries = []
    for offset, value in sorted(registers.items()):
        address = f'0x{base+offset:08x}u' if isinstance(base, int) else f'{base} + 0x{offset:x}u'
        mask = f', 0x{masks[offset]:08x}u' if masks is not None else ''
        entries.append(f'    {{{address}, 0x{value:08x}u{mask}}},')
    (out / 'headroom_tables.c').write_text(
        (f'#include "{include}"\n' if include else '') + '#include "headroom_tables.h"\n'
        'const struct headroom_word headroom_words[HEADROOM_WORD_COUNT] = {\n' +
        '\n'.join(entries) + '\n};\n')
    (out / 'headroom_provenance.json').write_text(json.dumps({
        'schema': 1, 'parameters': parameters(), 'width_codes': width_codes,
        'inputs_sha256': {path.name: hashlib.sha256(path.read_bytes()).hexdigest() for path in INPUTS},
        'limits': 'Uncalibrated model inputs; physical sensor white, live WB unity and histogram tap unknown'
    }, indent=2) + '\n')
