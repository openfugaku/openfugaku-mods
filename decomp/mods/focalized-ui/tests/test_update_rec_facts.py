"""The stock facts focalized-ui/update_rec_xp4.c stands on, against each body's firmware image: both hooked words are the
send of a routine that counts UPDATE_REC in ui_update_rec_sent first."""
import json
from pathlib import Path
import struct

import pytest

MODS = Path(__file__).resolve().parents[2]
SOURCES = json.loads((MODS / 'focalized-ui/mod.json').read_text())['xp4']['target_sources']
BODIES = sorted(body for body, names in SOURCES.items() if 'update_rec_xp4.c' in names)
UPDATE_REC, BEFORE = 0x8043, 0x90          # the poster counts at its end, 0x90 bytes after its send
CALLS = {'ui_update_rec_post_call': (0, BEFORE), 'ui_update_rec_forward_call': (-BEFORE, 0)}     # where each one counts


def symbols(body):
    table = json.loads((MODS / f'targets/{body}.json').read_text())['symbols']
    return {name: int(value, 16) for name, value in table.items() if value.startswith('0x')}


def constants(words):
    """The 32-bit numbers a run of instructions builds with movw and movt, and the plain movw ones."""
    low, found = {}, set()
    for word in words:
        half, register = word >> 4 & 0xf000 | word & 0xfff, word >> 12 & 15
        if word >> 20 == 0xe30:
            low[register] = half
            found.add(half)
        elif word >> 20 == 0xe34 and register in low:
            found.add(half << 16 | low[register])
    return found


@pytest.mark.parametrize('body', BODIES)
def test_the_hooked_calls_send_after_counting(body):
    from decomp.tools import mod_port
    try:
        stocks = mod_port.load_target(body)[1]
    except (FileNotFoundError, KeyError, ValueError) as error:      # firmware not materialized
        pytest.skip(str(error))
    names = symbols(body)

    def read(address, count):
        for stock in stocks:
            if stock['base'] <= address < stock['base'] + len(stock['data']):
                return struct.unpack_from(f'<{count}I', stock['data'], address - stock['base'])
        raise AssertionError(f'{address:#x} is in no stock unit')

    for name, (first, last) in CALLS.items():
        site = names[name]
        word, = read(site, 1)
        offset = (word & 0xffffff) - ((word & 0x800000) << 1)
        assert word >> 24 == 0xeb and site + 8 + 4 * offset == names['dispatch_send_message'], (name, hex(word))
        around = constants(read(site + first, (last - first) // 4))
        assert names['ui_update_rec_sent'] in around, (name, sorted(map(hex, around)))
        assert UPDATE_REC in constants(read(site - BEFORE, BEFORE // 4)), name
