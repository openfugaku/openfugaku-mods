"""X-T20 control assignment, input lifecycle, stock pass-through and card reload.

The provider is a test fixture registered under the SNAP FOCUS identity. Inputs
use the shared scanner path and native UI event flags; no binding RAM is seeded.
"""
import importlib
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.bringup.control_mod import documents
from tools.sd_boot import xpp_mods
from tools import stock_facts

graph=importlib.import_module('decomp.mods.controls.tests.controls_menu_graph')
helpers=graph.camera_helpers
MOD=Path(__file__).resolve().parents[1]
SETTINGS='FUJIMOD/SETTINGS.JSN'
BUTTONS=(('AE-LOCK',0,1,'ae_lock_button'),('AF-LOCK',1,2,'af_lock_button'))
DIAL_SCHEMA=json.loads((MOD.parent/'lib/settings/schemas/controls_dial.schema.json').read_text())['properties']
DIAL_ACTION_DEFAULTS={field:record['properties']['action'].get('default','stock')
                      for field,record in DIAL_SCHEMA.items()
                      if 'action' in record.get('properties',{})}
BUTTON_FIELDS=frozenset(field for field,record in DIAL_SCHEMA.items()
                        if 'action_selected' in record.get('properties',{}))
pytestmark=pytest.mark.timeout(1200,method='thread')
PHASE_CAPACITY=128
# BUTTON/DIAL SETTING lists DIAL SETTING below FUNCTION (Fn) SETTING and Q BUTTON last. The page has the
# dials and levers in lib/bindings' row order. A control with positions opens a page of its FUNCTION and
# one row for each position.
DIAL_SETTING_ROW = 2
Q_BUTTON_ROW = 12
CONTROL_LABELS = ('EV DIAL', 'FRONT COMMAND DIAL', 'FRONT COMMAND DIAL PRESS',
                  'REAR COMMAND DIAL', 'REAR COMMAND DIAL PRESS', 'DRIVE DIAL',
                  'SHUTTER DIAL', 'AUTO LEVER', 'FOCUS MODE')
POSITION_LABELS = ('EV DIAL', 'DRIVE DIAL', 'SHUTTER DIAL', 'AUTO LEVER', 'FOCUS MODE')
FUNCTION_ROW, FIRST_POSITION_ROW = 0, 1

PROVIDER_C=r'''#include "fm_event.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fujimod_binding_provider.h"
#include "fujimod_binding_config.h"
#include "fujimod_binding_actions.h"
#include "ui/record/ui_input_settings.h"
#include "actions.generated.h"

enum { PHASE_CAPACITY=@PHASE_CAPACITY@ };
volatile unsigned int test_key_presses[64],test_key_repeats[64],test_key_releases[64];
volatile unsigned int test_lock_events[2][3],test_lock_consumed[2][3];
volatile unsigned int test_button_events[6][3],test_button_consumed[6][3];
volatile unsigned int test_phase_count,test_phase_overflow;
volatile unsigned int test_phase_key[PHASE_CAPACITY],test_phase_value[PHASE_CAPACITY];
volatile unsigned int test_provider_invokes,test_provider_status;
volatile unsigned int test_native_fn_invokes;
volatile unsigned int test_ev_events[8],test_ev_event_codes[8],test_ev_consumed[8];
volatile unsigned int test_ev_snapshots,test_ev_snapshot_status,test_ev_iso,test_ev_read;
volatile unsigned int test_ev_context,test_ev_binding,test_ev_mode,test_ev_effective,test_ev_profile;
volatile unsigned int test_ev_stored,test_ev_custom;
volatile unsigned int test_command_events,test_command_code,test_command_consumed;
volatile unsigned int test_command_input_events,test_command_input_code,test_command_input_context;
volatile unsigned int test_command_input_iso,test_command_input_iso_index,test_command_input_iso_next;
volatile unsigned int test_command_iso,test_command_ev_read;
volatile unsigned int test_control_positions[8];
volatile unsigned int test_shutter_events[16],test_shutter_event_codes[16],test_shutter_consumed[16];
volatile unsigned int test_shutter_iso,test_shutter_stock_key,test_shutter_binding;
volatile unsigned int test_lever_events[2],test_lever_event_codes[2],test_lever_consumed[2];
volatile unsigned int test_lever_iso,test_lever_stock_key,test_lever_binding;
volatile unsigned int test_focus_events[3],test_focus_event_codes[3],test_focus_consumed[3];
volatile unsigned int test_focus_iso,test_focus_stock_key,test_focus_binding,test_focus_mode;
volatile unsigned int test_position_defaults[16];
unsigned int ui_setting_current_value(unsigned int setting);
unsigned int exposure_compensation_current_key(void);
unsigned int iso_profile_current_row(unsigned int record_mode);
unsigned int shutter_dial_group_key(void);
unsigned int auto_lever_group_key(void);
unsigned int focus_mode_selector_key(void);
extern volatile int fujimod_bindings[];
static int ev_index(unsigned int code)
{
    switch(code){case 12351:return 0;case 12332:return 1;case 12335:return 2;
    case 12338:return 3;case 12341:return 4;case 12344:return 5;case 12347:return 6;
    case 12350:return 7;default:return -1;}
}
static int shutter_index(unsigned int code)
{
    switch(code){case 12315:return 0;case 12316:return 1;case 12317:return 2;
    case 12318:return 3;case 12319:return 4;case 12320:return 5;case 12322:return 6;
    case 12323:return 7;case 12324:return 8;case 12325:return 9;case 12326:return 10;
    case 12327:return 11;case 12328:return 12;case 12329:return 13;case 12330:return 14;
    case 12331:return 15;default:return -1;}
}
static int lever_index(unsigned int code){return code==8225?0:code==8224?1:-1;}
static int focus_index(unsigned int code){return code==23?0:code==24?1:code==25?2:-1;}
static int test_button_index(unsigned int code)
{switch(code){case 32:return 0;case 2:return 1;case 5:return 2;case 3:return 3;case 4:return 4;case 8223:return 5;default:return -1;}}
static int command_event(unsigned int code)
{return code==35||code==36||code==37||code==60||code==61||code==8223;}
static void capture_controls(void)
{
    unsigned int position;
    test_ev_context=x70_menu_rec_without_active_menu();
    test_ev_binding=(unsigned int)fujimod_bindings[3];
    test_ev_mode=ui_input_settings.record_mode;
    test_ev_effective=ui_setting_current_value(544);
    test_ev_profile=iso_profile_current_row(ui_input_settings.record_mode);
    test_ev_iso=action_current(bindings_action(test_ev_binding));
    test_ev_read=exposure_compensation_current_key();
    test_ev_stored=ui_setting_current_value(0x2d8);
    test_ev_custom=ui_setting_current_value(0x2d9);
    test_command_iso=test_ev_iso;
    test_command_ev_read=test_ev_read;
    for(position=0;position<8;++position)
        test_control_positions[position]=bindings_position_value(3,position);
    test_shutter_binding=(unsigned int)fujimod_bindings[9];
    test_shutter_iso=action_current(bindings_action(test_shutter_binding));
    test_shutter_stock_key=shutter_dial_group_key();
    for(position=0;position<16;++position)
        test_position_defaults[position]=bindings_position_value(9,position);
    test_lever_binding=(unsigned int)fujimod_bindings[10];
    test_lever_iso=action_current(bindings_action(test_lever_binding));
    test_lever_stock_key=auto_lever_group_key();
    test_focus_binding=(unsigned int)fujimod_bindings[11];
    test_focus_iso=action_current(bindings_action(test_focus_binding));
    test_focus_stock_key=focus_mode_selector_key();
    test_focus_mode=input_focus_mode;
    ++test_ev_snapshots;
}
static int capture_filter(unsigned int code,unsigned int operation,unsigned int phase)
{
    (void)operation;
    if(phase==X70_MENU_KEY_PRESS&&(ev_index(code)>=0||shutter_index(code)>=0||
        lever_index(code)>=0||focus_index(code)>=0||command_event(code)))
        if(x70_menu_post(capture_controls))test_ev_snapshot_status=1;
    return 0;
}

static int lock_index(unsigned int code){return code==8227?0:code==8228?1:-1;}
static unsigned int phase_column(unsigned int phase)
{return phase==X70_MENU_KEY_PRESS?0:phase==X70_MENU_KEY_REPEAT?1:2;}
static void observe(unsigned int code,unsigned int operation,unsigned int phase)
{
    int lock=lock_index(code);
    int button=test_button_index(code);
    (void)operation;
    if(code<64){
        if(phase==X70_MENU_KEY_PRESS)++test_key_presses[code];
        if(phase==X70_MENU_KEY_REPEAT)++test_key_repeats[code];
        if(phase==X70_MENU_KEY_RELEASE)++test_key_releases[code];
    }
    if(lock>=0){
        ++test_lock_events[lock][phase_column(phase)];
    }
    if(button>=0)++test_button_events[button][phase_column(phase)];
    if(command_event(code)&&phase==X70_MENU_KEY_PRESS){
        const struct fujimod_action *action=bindings_action((int)fujimod_bindings[3]);
        unsigned int current=action_current(action);
        int index=action_index(action,current);
        ++test_command_input_events;test_command_input_code=code;
        test_command_input_context=x70_menu_rec_without_active_menu();
        test_command_input_iso=current;
        test_command_input_iso_index=index<0?0xffffffffu:(unsigned int)index;
        test_command_input_iso_next=index<0?ACTION_VALUE_NONE:action_key(action,(unsigned int)index+1);
    }
}
static void result(unsigned int code,unsigned int operation,unsigned int phase,int consumed)
{
    int lock=lock_index(code);
    int ev=ev_index(code);
    int shutter=shutter_index(code);
    int lever=lever_index(code);
    int focus=focus_index(code);
    int button=test_button_index(code);
    (void)operation;
    if(lock>=0)test_lock_consumed[lock][phase_column(phase)]=!!consumed;
    if(button>=0)test_button_consumed[button][phase_column(phase)]=!!consumed;
    if(ev>=0&&phase==X70_MENU_KEY_PRESS){
        ++test_ev_events[ev];test_ev_event_codes[ev]=code;test_ev_consumed[ev]=!!consumed;
    }
    if(shutter>=0&&phase==X70_MENU_KEY_PRESS){
        ++test_shutter_events[shutter];test_shutter_event_codes[shutter]=code;
        test_shutter_consumed[shutter]=!!consumed;
    }
    if(lever>=0&&phase==X70_MENU_KEY_PRESS){
        ++test_lever_events[lever];test_lever_event_codes[lever]=code;
        test_lever_consumed[lever]=!!consumed;
    }
    if(focus>=0&&phase==X70_MENU_KEY_PRESS){
        ++test_focus_events[focus];test_focus_event_codes[focus]=code;
        test_focus_consumed[focus]=!!consumed;
    }
    if(command_event(code)&&phase==X70_MENU_KEY_PRESS){
        ++test_command_events;test_command_code=code;test_command_consumed=!!consumed;
    }
}
static int permitted(void){return x70_menu_rec_without_active_menu();}
static void invoke(void){++test_provider_invokes;}
static void trigger_phase(enum x70_trigger_phase phase,unsigned int key)
{
    unsigned int index=test_phase_count;
    if(index<PHASE_CAPACITY){test_phase_key[index]=key;test_phase_value[index]=phase;}
    else test_phase_overflow=1;
    test_phase_count=index+1;
}
static void native_fn_action(const struct x70_menu_item *item)
{(void)item;++test_native_fn_invokes;}
X70_MENU_ITEM(test_native_fn_action_item, COMMAND)={
    .label="NATIVE FN ACTION",
    .fn_action=native_fn_action,
    .fn_action_identity=X70_ACTION_SNAP_FOCUS,
};
static const char *label(const struct fujimod_action *action)
{(void)action;return "SNAP FOCUS";}
static const struct fujimod_action_ops action_ops={.label=label};
static const struct fujimod_action action={&action_ops,0};
static const struct xpp_binding_provider provider={
    .binding=FUJIMOD_BINDING_SNAP_FOCUS,
    .action=&action,
    .trigger={.permitted=permitted,.invoke=invoke,.phase=trigger_phase,.hold=1},
    .default_control="af_lock_button",
};
static void initialize(void)
{
    x70_menu_input_observer=observe;
    FM_Input_keyFilterResultObserver=result;
    test_ev_snapshot_status=FM_Input_keyFilterRegister(capture_filter);
}
FM_ON(FM_BootSettings,initialize);
static void register_provider(void)
{test_provider_status=bindings_xpp_register_provider(&provider);}
FM_ON(FM_BootSettings,register_provider);
'''


def build_card(tmp_path):
    observer=tmp_path/'provider-fixture'
    observer.mkdir()
    (observer/'observer.c').write_text(PROVIDER_C.replace('@PHASE_CAPACITY@',str(PHASE_CAPACITY)))
    (observer/'mod.json').write_text(json.dumps(dict(name='controls-button-provider-fixture',flags='-mlong-calls')))
    build=xpp_mods.request_build('xt20-211',[MOD,observer],tmp_path/'build')
    manifest=json.loads((build/'manifest.json').read_text())
    xpp_mods.compose_card('xt20-211',build,tmp_path/'card')
    target_doc=json.loads((registry.ROOT/'decomp/mods/targets/xt20-211.json').read_text())
    facts=json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    identities=json.loads((MOD.parent/'lib/settings/action-identities.json').read_text())
    binding=next(row['id'] for row in identities['bindings'] if row['name']=='snap_focus')
    iso_binding=next(row['id'] for row in identities['bindings'] if row['name']=='iso')
    drive_binding=next(row['id'] for row in identities['bindings'] if row['name']=='drive')
    return dict(ffboot=(tmp_path/'card/ffboot.bin').read_bytes(),
        symbols={name:int(value,16) for name,value in manifest['symbols'].items()},
        stock={name:int(value,16) for name,value in target_doc['symbols'].items()},
        facts=facts,binding=binding,iso_binding=iso_binding,drive_binding=drive_binding)


def boot_card(card,tmp_path,files,label):
    board,options=helpers.boot_seeded(card['ffboot'],files)
    cam=helpers.Camera(board,card['facts'],options['xpp_adc']['samples'])
    cam.root=tmp_path/label
    cam.root.mkdir()
    cam.symbols=card['symbols']
    cam.stock=dict(card['stock'])
    cam.stock['recmenu_tab_table']=card['facts']['menu_tree']['value']['nodes']['0']['address']
    cam.run(600_000_000)
    return cam


def word(cam,name,index=0):
    return graph.word(cam,name,index)


def card_settings(cam):
    from fujimod._native.emulator import NativeError
    try:return bytes(cam.board.native.card_read('sd',SETTINGS))
    except NativeError:return None


def saved_action(document,field):
    return json.loads(document).get('controls',{}).get('dial',{}).get(field,{}).get('action','stock')


def saved_dial_action(dial,field):
    binding=dial.get(field)
    if field not in DIAL_ACTION_DEFAULTS or not isinstance(binding,dict):return None
    action=binding.get('action',DIAL_ACTION_DEFAULTS[field])
    if not isinstance(action,str):return None
    if field in BUTTON_FIELDS and binding.get('action_selected') is not True:return None
    return action


def wait_saved(cam,actions):
    for _ in range(50):
        document=card_settings(cam)
        if document:
            dial=json.loads(document).get('controls',{}).get('dial',{})
            if isinstance(dial,dict) and all(saved_dial_action(dial,field)==action
                                             for field,action in actions.items()):
                return document
        cam.run(20_000_000)
    raise AssertionError(('button assignments not saved',actions,card_settings(cam)))


def saved_positions(document,field):
    return json.loads(document).get('controls',{}).get('dial',{}).get(field,{}).get('positions',[])


def wait_saved_values(cam,actions,positions):
    for _ in range(50):
        document=card_settings(cam)
        if (document and all(saved_action(document,field)==action for field,action in actions.items())
                and all(saved_positions(document,field)==values for field,values in positions.items())):
            return document
        cam.run(20_000_000)
    raise AssertionError(('control bindings not saved',actions,positions,card_settings(cam)))


def turn_ev(cam, key, index):
    before = word(cam, 'test_ev_snapshots')
    analog_position(cam, key, 'test_ev_events', index)
    cam.run(200_000_000)
    assert word(cam, 'test_ev_snapshots') > before
    assert word(cam, 'test_ev_snapshot_status') == 0


def native_ev_state(cam):
    # Stock eExposure and its converted current-settings packet byte (+0x25).
    return (word(cam, 'test_ev_read'), word(cam, 'test_ev_stored'), word(cam, 'test_ev_custom'),
            cam.board.read_physical(0x1158dae, 1)[0], cam.board.read_physical(0xfd4b2d, 1)[0])


def stock_action_ids():
    ledger=registry.path(registry.load('xt20-211'),'ledger')/'binding-actions.json'
    return [action['id'] for action in json.loads(ledger.read_text())['stock_actions']]


def stock_action_count():
    return len(stock_action_ids())


def stock_action_choice(action_id,drive_control=False):
    if drive_control:
        assert action_id=='drive'
        return 1
    return 1+stock_action_ids().index(action_id)  # DEFAULT occupies choice zero.


def provider_choice():
    return 1+stock_action_count()  # Providers follow the stock action choices.


def action_choice_count(drive_control=False):
    if drive_control:
        return 2  # DRIVE is the sole action exposed for the drive dial.
    return 2+stock_action_count()  # DEFAULT, stock actions, and the fixture provider.


def assign_iso(cam, title, control_index, iso_binding, position_control=False):
    table = open_function(cam, title)
    assert graph.state(cam)[2]==action_choice_count() and graph.state(cam)[1]==0
    graph.go(cam,graph.state(cam)[0],stock_action_choice('iso'))
    graph.step(cam,'EXE_M')
    assert word(cam,'fujimod_bindings',control_index)==iso_binding
    if position_control:
        # The accepted function lists its values: the page gains the positions.
        assert graph.state(cam)[:3] == (table, FUNCTION_ROW, FIRST_POSITION_ROW + 20)
        cam.fresh_frame()
        cam.save(cam.root / 'ev-position-row-after-accept.png')
        page = table
        graph.go(cam, page, FIRST_POSITION_ROW)
        graph.step(cam,'RIGHT')
        assert graph.state(cam)[2]==26
        # ISO AUTO3 is the final native row. This edit is distinct from the
        # default AUTO1 value and makes the saved C assignment unambiguous.
        graph.go(cam,graph.state(cam)[0],25)
        graph.step(cam,'EXE_M')
        assert graph.state(cam)[0]==page
    graph.leave(cam)


def open_buttons(cam):
    graph.step(cam,'EXE_M')
    graph.step(cam,'LEFT')
    graph.go(cam,cam.stock['recmenu_tab_table'],5)
    graph.step(cam,'RIGHT')
    graph.go(cam,cam.stock['setup_table'],3)
    graph.step(cam,'RIGHT')
    assert graph.state(cam)[0]==cam.stock['setup_button_table']
    assert graph.state(cam)[2] == Q_BUTTON_ROW + 1


def open_controls(cam, title):
    """The page that lists the control, and its row there."""
    buttons = cam.stock['setup_button_table']
    table, _, _, opened = graph.state(cam)
    if table != buttons or not opened & 0xff:
        open_buttons(cam)
    if title == 'Q BUTTON':
        return buttons, Q_BUTTON_ROW
    graph.go(cam, buttons, DIAL_SETTING_ROW)
    graph.step(cam, 'RIGHT')
    return graph.state(cam)[0], CONTROL_LABELS.index(title)


def open_position_page(cam, title):
    """The page of a control with positions."""
    table, row = open_controls(cam, title)
    graph.go(cam, table, row)
    graph.step(cam, 'RIGHT')
    page = graph.state(cam)[0]
    assert cam.word(page) & 0xffff == cam.word(cam.stock['setup_save_table']) & 0xffff
    return page


def open_function(cam, title):
    """Open the chooser of the control's function; the table its row is on."""
    if title in POSITION_LABELS:
        table, row = open_position_page(cam, title), FUNCTION_ROW
    else:
        table, row = open_controls(cam, title)
    graph.go(cam, table, row)
    graph.step(cam, 'RIGHT')
    return table


def open_fn(cam, slot):
    open_buttons(cam)
    graph.go(cam, cam.stock['setup_button_table'], 1)
    graph.step(cam, 'RIGHT')
    graph.go(cam, graph.state(cam)[0], slot)
    graph.step(cam, 'RIGHT')
    assert graph.state(cam)[0] == cam.stock['setup_func_set_table']


def assign(cam, title, control_index):
    open_function(cam, title)
    assert graph.state(cam)[2]==action_choice_count()
    if graph.state(cam)[1]!=0:
        # Explicit DEFAULT suppresses a provider-declared AF-L default before
        # assigning the action through the ordinary chooser path.
        graph.go(cam,graph.state(cam)[0],0)
        graph.step(cam,'EXE_M')
        graph.step(cam,'RIGHT')
        assert graph.state(cam)[1]==0
    # The fixture provider follows all stock actions in the chooser.
    graph.go(cam,graph.state(cam)[0],provider_choice())
    assert word(cam,'fujimod_bindings',control_index)!=0
    graph.step(cam,'EXE_M')
    graph.leave(cam)


def saved_legacy_buttons(fields):
    return {'version': 3, **{field: {'action': 'snap_focus', 'action_selected': True}
                            for field in fields}}


def phase_log(cam,start=0):
    count=word(cam,'test_phase_count')
    overflow=word(cam,'test_phase_overflow')
    assert count<=PHASE_CAPACITY and overflow==0, ('trigger phase log overflow',count,overflow)
    return [(word(cam,'test_phase_key',i),word(cam,'test_phase_value',i))
            for i in range(start,count)]


def press_assigned(cam,key):
    before=word(cam,'test_phase_count')
    cam.press(key,hold=30_000_000,after=80_000_000,
        held_until=lambda:word(cam,'test_phase_count')>before,
        until=lambda:word(cam,'test_phase_count')>=before+2)
    return phase_log(cam,before)


def cancel_assigned(cam,key,event):
    before=word(cam,'test_phase_count')
    def leave_rec_when_owned():
        if word(cam,'test_phase_count')<=before:return False
        # Stop the physical PLAY hold when native mode changes, keeping
        # the assigned key down until its REC context is actually lost.
        cam.press('K_PLAY',hold=30_000_000,after=0,
            held_until=lambda:cam.board.read_physical(cam.stock['ui_mode'],1)[0]==4)
        assert cam.board.read_physical(cam.stock['ui_mode'],1)[0]==4
        return True
    cam.press(key,hold=30_000_000,after=50_000_000,held_until=leave_rec_when_owned)
    assert phase_log(cam,before)==[(event,0),(event,3)]
    cam.press('K_PLAY',hold=30_000_000,after=100_000_000)
    assert cam.board.read_physical(cam.stock['ui_mode'],1)[0]==3


def press_default(cam,key,index):
    base=index*3
    before=tuple(word(cam,'test_lock_events',base+i) for i in range(3))
    cam.press(key,hold=30_000_000,after=100_000_000,
        held_until=lambda:word(cam,'test_lock_events',base)>before[0])
    after=tuple(word(cam,'test_lock_events',base+i) for i in range(3))
    assert after[0]==before[0]+1 and after[2]==before[2]+1,(key,before,after)
    assert word(cam,'test_lock_consumed',base)==0
    assert word(cam,'test_lock_consumed',base+2)==0


def assert_iso_step(cam):
    """One consumed turn or press advances the native ISO ladder by one row."""
    before = word(cam, 'test_command_input_iso')
    expected = word(cam, 'test_command_input_iso_next')
    assert expected != before
    assert word(cam, 'test_command_iso') == expected


# CMD_PUSH/event35 has no checked scanner input; rear CMD2_PUSH/event8223 is physical.
LIFECYCLE_BUTTONS=(
    ('FUNCTION',12,0,'fn1_button',32),
    ('UP',13,1,'selector_up_button',2),
    ('RIGHT',14,3,'selector_right_button',5),
    ('DOWN',15,4,'selector_down_button',3),
    ('LEFT',16,2,'selector_left_button',4),
    ('CMD2_PUSH',7,None,'command_dial_press',8223),
)


DRIVE_ROW = 'DRIVE DIAL'
DRIVE_CONTROL = 8
DRIVE_VALUES = ('movie', 'BKT1', 'BKT2', 'ch', 'cl', 's', 'adv1', 'adv2',
                'multiple_exposure', 'panorama')


def drive_dial(cam, key):
    if key.startswith('row-'):
        _, ids = documents('xt20-211')
        witness = next(row['scanner']['witness'] for row in ids['inputs'] if row['id'] == key)
    else:
        witness = cam.rows[key]
    cam.board.native.xpp_adc_input('adc',witness['source'],
        (cam.cfg(witness['upper'])+cam.cfg(witness['lower']))//2)
    cam.board.write_physical(helpers.POLL_COUNTER,(8).to_bytes(4,'little'))
    cam.run(600_000_000)

def drive_state(cam):
    settings = cam.stock['input_settings']
    return (cam.word(settings) & 0xff, cam.word(settings + 4) & 0xff,
            cam.board.read_physical(0x011cfa69, 1)[0])


SHUTTER_ROW = 'SHUTTER DIAL'
SHUTTER_CONTROL=9
LEVER_ROW = 'AUTO LEVER'
LEVER_CONTROL=10
SHUTTER_INPUTS=['S-A','S-1/4000','S-1/2000','S-1/1000','S-1/500','S-1/250',
                'S-1/125','S-1/60','S-1/30','S-1/15','S-1/8','S-1/4','S-1/2',
                'S-1/1','S-T','S-B']
SHUTTER_KEYS=[12315,12316,12317,12318,12319,12320,12322,12323,12324,12325,
              12326,12327,12328,12329,12330,12331]
SHUTTER_DEFAULTS=[32,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15]
LEVER_DEFAULTS=[11,32]


def analog_position(cam,debug_key,name,index,budget=200_000_000):
    """Hold an ADC position and wait for its scanner event at `name[index]`."""
    witness=cam.rows[debug_key]
    cam.board.native.xpp_adc_input('adc',witness['source'],
        (cam.cfg(witness['upper'])+cam.cfg(witness['lower']))//2)
    cam.board.write_physical(helpers.POLL_COUNTER,(8).to_bytes(4,'little'))
    before=word(cam,name,index)
    for _ in range(4):
        cam.run(budget)
        if word(cam,name,index)>before:
            return
    raise AssertionError((debug_key,'no scanner event',word(cam,name,index),before))


def bind_position_iso(cam, title, control_index, iso_binding, positions, edit_position, edit_iso_row):
    """Bind one position control to ISO from BUTTON/DIAL SETTING and edit one position."""
    open_function(cam, title)
    assert graph.state(cam)[2]==action_choice_count() and graph.state(cam)[1]==0
    graph.go(cam,graph.state(cam)[0],stock_action_choice('iso'))
    graph.step(cam,'EXE_M')
    assert word(cam,'fujimod_bindings',control_index)==iso_binding
    graph.leave(cam)
    page = open_position_page(cam, title)
    assert graph.state(cam)[2] == FIRST_POSITION_ROW + positions
    graph.go(cam, page, FIRST_POSITION_ROW + edit_position)
    graph.step(cam,'RIGHT')
    values=graph.state(cam)[0]
    assert graph.state(cam)[2]>=26,(graph.state(cam),positions,edit_position)
    graph.go(cam,values,edit_iso_row)
    graph.step(cam,'EXE_M')
    assert graph.state(cam)[0]==page
    graph.leave(cam)


FOCUS_ROW = 'FOCUS MODE'
FOCUS_CONTROL=11
FOCUS_INPUTS=['MF_AF_A','MF_AF_C','MF_AF_M']
FOCUS_KEYS=[23,24,25]
FOCUS_DEFAULTS=[32,29,28]
# The selector's two GPIO inputs are bank 10 pins 9 and 10 (0xc8d2d8 writes
# 0xc4e138(0xA0009), 0xc8d4a4 writes 0xc4e138(0xA000A)); the stock predicates
# 0xc8b92c/0xc8b89c/0xc8b8e4 read (1,0)=S, (1,1)=C, (0,1)=M.
FOCUS_LEVELS={'MF_AF_A':(True,False),'MF_AF_C':(True,True),'MF_AF_M':(False,True)}


def focus_position(cam,debug_key,name,index,budget=200_000_000):
    """Move the selector and wait for its scanner event at name[index]."""
    pin9,pin10=FOCUS_LEVELS[debug_key]
    cam.board.native.xpp_gpio_input('gpio',10,9,pin9)
    cam.board.native.xpp_gpio_input('gpio',10,10,pin10)
    cam.board.write_physical(helpers.POLL_COUNTER,(8).to_bytes(4,'little'))
    before=word(cam,name,index)
    for _ in range(6):
        cam.run(budget)
        if word(cam,name,index)>before:
            return
    raise AssertionError((debug_key,'no scanner event',word(cam,name,index),before))


def focus_stock_key(mode):
    """The XPP virtual read echoes the native focus mode: 0 -> M, 1..4 -> S, else C."""
    return 25 if mode==0 else 23 if mode<=4 else 24
