"""X-T20 stock pickers as bindings: assignment, use in REC, card round trip.

Two pilot actions (legacy QUALITY on the Q button and HIGHLIGHT assigned in
DIAL SETTING) are stepped in REC, checked through the stock getter, saved,
and reloaded from the camera-written SD card file. A value
list is screenshotted to show the stock caption resources drawn by stock.
Dynamic range is assigned in the value-list test only: at the REC ISO the body
refuses DR200/400, so it cannot demonstrate a stock-value change here.
"""
import importlib
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from tools import stock_facts

graph = importlib.import_module('decomp.mods.controls.tests.controls_menu_graph')
helpers = graph.camera_helpers
binding_native = importlib.import_module('decomp.mods.controls.tests.xpp_binding_native')
MOD = Path(__file__).resolve().parents[1]
pytestmark = pytest.mark.timeout(1200, method='thread')
SETTINGS = binding_native.SETTINGS

PROVIDER_C = r'''#include "fm_event.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fujimod_binding_actions.h"
#include "fujimod_actions.h"
#include "bindings_catalog.h"
#include "ui/record/ui_input_settings.h"

volatile unsigned int test_key_presses[64], test_key_repeats[64], test_key_releases[64];
volatile unsigned int test_captures, test_capture_code, test_capture_phase;
volatile unsigned int test_button_value, test_dial_value, test_fn_color_value;
unsigned int ui_setting_current_value(unsigned int setting);

/* The stock getter of the setting the bound stock action applies. */
static unsigned int stock_value(int control)
{
    int binding = fujimod_bindings[control];
    unsigned int index;
    if (binding == FUJIMOD_BINDING_STOCK) return 0;
    for (index = 0; index < FUJIMOD_STOCK_PICKER_COUNT; ++index)
        if (fujimod_stock_actions[index].binding == binding)
            return ui_setting_current_value(fujimod_stock_actions[index].setting);
    return 0;
}

static int watched(unsigned int code)
{ return code == 42 || code == 60 || code == 61 || code == 8223 || code == 8227 || code == 21 || code == 22; }

/* The filter runs before the binding acts; post the read to the UI task so it
 * sees the applied stock value (the same deferred snapshot the ISO test uses). */
static void snapshot(void)
{
    test_button_value = stock_value(0);   /* Q button */
    test_dial_value = stock_value(6);     /* rear command dial */
    for (unsigned int index = 0; index < FUJIMOD_STOCK_PICKER_COUNT; ++index)
        if (fujimod_stock_actions[index].binding == FUJIMOD_BINDING_STILLCOLOR)
            test_fn_color_value = ui_setting_current_value(fujimod_stock_actions[index].setting);
    ++test_captures;
}

static int capture_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (watched(code) && (phase == X70_MENU_KEY_PRESS || phase == X70_MENU_KEY_RELEASE)) {
        test_capture_code = code;
        test_capture_phase = phase;
        x70_menu_post(snapshot);
    }
    return 0;
}

static void observe(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code < 64) {
        if (phase == X70_MENU_KEY_PRESS) ++test_key_presses[code];
        if (phase == X70_MENU_KEY_REPEAT) ++test_key_repeats[code];
        if (phase == X70_MENU_KEY_RELEASE) ++test_key_releases[code];
    }
}

static void initialize(void)
{
    x70_menu_input_observer = observe;
    test_captures = FM_Input_keyFilterRegister(capture_filter);
}
FM_ON(FM_BootSettings, initialize);
'''


def build_card(tmp_path):
    observer = tmp_path / 'stock-caption-observer'
    observer.mkdir()
    (observer / 'observer.c').write_text(PROVIDER_C)
    (observer / 'mod.json').write_text(json.dumps(dict(name='controls-stock-caption-observer', flags='-mlong-calls')))
    build = xpp_mods.request_build('xt20-211', [MOD, observer], tmp_path / 'build')
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card('xt20-211', build, tmp_path / 'card')
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    identities = json.loads((MOD.parent / 'lib/settings/action-identities.json').read_text())
    ids = {row['name']: row['id'] for row in identities['bindings']}
    ledger = registry.path(registry.load('xt20-211'), 'ledger') / 'binding-actions.json'
    order = [action['id'] for action in json.loads(ledger.read_text())['stock_actions']]
    return dict(ffboot=(tmp_path / 'card/ffboot.bin').read_bytes(),
                symbols={name: int(value, 16) for name, value in manifest['symbols'].items()},
                stock={name: int(value, 16) for name, value in target['symbols'].items()},
                facts=facts, ids=ids, order=order)


def word(cam, name, index=0):
    return graph.word(cam, name, index)


def assign(cam, title, control, action_id, card):
    binding_native.open_function(cam, title)
    for _ in range(20):                     # the popup catalog refreshes on the UI task
        if graph.state(cam)[2] > 1:
            break
        cam.run(100_000_000)
    count = graph.state(cam)[2]
    assert count == 1 + len(card['order']), ('stock action list size', count, card['order'])
    graph.go(cam, graph.state(cam)[0], 1 + card['order'].index(action_id))
    graph.step(cam, 'EXE_M')
    assert word(cam, 'fujimod_bindings', control) == card['ids'][action_id]
    graph.leave(cam)


def capture(cam, key):
    """Press and release a watched key; return the applied stock values."""
    before = word(cam, 'test_captures')
    cam.press(key, hold=30_000_000, after=100_000_000,
              held_until=lambda: word(cam, 'test_captures') > before)
    for _ in range(40):
        if word(cam, 'test_captures') > before:
            break
        cam.run(20_000_000)
    return stock_values(cam)


def stock_values(cam):
    return word(cam, 'test_button_value'), word(cam, 'test_dial_value')


def test_stock_caption_actions_assign_use_save_and_reload(tmp_path):
    reason = helpers.available()
    if reason:
        pytest.skip(reason)
    card = build_card(tmp_path)
    legacy = b'{"controls":{"dial":{"version":3,"quick_menu_button":{"action":"quality","action_selected":true}}}}'
    cam = binding_native.boot_card(card, tmp_path, {SETTINGS: legacy}, 'stock-caption-assign')
    try:
        assert word(cam, 'test_captures') == 0
        assert word(cam, 'fujimod_bindings', 0) == card['ids']['quality']
        assert binding_native.card_settings(cam) == legacy
        assign(cam, 'REAR COMMAND DIAL', 6, 'highlight', card)
        saved = binding_native.wait_saved(
            cam, {'quick_menu_button': 'quality', 'command_dial': 'highlight'})
        binding_native.graph.leave(cam)

        # In REC the stock getters change when the assigned inputs are used.
        baseline = capture(cam, 'CMD2_PUSH')      # unbound: reads the current values
        after = capture(cam, 'K_Q')               # steps the stock quality
        assert after[0] != baseline[0], ('Q button did not change the stock quality',
                                         baseline, after)
        dial_before = stock_values(cam)[1]
        captures = word(cam, 'test_captures')
        cam.board.native.encoder_cycles('controls-encoder-rear', 1)
        cam.run(200_000_000)
        for _ in range(40):
            if word(cam, 'test_captures') > captures:
                break
            cam.run(20_000_000)
        cam.run(200_000_000)
        assert word(cam, 'test_captures') > captures, 'rear dial turn reached no capture'
        assert stock_values(cam)[1] != dial_before, (
            'rear dial did not change the stock highlight', dial_before, stock_values(cam),
            'captures', word(cam, 'test_captures'),
            'last code/phase', word(cam, 'test_capture_code'), word(cam, 'test_capture_phase'))
        cam.save(cam.root / 'stock-actions-rec.png')
        saved = binding_native.wait_saved(
            cam, {'quick_menu_button': 'quality', 'command_dial': 'highlight'})
    finally:
        cam.board.close()

    # Cold reload of the camera-written card file: both bindings survive and
    # still drive their stock settings.
    cam = binding_native.boot_card(card, tmp_path, {SETTINGS: saved}, 'stock-caption-reload')
    try:
        assert word(cam, 'fujimod_bindings', 0) == card['ids']['quality']
        assert word(cam, 'fujimod_bindings', 6) == card['ids']['highlight']
        assert binding_native.card_settings(cam) == saved
        baseline = capture(cam, 'CMD2_PUSH')
        after = capture(cam, 'K_Q')
        assert after[0] != baseline[0], ('reloaded quality binding did not step', baseline, after)
    finally:
        cam.board.close()


def test_stock_picker_value_list_draws_its_own_captions(tmp_path):
    reason = helpers.available()
    if reason:
        pytest.skip(reason)
    card = build_card(tmp_path)
    cam = binding_native.boot_card(card, tmp_path, {}, 'stock-caption-values')
    try:
        # Quality on the EV dial, then its first position editor's value list.
        assign(cam, 'EV DIAL', 3, 'quality', card)
        assert word(cam, 'fujimod_bindings', 3) == card['ids']['quality']
        page = binding_native.open_position_page(cam, 'EV DIAL')
        assert graph.state(cam)[2] == binding_native.FIRST_POSITION_ROW + 20, graph.state(cam)
        graph.go(cam, page, binding_native.FIRST_POSITION_ROW)
        graph.step(cam, 'RIGHT')
        state = graph.state(cam)
        assert state[2] == 5, ('quality value list size', state)
        resources = cam.word(state[0] + 20)
        captions = [cam.word(resources + 48 * index + 8) for index in range(state[2])]
        # Stock caption resources, not mod text declarations: small, distinct ids.
        assert all(0 < caption < 0x10000 for caption in captions), captions
        assert len(set(captions)) == len(captions), captions
        cam.run(400_000_000)
        cam.save(cam.root / 'quality-value-list.png')
        binding_native.graph.leave(cam)
    finally:
        cam.board.close()
