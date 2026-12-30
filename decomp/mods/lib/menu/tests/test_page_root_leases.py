"""Actual ARM allocator with explicit isolated menu/cursor inputs, no callees replaced."""
from pathlib import Path
import json

import pytest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
BASE = ROOT / '.tools/menu-page-roots-contracts'
BASE.mkdir(parents=True, exist_ok=True)
from decomp.tools import mod_port
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from emulator.boards.boot_profile import resolve_boot
from tools.bringup.emulator_target import RECIPES


LEASE_EXPORTS = (
    'lease_fixture_setup', 'lease_fixture_open', 'lease_fixture_select', 'lease_fixture_back',
    'lease_fixture_foreign', 'lease_fixture_foreign_pointer', 'lease_fixture_current',
    'lease_fixture_close', 'lease_fixture_stock_parent', 'lease_fixture_stock_list',
    'x70_menu_page_roots_sync', 'x70_menu_page_roots_leave_closed',
)
FIRMWARE = 'xe2-411'


@pytest.fixture(scope='module')
def compiled():
    build = modtest.shared('xe2-411-tests')
    manifest = json.loads((build / 'manifest.json').read_text())
    with (build / 'mods.elf').open('rb') as stream:
        symbols = {row.name: row['st_value'] for row in
                   ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    target, _, _, _ = mod_port.load_target(FIRMWARE)
    symbols = {**mod_port.stock_symbols(target), **symbols}
    payloads = tuple((int(row['address'], 16), (build / row['file']).read_bytes())
                     for row in manifest['regions'])
    assert set(LEASE_EXPORTS) <= symbols.keys()
    assert {'menu_cursor', 'menu_tree_roots'} <= symbols.keys()
    return FIRMWARE, build, payloads, symbols


@pytest.fixture
def caller(compiled, request):
    firmware, build, payloads, symbols = compiled
    recipe = RECIPES[firmware]
    profile = resolve_boot(firmware, configuration_id=recipe.configuration_id,
                           overlays=recipe.overlays)
    options = dict(profile=profile, stock_units=('kernel0',))
    sections = tuple(row['name'] for row in profile.manifest['sections']) + ('kernel0',)
    harness = FirmwareHarness(**options, sections=sections, ram_fixture=(),
                              payloads=payloads, fetch_guard=True)
    calls = []

    def call(name, *args):
        result = harness.call(symbols[name], args, max_instructions=100_000)
        assert result['returned'] and result['failure'] is None, result
        calls.append(dict(name=name, args=args, result=result))
        return result['return_value']

    def word(address):
        return int.from_bytes(harness.read(address, 4), 'little')

    call('lease_fixture_setup')
    cursor, roots = symbols['menu_cursor'], symbols['menu_tree_roots']
    report_dir = BASE / 'page-root-lease-contracts' / firmware
    report_dir.mkdir(parents=True, exist_ok=True)
    # Native saved[188] is the adjacent history, never a fourth transport slot.
    canary = bytes.fromhex('a1b2c3d4') * 10
    harness.write(cursor + 0x12c0, canary)
    yield call, word, harness, cursor, roots
    assert harness.read(cursor + 0x12c0, len(canary)) == canary
    name = request.node.originalname
    (report_dir / (name + '.json')).write_text(json.dumps(dict(
        firmware=firmware, scope='isolated compiled allocator; explicit fixture inputs',
        calls=calls), indent=2) + '\n')
    harness.board.close()


def test_sibling_reuse_preserves_each_logical_cursor(caller):
    call, word, harness, cursor, roots = caller
    for page in range(7):
        root = call('lease_fixture_open', page)
        assert root in (161, 162, 165)
        assert word(cursor + 0xfd0 + 4 * root) == 16 * page
        call('lease_fixture_select', 2)
        call('lease_fixture_back')
    for page in range(7):
        root = call('lease_fixture_open', page)
        assert word(cursor + 0xfd0 + 4 * root) == 16 * page + 2
        call('lease_fixture_back')


def test_xe2_shape_page_uses_its_reserved_root(caller, compiled):
    call, word, harness, cursor, roots = caller
    assert call('lease_fixture_open', 7) == 144
    assert word(roots + 4 * 144) == word(cursor)
    assert call('lease_fixture_open', 0) == 162
    assert call('lease_fixture_open', 1) == 165
    call('lease_fixture_back')
    call('lease_fixture_back')
    call('lease_fixture_back')
    assert word(roots + 4 * 144) == 0
    assert call('lease_fixture_open', 0) == 161


def test_ancestor_leases_and_capacity_refusal(caller, compiled):
    call, word, harness, cursor, roots = caller
    leased = [call('lease_fixture_open', page) for page in range(3)]
    assert set(leased) == {161, 162, 165}
    nodes = [word(roots + 4 * root) for root in leased]
    before = call('lease_fixture_current')
    assert call('lease_fixture_open', 3) == 0xffffffff
    assert call('lease_fixture_current') == before
    call('lease_fixture_back')
    assert word(roots + 4 * leased[2]) == 0
    assert [word(roots + 4 * root) for root in leased[:2]] == nodes[:2]
    assert call('lease_fixture_open', 3) == leased[2]


def test_active_foreign_root_is_skipped(caller):
    call, word, harness, cursor, roots = caller
    call('lease_fixture_foreign', 161, 1)
    foreign = call('lease_fixture_foreign_pointer')
    assert call('lease_fixture_open', 0) in (162, 165)
    assert word(roots + 4 * 161) == foreign


def test_inactive_foreign_root_is_never_borrowed(caller):
    call, word, harness, cursor, roots = caller
    call('lease_fixture_foreign', 161, 0)
    foreign = call('lease_fixture_foreign_pointer')
    assert call('lease_fixture_open', 0) in (162, 165)
    assert word(roots + 4 * 161) == foreign
    call('lease_fixture_back')
    assert word(roots + 4 * 161) == foreign


def test_foreign_replacement_is_never_clobbered(caller):
    call, word, harness, cursor, roots = caller
    assert call('lease_fixture_open', 0) == 161
    call('lease_fixture_foreign', 161, 0)
    foreign = call('lease_fixture_foreign_pointer')
    call('x70_menu_page_roots_sync')
    assert word(roots + 4 * 161) == foreign


def _stock_list_id(word, call):
    index = word(call('lease_fixture_stock_parent'))
    return index if 0 < index < 188 else 1


def test_closed_card_cursor_returns_to_its_stock_list(caller):
    """A half-press over nested cards: the closed cursor is the stock list's,
    at the row its history saved, so stock's close and reopen know the menu."""
    call, word, harness, cursor, roots = caller
    call('lease_fixture_open', 0)
    inner = call('lease_fixture_open', 1)
    assert word(cursor + 0x1360) == 4
    assert call('lease_fixture_close') == inner
    assert call('lease_fixture_current') == call('lease_fixture_stock_parent')
    assert word(cursor + 0x1360) == 2
    # history[2] is the canary: the list's saved position.
    assert word(cursor + 0x8) == word(cursor + 0x12c0 + 2 * 16)
    assert word(cursor + 0x1368) == 0
    # The id a close over the cards completes as (POWER OFF, half-press): the
    # list's own index, or the SHOOTING MENU when the harness list has none.
    assert call('lease_fixture_stock_list') == _stock_list_id(word, call)


def test_open_or_stock_cursor_is_left_alone(caller):
    call, word, harness, cursor, roots = caller
    call('lease_fixture_open', 0)
    page = call('lease_fixture_current')
    call('x70_menu_page_roots_leave_closed')
    assert call('lease_fixture_current') == page
    # Open on a card, the stock list is still the cards' opener.
    assert call('lease_fixture_stock_list') == _stock_list_id(word, call)
    call('lease_fixture_back')
    assert call('lease_fixture_close') == 0xffffffff
    assert call('lease_fixture_current') == call('lease_fixture_stock_parent')
    assert word(cursor + 0x1360) == 3
