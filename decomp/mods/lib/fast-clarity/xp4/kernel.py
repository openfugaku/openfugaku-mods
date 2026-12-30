"""Restore DSP program 7's expected words from the build's own firmware."""
from hashlib import sha256
from pathlib import Path
import struct

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator
from tools import firmware_registry as registry

TABLE = Path(__file__).parent / 'arch/arm32/dsp_kernel.generated.csv'
# The reviewed sequence of (address, original, replacement) triples, little endian.
RECORDS = '7ebd805541b53897c25dec57100b86b0e1b9910ed07ed125f213c3c8f15ab82e'


def hooks(table, read_word):
    digest = sha256()
    rows = ['#include "x70mod.h"', '']
    for line in table.splitlines():
        if not line or line.startswith('#'):
            continue
        address, replacement = (int(field, 16) for field in line.split(','))
        original = read_word(address)
        digest.update(struct.pack('<III', address, original, replacement))
        rows.append(f'FM_HOOK_WORD({address:#010x}, {replacement:#010x}, {original:#010x}, FM_PHASE_STARTUP);')
    if digest.hexdigest() != RECORDS:
        raise StockInputError('Fast Clarity DSP program 7 differs from the reviewed patch')
    return '\n'.join(rows) + '\n'


def generate(out, firmware_id):
    stock = StockInputs(firmware_id)
    source = hooks(TABLE.read_text(), stock.word)
    for path in (TABLE, registry.source_path(stock.entry)):
        stock.inputs[str(path.relative_to(registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'dsp_kernel.generated.c').write_text(source)
    return stock.inputs


if __name__ == '__main__':
    run_generator(generate)
