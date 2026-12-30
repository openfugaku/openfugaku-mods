"""noise-reduction on the X-T20 2.11 (lib/development/xpp/noise-floor): build-level checks, no
firmware execution.

- The card hooks nr_unit_write's first instruction, and the audit names only the stock-choice
  library's declared bank writer.
- The firmware facts the hook relies on: nr_unit_write(block) is
  colour_unit_descriptor_write(block, 0xf793f0, 0x24); its only caller is a wrapper whose only
  caller passes nr_unit_block; the descriptor table maps the block's words +0x30..+0x70 to
  the unit at 0xfffab000 one to one.
"""
import json
import struct
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

MOD = MODS / 'noise-reduction'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
WRITE_ENTRY = 0xe92d4800                    # push {fp, lr}
DESCRIPTORS, COUNT = 0xf793f0, 0x24
WRAPPER = 0xc48378
UNIT = 0xfffab000
DESCRIPTOR_WRITE = 0xc41d30               # colour_unit_descriptor_write (ledger)

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _target():
    return {k: int(v, 16) for k, v in json.loads(TARGET.read_text())['symbols'].items()}


def _base():
    from tools.sd_boot import xpp_mods
    try:
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    return base.data


def _words(base, address, count):
    return struct.unpack_from(f'<{count}I', base, address)


def _bl_target(site, word):
    offset = (word & 0xffffff) << 2
    offset -= (offset & 0x2000000) << 1
    return site + 8 + offset


def _callers(base, target):
    import numpy
    code = numpy.frombuffer(base, dtype='<u4', count=len(base) // 4)
    sites = numpy.nonzero((code >> 24) == 0xeb)[0] * 4
    return [int(s) for s in sites if _bl_target(int(s), int(code[s // 4])) == target]


@pytest.fixture(scope='module')
def built():
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (MOD,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))
    return json.loads((generation / 'manifest.json').read_text())


def test_the_card_hooks_nr_unit_write(built):
    write = _target()['nr_unit_write']
    words = [w for w in built['words'] if w.get('symbol') == 'nr_unit_write']
    assert len(words) == 1
    assert int(words[0]['address'], 16) == write
    assert int(words[0]['old'], 16) == WRITE_ENTRY
    assert words[0]['name'] == 'nr_xt20_unit_write_entry'


def test_the_audit_names_only_the_declared_bank_writer(built):
    writer, = [row for row in built['audit']['libs'] if row['name'] == 'development/xpp/noise-floor']
    declared = json.loads((MODS / 'lib/development/xpp/noise-floor/lib.json').read_text())['audit']['persistent_writes']
    assert {w['name'] for w in writer['persistent_writes']} == set(declared)
    for audit in built['audit']['mods']:
        assert audit['exceptions'] == audit['persistent_writes'] == []
    for audit in [*built['audit']['mods'], *built['audit']['libs']]:
        for call in audit['writer_calls']:
            assert call['undeclared'] == [], call


def test_the_writer_copies_the_block_to_the_unit():
    base, target = _base(), _target()
    write = target['nr_unit_write']
    assert _words(base, write, 7)[:4] == (
        WRITE_ENTRY,
        0xe28db004,     # add fp, sp, #4
        0xe30913f0,     # movw r1, #0x93f0
        0xe34010f7,     # movt r1, #0xf7       descriptors
    )
    assert _words(base, write + 0x10, 1) == (0xe3a02024,)            # mov r2, #0x24
    assert _bl_target(write + 0x14, _words(base, write + 0x14, 1)[0]) == DESCRIPTOR_WRITE
    entries = _words(base, DESCRIPTORS, 3 * COUNT)
    mapped = {}
    for i in range(COUNT):
        register, offset, words = entries[3 * i:3 * i + 3]
        for k in range(words):
            mapped[offset + 4 * k] = register + 4 * k
    for offset in range(0x30, 0x74, 4):
        assert mapped[offset] == UNIT + offset, hex(offset)


def test_the_only_caller_passes_the_block():
    base, target = _base(), _target()
    assert _callers(base, target['nr_unit_write']) == [WRAPPER + 8]
    site, = _callers(base, WRAPPER)
    block = target['nr_unit_block']
    movw, movt = _words(base, site - 8, 2)
    assert movw == 0xe3000000 | (block & 0xf000) << 4 | (block & 0xfff)            # movw r0, low
    assert movt == 0xe3400000 | (block >> 28) << 16 | (block >> 16 & 0xfff)        # movt r0, high
