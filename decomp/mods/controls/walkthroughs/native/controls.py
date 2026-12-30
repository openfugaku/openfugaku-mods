"""Every enrolled native action remains an executable choice requirement."""
import json

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.observation import shown_texts
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_crawl import norm
from tools.walkthroughs.target import firmware_id
from decomp.mods.lib.bindings.gen_catalog import stock_actions
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs import saved_settings

FIRMWARE=firmware_id()
ACTIONS=stock_actions(FIRMWARE)


def choose(camera,guide,item,index,label):
    camera.open_menu_item(item)
    with guide.step(label):
        select_value(camera,index)
    camera.press('menu')


def binding(camera):
    document=saved_settings.saved(camera)
    assert isinstance(document,dict),document
    return document['controls']['dial']['quick_menu_button']


def saved_control_action(camera,identifier,name):
    """Read the selected control's actual persisted binding surface."""
    document=saved_settings.saved(camera)
    if not isinstance(document,dict):return False
    try:
        native=document.get('stock_choices',{}).get('current',{}).get('values',[])
        matches=[row for row in native if row.get('setting')==identifier]
        if matches:return len(matches)==1 and matches[0].get('value')==name
        return document['controls']['dial'][identifier]['action']==name
    except KeyError:
        return False


def saved_action(camera,name):
    try:return binding(camera)['action']==name
    except (AssertionError, KeyError):return False



def _other_value(menu,action_id):
    current=menu['selected_item']['value']
    choices=[row['value'] for row,status in zip(menu['raw_items'],menu['item_statuses'])
             if status==0 and row['value']!=current]
    assert choices,('Native picker has no different enabled value',action_id,menu)
    return min(choices,key=lambda choice:abs(choice-current))


def _dial_picker(camera,action_id):
    """X30 Q pickers keep the cursor on the item; right enters its value list, which the dial moves forward.
    The target is a visible (status 0) value from that list, other than the current one."""
    camera.press('right',navigation=True)
    camera.wait_until(lambda:camera.render_probe()['ui_idle'],'native Q value list idle')
    menu=camera.menu()
    list_id=menu['menu_id']
    rows=[row['value'] for row in menu['raw_items']]
    value=_other_value(menu,action_id)
    for _ in range(2*len(rows)):
        if camera.menu()['selected_item']['value']==value:return value,list_id,rows
        camera.dial(1)
    raise AssertionError(('Native Q dial could not select',value,camera.menu()))


def _tap_quick_menu(camera,identifier):
    camera.tap_control(identifier)
    if FIRMWARE=='x30-103':
        # X30 Q reports open before its grid cursor reset drains; input sent in that window is lost.
        camera.wait_until(lambda:camera.render_probe()['ui_idle'],'native Q UI idle after '+identifier)


def _leave_menu(camera):
    """Back out while the X30 Q list still reads active, then return to shooting."""
    for _ in range(6):
        if not camera.menu_active():break
        camera.press('back',navigation=True)
    assert not camera.menu_active(),('Native Q stayed open',camera.menu())
    camera.return_to_shooting()


def _focal_picker_readback(camera, guide, action, identifier):
    ui = camera.focalized_ui_menu
    label = action['label']
    session = camera.inventory.qfn['session']

    def picker():
        seen = ui.observed(camera.board)
        if (seen is not None and seen.live_picker and not seen.live_shift
                and norm(shown_texts(seen)['title']) == norm(label)):
            return seen if ui.describe(camera.board) is not None else None

    def open_picker(text):
        with guide.step(text):
            _tap_quick_menu(camera, identifier)
            return camera.wait_until(picker, f'FocalUI {label} picker', track_frames=False)

    def close_picker(button):
        camera.press_and_wait(button, lambda: ui.closed(camera.board) and not camera.word(session),
                              f'FocalUI {label} picker closes')
        camera.return_to_shooting()

    original = open_picker(f'Press {identifier} to open {label}').picker_current
    value = _other_value(camera.menu(), action['id'])
    with guide.step(f'Choose a different {label} value'):
        assert value != original
        select_value(camera, value)
    close_picker('menu')
    reopened = open_picker(f'Press {identifier} to read {label} back')
    assert reopened.picker_current == value, (action['id'], value, reopened.picker_current)
    close_picker('back')


def picker_readback(camera,guide,action, identifier='quick_menu_button'):
    if 'FM_QFn_openDirectPicker' in camera.symbols:
        return _focal_picker_readback(camera, guide, action, identifier)
    item=camera.inventory.items[camera.symbols['qfn_stock_'+action['id']]]
    setting=camera.setting_id(item)
    with guide.step('Press '+identifier+' to open '+action['label']):
        _tap_quick_menu(camera,identifier)
        menu=camera.menu()
        assert menu['setting_id']==setting,menu
    if FIRMWARE!='x30-103':value=_other_value(menu,action['id'])
    with guide.step('Choose a different '+action['label']+' value'):
        if FIRMWARE=='x30-103':value,list_id,rows=_dial_picker(camera,action['id'])
        else:select_value(camera,value)
    if FIRMWARE=='x30-103':
        camera.press('menu')
        _leave_menu(camera)
    else:
        camera.press('menu')
        camera.return_to_shooting()
    with guide.step('Press '+identifier+' to read '+action['label']+' back'):
        _tap_quick_menu(camera,identifier)
        menu=camera.menu()
        if FIRMWARE=='x30-103' and menu['menu_id']==list_id:
            # X30 Q reopens the value list it left, with its cursor on the saved value.
            assert [row['value'] for row in menu['raw_items']]==rows and menu['selected_item']['value']==value,(action['id'],value,menu)
        else:
            assert menu['setting_id']==setting,menu
            assert menu['selected_item']['value']==value,(action['id'],value,menu)
    if FIRMWARE=='x30-103':_leave_menu(camera)
    else:
        camera.press('back');camera.return_to_shooting()


def _advanced_filter_mode(camera,guide):
    """Where ADV. FILTER is a DRIVE mode (X70: the DRIVE list's ADV. FILTER page;
    X-T10: the DRIVE dial's ADV1), stock applies the filter only in that mode:
    choose it in DRIVE. Bodies whose DRIVE list has no ADV. FILTER page (X100T:
    ADVANCED FILTER is a SHOOTING MENU setting) apply it directly, so there is
    no drive mode to choose."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
    from emulator.viewer.x70_110.input_readiness import record_parameters_pending
    from tools.walkthroughs.target import stock_menus
    dial=camera.physical_controls().get('drive_dial')
    if dial is not None:
        index,position=next((index,position['id']) for index,position in enumerate(dial['positions'])
                            if position['id'].startswith('ADV'))
        with guide.step('Turn the DRIVE dial to '+position):camera.move_position('drive_dial',index)
        camera.wait_until(lambda:not record_parameters_pending(camera.board),'DRIVE preview transition',seconds=15)
        camera.return_to_shooting()
        return
    adv={name:code for code,name in StockInputs(FIRMWARE).setting_names.items()}['UI_SETP_ADV_FILTER']
    if not any(node['setting']==adv for node in stock_menus(FIRMWARE).nodes.values()):
        return
    camera.return_to_shooting()
    camera.press('drive',navigation=True)
    with guide.step('Choose ADV. in DRIVE'):
        camera.until('down',lambda menu:menu['setting_id']==adv,18)
    camera.wait_until(lambda:not record_parameters_pending(camera.board),'DRIVE preview transition',seconds=15)
    camera.press('menu')
    camera.return_to_shooting()


def action_choice(index,action):
    initial=ACTIONS[0 if index>1 else 1]['id']
    files={'FUJIMOD/SETTINGS.JSN':json.dumps({'controls':{'dial':{'version':3,'quick_menu_button':{'action':initial}}}}).encode('ascii')}
    @card_files(files)
    @walkthrough('Bind Q to '+action['label']+' and use its native value',role='test',feature='unlocked_controls')
    def apply(camera,guide):
        camera.return_to_shooting()
        camera.open_menu_item('bindings_row_quick_menu_button')
        choose(camera,guide,'bindings_row_quick_menu_button',index,'Choose '+action['label'])
        def verify(camera,guide):
            camera.return_to_shooting()
            camera.wait_until(lambda:saved_action(camera,action['id']),'committed native action on the card',seconds=10)
            if action['id']=='rec_adv_mode_filter':_advanced_filter_mode(camera,guide)
            picker_readback(camera,guide,action)
        camera.verify_option('bindings_row_quick_menu_button',index,verify)
    apply.walkthrough_factory=True
    return apply


for _index,_action in enumerate(ACTIONS,1):
    globals()['action_'+_action['id']]=action_choice(_index,_action)


@card_files({'FUJIMOD/SETTINGS.JSN':json.dumps({'controls':{'dial':{'version':3,
    'quick_menu_button':{'action':ACTIONS[0]['id']}}}}).encode('ascii')})
@walkthrough('Retain Q stock behavior',role='test',feature='unlocked_controls')
def stock_q(camera,guide):
    camera.return_to_shooting();camera.open_menu_item('bindings_row_quick_menu_button')
    choose(camera,guide,'bindings_row_quick_menu_button',0,'Choose DEFAULT')
    def verify(camera,guide):
        camera.return_to_shooting()
        with guide.step('Press Q to open the native Quick Menu'):
            camera.press('q')
            assert camera.menu()['menu_id']==camera.catalog.grid['menu_code'],camera.menu()
    camera.verify_option('bindings_row_quick_menu_button',0,verify)
