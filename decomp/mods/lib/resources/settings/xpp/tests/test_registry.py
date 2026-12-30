"""resources/settings' registry on X-T20 2.11 (xpp/README.md), through the REGISTRY TEST mod
(registry_test/).

The build test checks that the registry adds no stock hook: the card's hook and boot words
are the ones the same mod's menu and late-start libraries install without it. The graph-board
test boots the card to REC and presses UP, so the mod's key filter records what the registry
reports for its X70_MENU_ITEM, for the registration made at late start and for an id nothing
owns.
"""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

ASPECT_TESTS = Path(__file__).resolve().parents[5] / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

MOD = Path(__file__).resolve().parent / 'registry_test'
SETTING_FIRST, SETTING_LIMIT, VALUE_NONE = 0x7000, 0x7100, 0x7ffffffe
ITEM_IDS = 8                       # XPP_MENU_ENTRIES: ids 0x7000..0x7007 are items
DUPLICATE, BAD_DECLARATION = 2, 1  # enum x70_mod_setting_error

# The same item and a late-start function, without the registry.
REFERENCE = r'''
#include "x70_menu.h"
#include "xpp_settings.h"

extern struct x70_menu_node ui_setup_menu_node;
volatile int reference_value;
static const char *const names[] = { "OFF", "ON" };
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index < 2 ? names[index] : ""; }
static int current(const struct x70_menu_item *item) { (void)item; return reference_value; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; reference_value = (int)index; }
static const struct x70_menu_choices choices = { count, label, current, apply, 0 };
X70_MENU_ITEM(reference_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8110, .label = "REGISTRY ITEM",
    .dynamic_choices = &choices, .choice_capacity = 2,
};
static void start(void) { reference_value = 0; }
XPP_LATE_START(start);
'''

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _build(directory):
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (directory,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))
    return generation, json.loads((generation / 'manifest.json').read_text())


def _stock_words(manifest):
    """The stock words a card writes: where, what was there, and the stock symbol."""
    return sorted((word['address'], word['old'], word['symbol']) for word in manifest['words'])


def test_the_registry_installs_no_stock_hook(tmp_path):
    reference = tmp_path / 'reference'
    reference.mkdir()
    (reference / 'reference.c').write_text(REFERENCE)
    (reference / 'mod.json').write_text(json.dumps(dict(
        name='reference', targets=[FIRMWARE], sources=['reference.c'],
        libs=['menu-setup', 'xpp-settings'])))
    _, with_registry = _build(MOD)
    _, without = _build(reference)
    names = set(with_registry['symbols'])
    assert {'x70_mod_setting_register', 'x70_mod_setting_id_for_owner', 'x70_mod_setting_current',
            'x70_mod_setting_is_registered', 'x70_mod_setting_preview',
            'x70_stock_choice_changed'} <= names
    assert _stock_words(with_registry) == _stock_words(without)


@pytest.fixture(scope='module')
def registry_camera(tmp_path_factory):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-registry')
    generation, manifest = _build(MOD)
    xpp_mods.compose_card(FIRMWARE, generation, root / 'card')
    board, options, result = verify.ready_board(FIRMWARE, (root / 'card/ffboot.bin').read_bytes(), 600_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    cam.run(400_000_000)
    yield cam
    board.close()


def word(camera, name):
    return camera.word(camera.symbols[name])


def signed(value):
    return value - (1 << 32) if value & 0x80000000 else value


# A strict graph-board boot takes minutes; the default pytest timeout is 60 s.
@pytest.mark.timeout(1800, method='thread')
def test_registry_answers_for_an_item_and_a_registration(registry_camera):
    camera = registry_camera
    # Late start: one registration; the same owner again and an id in the item range refused.
    assert signed(word(camera, 'registry_test_register')) == 0
    assert signed(word(camera, 'registry_test_again')) == -1
    assert signed(word(camera, 'registry_test_range')) == -1
    assert word(camera, 'registry_test_status') == DUPLICATE | BAD_DECLARATION
    assert word(camera, 'registry_test_count') == 1
    assert signed(word(camera, 'registry_test_filter')) == 0
    presses = word(camera, 'registry_test_presses')
    camera.press('UP')
    assert word(camera, 'registry_test_presses') == presses + 1
    # The registration: an automatic id past the item ids, its declaration's current().
    setting = word(camera, 'registry_test_setting_id')
    assert SETTING_FIRST + ITEM_IDS <= setting < SETTING_LIMIT
    assert word(camera, 'registry_test_setting_current') == 3
    assert word(camera, 'registry_test_setting_registered') == 1
    # The item: lib/menu's settings identity, its current choice, no preview in REC.
    item = word(camera, 'registry_test_item_id')
    assert SETTING_FIRST <= item < SETTING_FIRST + ITEM_IDS
    assert item == word(camera, 'registry_test_item_setting')
    assert word(camera, 'registry_test_item_current') == word(camera, 'registry_test_value')
    assert word(camera, 'registry_test_item_registered') == 1
    assert word(camera, 'registry_test_item_preview') == 0
    # Nothing owns the last id.
    assert word(camera, 'registry_test_unowned_current') == VALUE_NONE
    assert word(camera, 'registry_test_unowned_registered') == 0
    assert word(camera, 'xpp_menu_status') == 0
