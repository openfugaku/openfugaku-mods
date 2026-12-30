"""Native X-T20 contract for registered XPP drive-dial modes."""
import importlib
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from tools import stock_facts

native = importlib.import_module('decomp.mods.controls.tests.xpp_binding_native')
MOD = native.MOD
pytestmark = pytest.mark.timeout(1200, method='thread')


def mode_probe_source(s_code, cl_code):
    return f'''#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fujimod_drive_modes.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_bindings.h"
enum {{ PROBE_S={s_code}, PROBE_CL={cl_code} }};
X70_SHARED volatile unsigned int drive_mode_probe[29];
static unsigned int sequence;
static void enter_mode(void)
{{
    ++drive_mode_probe[8];
    drive_mode_probe[10]=++sequence;
    drive_mode_probe[12]=bindings_drive_mode_active("astro_fake");
    drive_mode_probe[13]=(unsigned int)bindings_drive_dial_position();
    drive_mode_probe[19]=drive_mode_probe[12];
    drive_mode_probe[20]=drive_mode_probe[13];
}}
static void leave_mode(void)
{{
    ++drive_mode_probe[9];
    drive_mode_probe[11]=++sequence;
    drive_mode_probe[14]=bindings_drive_mode_active("astro_fake");
}}
static void observe(unsigned int code,unsigned int argument,unsigned int phase)
{{
    (void)argument;
    if (phase) return;
    ++sequence;
    if(code==PROBE_S) {{ ++drive_mode_probe[15]; drive_mode_probe[16]=sequence; }}
    if(code==PROBE_CL) {{ ++drive_mode_probe[17]; drive_mode_probe[18]=sequence; }}
    drive_mode_probe[19]=bindings_drive_mode_active("astro_fake");
    drive_mode_probe[20]=(unsigned int)bindings_drive_dial_position();
    drive_mode_probe[21]=(unsigned int)x70_menu_rec_without_active_menu();
}}
static void observe_result(unsigned int code,unsigned int operation,unsigned int phase,int consumed)
{{
    (void)operation;
    if (code==PROBE_CL && phase==0) {{
        ++drive_mode_probe[28];
        drive_mode_probe[27]=(unsigned int)!!consumed;
    }}
}}
static void initialize(void)
{{
    const struct fujimod_action *drive;
    drive_mode_probe[0]=bindings_drive_mode_register("astro_fake","ASTRO",enter_mode,leave_mode);
    drive_mode_probe[1]=bindings_drive_mode_register("BadName","BAD",enter_mode,leave_mode);
    drive_mode_probe[2]=bindings_drive_mode_register("s","STOCK COLLISION",enter_mode,leave_mode);
    drive_mode_probe[3]=bindings_drive_mode_register("astro_fake","DUPLICATE",enter_mode,leave_mode);
    drive_mode_probe[4]=bindings_drive_mode_register("astro_two","ASTRO TWO",enter_mode,leave_mode);
    drive_mode_probe[5]=bindings_drive_mode_register("astro_three","ASTRO THREE",enter_mode,leave_mode);
    drive_mode_probe[6]=bindings_drive_mode_register("astro_four","ASTRO FOUR",enter_mode,leave_mode);
    drive_mode_probe[7]=bindings_drive_mode_register("astro_five","ASTRO FIVE",enter_mode,leave_mode);
    drive=bindings_action(FUJIMOD_BINDING_DRIVE);
    drive_mode_probe[22]=action_count(drive);
    drive_mode_probe[23]=action_allowed(drive,action_named(drive,"astro_fake"));
    drive_mode_probe[24]=action_allowed(drive,action_named(drive,"adv1"));
    drive_mode_probe[25]=action_named(drive,"astro_fake");
    x70_menu_input_observer=observe;
    FM_Input_keyFilterResultObserver=observe_result;
}}
FM_ON(FM_BootSettings,initialize);
'''


def build_card(tmp_path):
    controls = json.loads((registry.ROOT /
        'fujimod/catalog/firmware/xt20/2.11/control-ids.generated.json').read_text())
    events = {row['debug_key']: row['event'] for row in controls['inputs']
              if row.get('debug_key') and row.get('event')}
    fixture = tmp_path / 'drive-mode-fixture'
    fixture.mkdir()
    (fixture / 'mod.json').write_text(json.dumps(dict(name='drive-mode-fixture',
        description='Drive mode probe')))
    (fixture / 'probe.c').write_text(mode_probe_source(events['DRV-ONE'], events['DRV-C_L']))
    build = xpp_mods.request_build('xt20-211', [MOD, fixture], tmp_path / 'build')
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card('xt20-211', build, tmp_path / 'card')
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    return dict(ffboot=(tmp_path / 'card/ffboot.bin').read_bytes(),
        symbols={name:int(value, 16) for name, value in manifest['symbols'].items()},
        stock={name:int(value, 16) for name, value in target['symbols'].items()}, facts=facts)


def boot_at_panorama(card, tmp_path, settings):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from tools.emulator.prepare.xpp import card_definition

    firmware = registry.load('xt20-211')
    definition, assets, options = card_definition(resolve_boot('xt20-211'), card['ffboot'],
        storage_profile='profile', camera_settings=verify.SETTINGS,
        card_files={native.SETTINGS:settings})
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    board.latest_frames = {}
    board.native.xpp_adc_input('adc', 1, 996)
    mode_address = card['facts']['ui_mode']['value']
    rec_mode = card['facts']['ui_modes']['value']['rec']
    while board.instructions < 600_000_000:
        board.run(10_000_000)
        for output, sequence, width, height, rgba in board.native.take_frames():
            board.latest_frames[output] = (sequence, width, height, bytes(rgba))
        assert board.failure is None, board.failure
        if board.read_memory(mode_address, 1, 0)[0] == rec_mode:
            break
    else:
        raise AssertionError('preseeded PANO drive position did not reach REC')
    cam = native.helpers.Camera(board, card['facts'], options['xpp_adc']['samples'])
    cam.root = tmp_path / 'camera'
    cam.root.mkdir()
    cam.symbols = card['symbols']
    cam.stock = dict(card['stock'])
    cam.stock['recmenu_tab_table'] = card['facts']['menu_tree']['value']['nodes']['0']['address']
    cam.run(600_000_000)
    return cam


def word(cam, name, index=0):
    return cam.word(cam.symbols[name] + 4 * index)


def dial(cam, name):
    witness = cam.rows[name]
    sample = (cam.cfg(witness['upper']) + cam.cfg(witness['lower'])) // 2
    cam.board.native.xpp_adc_input('adc', witness['source'], sample)
    cam.board.write_physical(native.helpers.POLL_COUNTER, (8).to_bytes(4, 'little'))
    cam.run(600_000_000)


def drive_state(cam):
    words = [cam.word(0x01158d54 + 4 * index) for index in range(2)]
    return words[0] & 0xff, words[1] & 0xff, cam.board.read_physical(0x011cfa69, 1)[0]


def signed32(value):
    return value - (1 << 32) if value & (1 << 31) else value


def test_registered_drive_mode_boot_lifecycle_and_playback_return(tmp_path):
    card = build_card(tmp_path)
    settings = json.dumps({'controls': {'dial': {'version': 3, 'drive_dial': {
        'action': 'drive', 'positions': ['movie', 'BKT1', 'BKT2', 'ch', 'cl', 's',
            'adv1', 'adv2', 'multiple_exposure', 'astro_fake']}}}}).encode()
    cam = boot_at_panorama(card, tmp_path, settings)
    try:
        assert [signed32(word(cam, 'drive_mode_probe', index)) for index in range(8)] == [0, -22, -17, -17, 0, 0, 0, -28]
        assert word(cam, 'drive_mode_probe', 22) == 14
        assert word(cam, 'drive_mode_probe', 23) == 1
        assert word(cam, 'drive_mode_probe', 24) == 0
        assert word(cam, 'drive_mode_probe', 25) == 0x7fff0000
        assert word(cam, 'drive_mode_probe', 8) == 1
        assert word(cam, 'drive_mode_probe', 9) == 0
        assert word(cam, 'drive_mode_probe', 12) == 1
        assert word(cam, 'drive_mode_probe', 13) == 9
        assert word(cam, 'drive_mode_probe', 15) >= 1
        assert word(cam, 'drive_mode_probe', 16) < word(cam, 'drive_mode_probe', 10)
        assert drive_state(cam)[1:] == (0, 4)

        cam.press('EXE_M', hold=30_000_000, after=100_000_000)
        cam.press('DOWN', hold=30_000_000, after=100_000_000)
        assert word(cam, 'drive_mode_probe', 8) == 1
        assert word(cam, 'drive_mode_probe', 9) == 0
        assert word(cam, 'drive_mode_probe', 19) == 1
        assert word(cam, 'drive_mode_probe', 21) == 0
        cam.press('DISP_B', hold=30_000_000, after=100_000_000)
        cam.press('DISP_B', hold=30_000_000, after=300_000_000)
        assert word(cam, 'drive_mode_probe', 8) == 1
        assert word(cam, 'drive_mode_probe', 9) == 0
        assert word(cam, 'drive_mode_probe', 12) == 1
        assert word(cam, 'drive_mode_probe', 13) == 9
        assert word(cam, 'drive_mode_probe', 19) == 1
        assert word(cam, 'drive_mode_probe', 21) == 1

        dial(cam, 'DRV-C_L')
        assert word(cam, 'drive_mode_probe', 9) == 1
        assert word(cam, 'drive_mode_probe', 14) == 0
        assert word(cam, 'drive_mode_probe', 11) < word(cam, 'drive_mode_probe', 18)
        assert word(cam, 'drive_mode_probe', 19) == 0
        assert drive_state(cam)[1:] == (1, 4)

        dial(cam, 'DRV-PANO')
        assert word(cam, 'drive_mode_probe', 8) == 2
        assert word(cam, 'drive_mode_probe', 9) == 1
        assert word(cam, 'drive_mode_probe', 12) == 1
        assert word(cam, 'drive_mode_probe', 13) == 9
        assert word(cam, 'drive_mode_probe', 16) < word(cam, 'drive_mode_probe', 10)

        before_play = drive_state(cam)
        cam.press('K_PLAY', hold=30_000_000, after=100_000_000)
        assert cam.board.read_memory(card['facts']['ui_mode']['value'], 1, 0)[0] == 4
        cam.press('DISP_B', hold=30_000_000, after=100_000_000)
        assert word(cam, 'drive_mode_probe', 8) == 2
        assert word(cam, 'drive_mode_probe', 9) == 1
        assert word(cam, 'drive_mode_probe', 19) == 1
        cam.press('K_PLAY', hold=30_000_000, after=300_000_000)
        assert cam.board.read_memory(card['facts']['ui_mode']['value'], 1, 0)[0] == 3
        cam.press('DISP_B', hold=30_000_000, after=300_000_000)
        cam.run(300_000_000)
        assert word(cam, 'drive_mode_probe', 8) == 2
        assert word(cam, 'drive_mode_probe', 9) == 1
        assert word(cam, 'drive_mode_probe', 12) == 1
        assert word(cam, 'drive_mode_probe', 13) == 9
        assert word(cam, 'drive_mode_probe', 19) == 1
        assert word(cam, 'drive_mode_probe', 16) < word(cam, 'drive_mode_probe', 10)
        assert drive_state(cam) == before_play
        cam.run(300_000_000)
        assert word(cam, 'drive_mode_probe', 8) == 2  # no duplicate enter after REC settles

        before_cl_events = word(cam, 'drive_mode_probe', 28)
        cam.press('K_PLAY', hold=30_000_000, after=100_000_000)
        assert cam.board.read_memory(card['facts']['ui_mode']['value'], 1, 0)[0] == 4
        dial(cam, 'DRV-C_L')
        assert word(cam, 'drive_mode_probe', 9) == 1
        assert word(cam, 'drive_mode_probe', 19) == 0
        assert word(cam, 'drive_mode_probe', 27) == 0
        assert word(cam, 'drive_mode_probe', 28) == before_cl_events + 1
        cam.press('K_PLAY', hold=30_000_000, after=300_000_000)
        assert cam.board.read_memory(card['facts']['ui_mode']['value'], 1, 0)[0] == 3
        cam.press('DISP_B', hold=30_000_000, after=300_000_000)
        cam.run(300_000_000)
        assert word(cam, 'drive_mode_probe', 9) == 2
        assert word(cam, 'drive_mode_probe', 8) == 2
        assert word(cam, 'drive_mode_probe', 19) == 0
        assert word(cam, 'drive_mode_probe', 27) == 0
        # Stock already applied CL during playback; REC return posts nothing more.
        assert word(cam, 'drive_mode_probe', 28) == before_cl_events + 1
        assert drive_state(cam)[1:] == (1, 4)
    finally:
        cam.board.close()
