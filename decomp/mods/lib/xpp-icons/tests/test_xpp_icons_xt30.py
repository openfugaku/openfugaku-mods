"""xpp-icons on the X-T30 2.01: binding and word-patch contract (no firmware execution).

The overlay5b icon getters and the ten UILIB callers test the icon index with `cmp r3, #0xcf0`
(e3530ecf): the getter bound is +0x0c and the second-table base +0x24/+0x28. icons.S rewrites
the bound to `cmp r3, #0xd00` and points the second table at xpp_icon_table, whose eleven-record
head restates the stock 0xce5..0xcef records. The link zero-pads a short table to the sixteen
reserved slots and refuses more than sixteen collected records. The stock words and the target
rows are pinned in tools/bringup/locators/xt30_201_mod_symbols.py.
"""
import json
import re

import pytest

from tools import firmware_registry as registry
from decomp.tools import (mod, mod_ninja_compile, mod_ninja_link, mod_sd_card_a7,
                          mod_xp4, mod_xpp)

FIRMWARE = 'xt30-201'
LIB = registry.ROOT / 'decomp/mods/lib/xpp-icons'
ICONS_S = (LIB / 'xt30-201/icons.S').read_text()

STOCK_LAST, STOCK_BOUND, CARD_BOUND = 0xce5, 0xcef, 0xd00
STOCK_CMP_WORD, CARD_CMP_WORD = 0xE3530ECF, 0xE3530ED0
ICON_SLOTS = CARD_BOUND - STOCK_BOUND - 1
# (getter, the register its +0x24/+0x28 pair loads the second table into).
GETTERS = tuple((name, int(rt)) for name, rt in
                re.findall(r'^\s+getter (\w+), (\d+)$', ICONS_S, re.M))
CALLERS = tuple(re.findall(r'^\s+bound (icon_id_bound_\w+)$', ICONS_S, re.M))
# The ten callers are the X-T3 5.11 reference sites, by their reference address.
EXPECTED_CALLERS = (
    'icon_id_bound_33b11fc', 'icon_id_bound_33b2d80', 'icon_id_bound_33b30bc',
    'icon_id_bound_33b3320', 'icon_id_bound_33b3a78', 'icon_id_bound_36cbe00',
    'icon_id_bound_36cbe7c', 'icon_id_bound_36d09b4', 'icon_id_bound_36d0e7c',
    'icon_id_bound_36d0f68')


def movw(cond, rd, imm):
    """An A32 movw word."""
    return (cond << 28) | (0x30 << 20) | (((imm) >> 12) << 16) | (rd << 12) | (imm & 0xfff)


def movt(cond, rd, imm):
    """An A32 movt word."""
    return (cond << 28) | (0x34 << 20) | (((imm) >> 12) << 16) | (rd << 12) | (imm & 0xfff)


def ror(value, bits):
    bits %= 32
    return ((value >> bits) | (value << (32 - bits))) & 0xffffffff


def dp_immediate(word):
    """The (Rn, immediate) of an A32 data-processing immediate word."""
    imm12 = word & 0xfff
    return (word >> 16) & 0xf, ror(imm12 & 0xff, 2 * (imm12 >> 8))


def test_icons_s_declares_the_port_contract():
    assert GETTERS == (('icon_width', 1), ('icon_height', 2),
                       ('icon_kind', 2), ('icon_data', 2))
    assert CALLERS == EXPECTED_CALLERS
    assert len(CALLERS) == 10
    assert '.equ STOCK_LAST, 0xce5' in ICONS_S
    assert '.equ STOCK_BOUND, 0xcef' in ICONS_S
    assert '.equ CARD_BOUND, 0xd00' in ICONS_S
    assert '.set __xpp_icon_id_base, 0xff000000 + STOCK_BOUND + 1' in ICONS_S
    assert 0xff000000 + STOCK_BOUND + 1 == 0xff000cf0
    assert '.set __xpp_icon_max_count, CARD_BOUND - STOCK_BOUND - 1' in ICONS_S
    assert ICON_SLOTS == 16


def test_the_head_restates_the_stock_second_table():
    head = STOCK_BOUND - STOCK_LAST + 1
    assert head == 11
    assert '.hword 20, 24' in ICONS_S
    assert '.word 1, icon_last_gvff' in ICONS_S
    assert '.space (STOCK_BOUND - STOCK_LAST) * RECORD' in ICONS_S


def test_the_bound_patches_the_stock_cmp_word():
    assert dp_immediate(STOCK_CMP_WORD) == (3, STOCK_BOUND + 1)
    assert dp_immediate(CARD_CMP_WORD) == (3, CARD_BOUND)
    assert '.word 0xE3530ECF' in ICONS_S
    assert '.word 0xE3530ED0' in ICONS_S


def test_each_getter_patches_the_second_table_at_0x24_and_0x28():
    assert '.word X70MOD_KIND_WORD, \\fn + 0x24' in ICONS_S
    assert '.word X70MOD_KIND_WORD, \\fn + 0x28' in ICONS_S
    assert '\\fn + 0x2c' not in ICONS_S
    for _, rt in GETTERS:
        assert movw(0x8, rt, 0x4338) == (0x83041338 if rt == 1 else 0x83042338)
        assert movt(0x8, rt, 0x68) == (0x83401068 if rt == 1 else 0x83402068)
    assert 'MOVW(HI, \\rt, 0x4338)' in ICONS_S
    assert 'MOVT(HI, \\rt, 0x68)' in ICONS_S


def a7_toolchain():
    """The pinned Arm GNU linker the X-T30 card image links with, or skip."""
    build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
    cpu = mod_xpp.mod_cpu(build_cpu, registry.load(FIRMWARE))
    tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
    if not tools.cc.is_file() or not tools.ld.is_file():
        pytest.skip('Pinned arm-none-eabi toolchain is unavailable')
    return tools


def icon_object(tmp_path, tools, records, max_count=None):
    """Build a body with `records` twelve-byte icon records, optionally bounded.

    The body is a C object: records are arrays in the same `.xpp.icons.*`
    input sections the icon library assembles, and the bounds are absolute
    symbols the linker script reads with DEFINED. `ObjectEdge` declares the
    pinned compiler and its argument list in Ninja.
    """
    source = [
        'asm(".set __xpp_icon_record_size, 12\\n"',
        '    ".global __xpp_icon_record_size\\n"',
        '    ".set __xpp_icon_id_base, 0xff000cf0\\n"',
        '    ".global __xpp_icon_id_base\\n"',
    ]
    if max_count is not None:
        source += [
            f'    ".set __xpp_icon_max_count, {max_count}\\n"',
            '    ".global __xpp_icon_max_count\\n"',
        ]
    source[-1] += ');'
    source.append('const char icons_head[12] '
                  '__attribute__((section(".xpp.icons_head"), aligned(4))) = {0};')
    for index in range(records):
        name = f'icons_r{index:02d}'
        source.append(f'const char {name}[12] '
                      f'__attribute__((section(".xpp.icons.{name}"), aligned(4))) = {{0}};')
    path = tmp_path / 'icons.c'
    path.write_text('\n'.join(source) + '\n')
    return mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(tools.cc, path, ('-marm', '-ffreestanding', '-fno-builtin')),
        root=tmp_path)


def link_icons(tmp_path, tools, obj, *, capture_failure=False):
    """Link the fixture with the generated A7 script through the Ninja link edge."""
    script = tmp_path / 'icons.ld'
    script.write_text(mod_sd_card_a7.linker_script(0x1000, 0x1000))
    return mod_ninja_link.build(
        mod_ninja_link.LinkEdge(tools.ld, script, (obj,)),
        root=tmp_path, capture_failure=capture_failure)


def test_a_target_without_an_icon_reservation_links_cleanly(tmp_path):
    """A body whose icon library defines no __xpp_icon_max_count must still link."""
    tools = a7_toolchain()
    result = link_icons(tmp_path, tools, icon_object(tmp_path, tools, records=3))
    assert mod_ninja_link.placement_refusal(result.diagnostics) is None


def test_the_link_pads_a_short_table_to_the_reserved_slots(tmp_path):
    """Sixteen reserved records: a short table is zero-padded to the reservation."""
    tools = a7_toolchain()
    result = link_icons(tmp_path, tools, icon_object(tmp_path, tools, records=3, max_count=16))
    assert mod_ninja_link.placement_refusal(result.diagnostics) is None
    rodata = mod.read_elf(result.elf.read_bytes())['sections']['.rodata']
    assert len(rodata['data']) == 12 + 16 * 12


def test_more_records_than_the_reservation_fail_to_link(tmp_path):
    """Seventeen collected records against sixteen slots fail with the assertion message."""
    tools = a7_toolchain()
    obj = icon_object(tmp_path, tools, records=17, max_count=16)
    result = link_icons(tmp_path, tools, obj, capture_failure=True)
    refusal = mod_ninja_link.placement_refusal(result.diagnostics)
    assert refusal, 'the over-reserved link reported no failure'
    assert 'mod icon count exceeds the target reservation' in refusal
    assert not result.elf.read_bytes()


def test_lib_json_wires_the_xp4_body():
    meta = json.loads((LIB / 'lib.json').read_text())
    assert FIRMWARE in meta['targets']
    assert meta['xp4']['target_sources'][FIRMWARE] == ['xt30-201/icons.S']
    assert meta['target_libs'][FIRMWARE] == []


def test_mod_xp4_resolves_the_library_for_the_body():
    resolved = mod_xp4.resolve_libraries([dict(libs=['xpp-icons'])], FIRMWARE)
    assert resolved['xpp-icons']['sources'] == ['xt30-201/icons.S']
    assert resolved['xpp-icons']['libs'] == []
