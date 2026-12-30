"""The composite DRIVE action presents the same ND values through native Fn/Q."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.function import assign_function
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.framing.quick import _assign_tile,_dial_to
from .controls import result
from .pixels import assert_q_value
ITEM='qfn_stock_drive'
LABELS=('AUTO','ND2','ND4','ND8','ND16')

def ready(kind):
    @still_capture_inputs
    @walkthrough('Assign composite DRIVE to '+kind.upper())
    def prepare(camera,guide):
        camera.prepare_still_capture()
        with guide.step('Select a one-second shutter'):
            camera.set_control_position('shutter_speed_dial','1',lambda:camera.word(camera.symbols['ui_input_settings']+0xb0)==28)
        camera.set_focus_mode('mf')
        if kind=='fn':assign_function(camera,guide,ITEM)
        else:
            with guide.step('Hold Q to edit the quick menu'):
                camera.hold_until('q',lambda menu:menu['pointer']==camera.address('edit_quick_menu'))
            _assign_tile(camera,guide,ITEM,row=2,column=4)
    prepare.walkthrough_factory=True
    return prepare
fn_ready=ready('fn')
q_ready=ready('q')

def open_picker(camera,kind):
    if kind=='q':
        camera.press('q',navigation=True);camera.select_q_tile(2,4)
        assert camera.q_assignment(7)==ITEM
    else:
        camera.press('fn')
        target=camera.setting_id(camera.inventory.items[camera.symbols[ITEM]])
        camera.wait_until(lambda:camera.menu_is_open() and camera.menu()['setting_id']==target,'native DRIVE Fn picker')

def choose(camera,kind,value):
    if kind=='q':_dial_to(camera,ITEM,value)
    else:select_choice(camera,value)

def option(kind,index):
    @still_capture_inputs
    @walkthrough('Set '+LABELS[index]+' through DRIVE on '+kind.upper(),start_from=fn_ready if kind=='fn' else q_ready)
    def selected(camera,guide):
        with guide.step('Open composite DRIVE on '+kind.upper()):open_picker(camera,kind)
        value=camera.inventory.items[camera.symbols[ITEM]]['choice_capacity']-5+index
        generation=camera.word(camera.symbols['software_nd_control']+12)
        with guide.step('Preview SOFTWARE ND '+LABELS[index]):
            choose(camera,kind,value)
            assert camera.word(camera.symbols['software_nd_control']+12)==generation
            if kind=='q':assert_q_value(camera,index+1)
        camera.press('menu')
        def verify(camera,guide):
            with guide.step('View '+LABELS[index]+' in shooting mode'):result(camera,index+1)
        camera.verify_option(ITEM,value,verify)
    selected.walkthrough_factory=True
    return selected
for _kind in ('fn','q'):
    for _index,_name in enumerate(('auto','nd2','nd4','nd8','nd16')):
        globals()[_kind+'_'+_name]=option(_kind,_index)

def cancel(kind,parent):
    @still_capture_inputs
    @walkthrough('Cancel a composite DRIVE preview on '+kind.upper(),start_from=parent)
    def discarded(camera,guide):
        with guide.step('Preview STILL IMAGE'):
            open_picker(camera,kind);choose(camera,kind,0)
        with guide.step('Cancel and retain ND4'):
            camera.press('back');result(camera,3)
    discarded.walkthrough_factory=True
    return discarded
fn_cancel=cancel('fn',fn_nd4)
q_cancel=cancel('q',q_nd4)

def stock(kind,parent):
    @still_capture_inputs
    @walkthrough('Select STILL IMAGE through DRIVE on '+kind.upper(),start_from=parent)
    def selected(camera,guide):
        with guide.step('Select STILL IMAGE'):
            open_picker(camera,kind);choose(camera,kind,0);camera.press('menu')
        with guide.step('Return to ordinary shooting'):
            base=camera.symbols['software_nd_control']
            camera.wait_until(lambda:camera.word(base+8) in (0,6),'stock DRIVE completion',seconds=30)
            assert camera.word(base+24)==0
            assert camera.word(base)==camera.word('software_nd_user_selected')==0
            assert camera.word('software_nd')==0
            assert camera.word('ui_input_settings')==0x22
    selected.walkthrough_factory=True
    return selected
fn_stock=stock('fn',fn_nd4)
q_stock=stock('q',q_nd4)
