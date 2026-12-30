"""X-T30 II 2.04 NR contracts, read from stock bytes; no mod build or hardware."""
import json
import struct

import pytest
from capstone.arm import ARM_OP_MEM

from tools import firmware_registry as registry
from tools.bringup.locators.firmware_image import FirmwareImage
from tools import stock_facts

FIRMWARE = 'xt30ii-204'
PROPERTY = 0x39d
END = 0x7ffffffe


@pytest.fixture(scope='module')
def stock():
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    symbols = facts['mod_symbols']['value']['symbols']
    return FirmwareImage(FIRMWARE), facts, {name: row['address'] for name, row in symbols.items()}


def _bl_target(image, call):
    word, = image.words(call, 1)
    assert word >> 24 == 0xeb
    return call + 8 + 4 * (((word & 0xffffff) ^ 0x800000) - 0x800000)


def _instructions(image, entry):
    return [ins for lo, hi in image.function_ranges(entry) for ins in image.instructions(lo, hi - lo)]


def test_nr_tables_cover_only_iq_my_menu_and_q(stock):
    image, facts, symbols = stock
    assert facts['menu_setting_names']['value']['UI_SETP_NR'] == PROPERTY
    # The checked menu table array has 1183 distinct headers on this exact image.
    headers = image.words(0x16f08c8, 1183)
    found = [header for header in headers if struct.unpack('<H', image.read(header + 4, 2))[0] == PROPERTY]
    assert set(found) == {symbols[name] for name in (
        'recmenu_nr_table', 'recmenu_nr_alt_table', 'quickmenu_nr_table')}
    assert sorted(image.words(header + 0x1c, 1)[0] for header in found) == [141, 235, 371]


def test_all_stock_rows_are_descending_and_share_the_right_records(stock):
    image, _, symbols = stock
    for stem, names in (
        ('recmenu_nr', ('recmenu_nr_table', 'recmenu_nr_alt_table')),
        ('quickmenu_nr', ('quickmenu_nr_table',)),
    ):
        for name in names:
            assert image.words(symbols[name] + 0x14, 2) == (
                symbols[stem + '_rows'], symbols[stem + '_resources'])
        rows = [image.words(symbols[stem + '_rows'] + 8 * row, 2) for row in range(10)]
        assert rows == [(key, 0) for key in range(8, -1, -1)] + [(END, 0)]


def test_stock_keys_and_develop_levels_are_the_same_zero_to_eight(stock):
    image, _, symbols = stock
    converter, = image.words(symbols['setp_conv_tables'] + 4 * PROPERTY, 1)
    rows = [image.words(converter + 16 * key, 4) for key in range(10)]
    assert [(row[0], row[2]) for row in rows[:9]] == [(key, key) for key in range(9)]
    assert rows[9] == (0xffff,) * 4
    # The profile setter retains every stock level. Its callers pass byte +0x88,
    # unlike X-T3's +0x8c; +0x8c in this profile is a separate strength halfword.
    for key, branch in enumerate(image.words(0x20915c0, 9)):
        instruction, = image.instructions(branch, 4)
        assert instruction.mnemonic == 'mov' and instruction.operands[1].imm == key
    assert image.words(0x2091640, 1) == (0xe2800088,)  # add r0,r0,#0x88
    assert image.words(0x20928d8, 1) == (0xe2840088,)  # add r0,r4,#0x88
    assert _bl_target(image, 0x2091644) == _bl_target(image, 0x20928dc) == 0x20915ac


def test_labels_use_list_popup_text_and_q_tiles(stock):
    image, _, symbols = stock
    menu = [image.words(symbols['recmenu_nr_resources'] + 48 * n, 12) for n in range(9)]
    quick = [image.words(symbols['quickmenu_nr_resources'] + 48 * n, 12) for n in range(9)]
    assert [r[1] for r in menu] == list(range(0x398, 0x3a1))
    assert [r[2] for r in menu] == list(range(0x38f, 0x398))
    assert {r[0] for r in quick} == {0xc6a}
    assert {r[3] for r in quick} == {0xff0008ea}
    assert [r[4] for r in quick] == list(range(0xff0008eb, 0xff0008f4))


def test_develop_calls_each_builder_once_with_its_own_block(stock):
    image, _, symbols = stock
    develop = _instructions(image, image.function_at(symbols['develop_nr_luma_return'])[0])
    for builder, returned, setup in (
        ('nr_luma_build', 'develop_nr_luma_return', (0xe2851002, 0xe1a00004)),
        ('nr_chroma_build', 'develop_nr_chroma_return', (0xe2851d46, 0xe2811012, 0xe1a00004)),
    ):
        call = symbols[returned] - 4
        assert image.words(symbols[builder], 1)[0] >> 16 == 0xe92d
        assert _bl_target(image, call) == symbols[builder]
        assert [i.address for i in develop if i.mnemonic == 'bl' and i.operands[0].imm == symbols[builder]] == [call]
        assert image.words(call - 4 * len(setup), len(setup)) == setup


def test_builders_write_the_luma_offsets_and_four_color_bytes(stock):
    image, _, symbols = stock
    luma = _instructions(image, symbols['nr_luma_build'])
    offsets = [0x2c + 0x18 * group + 4 * n for group in range(3) for n in range(5)]
    for offset in offsets:
        # The builder has two output-copy paths; both use the hook's halfwords.
        assert sum(i.mnemonic == 'strh' and i.operands[-1].type == ARM_OP_MEM
                   and i.reg_name(i.operands[-1].mem.base) == 'sl'
                   and i.operands[-1].mem.disp == offset for i in luma) == 2
    assert any(i.mnemonic.startswith('ldrb') and i.op_str.endswith('[r4, #0x88]') for i in luma)
    assert image.words(0x2086eb0, 1) == (0xe1d438bc,)  # distinct strength halfword
    chroma = _instructions(image, symbols['nr_chroma_build'])
    for offset in range(0x84, 0x88):
        assert sum(i.mnemonic == 'strb' and i.operands[-1].type == ARM_OP_MEM
                   and i.reg_name(i.operands[-1].mem.base) == 'r4'
                   and i.operands[-1].mem.disp == offset for i in chroma) == 1
