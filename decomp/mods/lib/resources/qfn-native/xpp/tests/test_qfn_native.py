"""resources/qfn-native on X-T20 2.11 (xpp/README.md), through the QFN NATIVE TEST mod
(qfn_test/).

The build test checks that enrollment adds no stock hook: the card's hook and boot words are
the ones the same items and late-start function install without the object. The graph-board
test boots the card to REC and reads what late start recorded: the actions.def enrollments
(a value item and an action-only item) and bind succeed, and the four enrollments the object
must refuse are refused with their status bits.
"""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

ASPECT_TESTS = Path(__file__).resolve().parents[5] / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

MOD = Path(__file__).resolve().parent / 'qfn_test'
BAD_DECLARATION, NOT_ON_CARD, TILE = 1, 2, 4   # x70_qfn_native_status bits (qfn_native.c)
ASSIGN_Q, ASSIGN_FN = 1, 2

# The same items and late-start function, without the object.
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
static int act(const struct x70_menu_item *item, int event) { (void)item; (void)event; return 0; }
X70_MENU_ITEM(reference_value_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8120, .label = "QFN VALUE",
    .dynamic_choices = &choices, .choice_capacity = 2, .q_assignable = 1,
};
X70_MENU_ITEM(reference_action_item, COMMAND) = {
    .parent = &ui_setup_menu_node, .key = 0x8121, .label = "QFN ACTION", .activate = act,
};
X70_MENU_ITEM(reference_fn_only_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8123, .label = "QFN FN ONLY",
    .dynamic_choices = &choices, .choice_capacity = 2,
};
static void start(void) { reference_value = 0; }
XPP_LATE_START(start);
'''

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _build(directory):
    from decomp.tools import mod_ninja_xpp
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (directory,), target=FIRMWARE, mode='image', region='located-0'))
    return build, json.loads((build / 'manifest.json').read_text())


def _stock_words(manifest):
    """The stock words a card writes: where, what was there, and the stock symbol."""
    return sorted((word['address'], word['old'], word['symbol']) for word in manifest['words'])


def test_enrollment_installs_no_stock_hook(tmp_path):
    reference = tmp_path / 'reference'
    reference.mkdir()
    (reference / 'reference.c').write_text(REFERENCE)
    (reference / 'mod.json').write_text(json.dumps(dict(
        name='reference', targets=[FIRMWARE], sources=['reference.c'],
        libs=['menu-setup', 'xpp-settings'])))
    _, with_qfn = _build(MOD)
    _, without = _build(reference)
    names = set(with_qfn['symbols'])
    assert {'x70_qfn_menu_register', 'x70_qfn_native_bind'} <= names
    # The assignment views, pickers and catalog builders stay undefined on this body.
    assert not {'x70_qfn_open_picker', 'x70_qfn_native_value_node', 'x70_qfn_register',
                'x70_qfn_native_assignment_node'} & names
    assert _stock_words(with_qfn) == _stock_words(without)


@pytest.fixture(scope='module')
def qfn_camera(tmp_path_factory):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-qfn-native')
    build, manifest = _build(MOD)
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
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
def test_enrollment_at_late_start(qfn_camera):
    camera = qfn_camera
    # actions.def: both enrollments and bind succeed, as a shared mod's init expects.
    assert signed(word(camera, 'qfn_test_status')) == 0
    assert signed(word(camera, 'qfn_test_bind')) == 0
    assert word(camera, 'qfn_test_rows') == 1
    assert word(camera, 'qfn_test_actions') == 1
    assert word(camera, 'qfn_test_value_owner') == camera.symbols['qfn_test_value_item']
    assert word(camera, 'qfn_test_action_owner') == camera.symbols['qfn_test_action_item']
    assert word(camera, 'qfn_test_assignments') == (ASSIGN_Q | ASSIGN_FN) | ASSIGN_FN << 4
    # Refused: the same adapter again, a default tile, an undeclared item, Q without q_assignable.
    assert signed(word(camera, 'qfn_test_again')) == -1
    assert signed(word(camera, 'qfn_test_tile')) == -1
    assert signed(word(camera, 'qfn_test_undeclared')) == -1
    assert signed(word(camera, 'qfn_test_fn_only')) == -1
    assert word(camera, 'qfn_test_native_status') == BAD_DECLARATION | NOT_ON_CARD | TILE
    assert word(camera, 'xpp_menu_status') == 0
