"""Select virtual and native DRIVE values through a remapped physical control."""
import json
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files,still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice
from .controls import result
CARD={'FUJIMOD/SETTINGS.JSN':json.dumps({'controls':{'dial':{'version':3,
    'command_control_press':{'action':'drive'}}}}).encode()}

@card_files(CARD)
@still_capture_inputs
@walkthrough('Assign composite DRIVE to command-control press')
def ready(camera,guide):
    camera.prepare_still_capture()
    with guide.step('Select a one-second shutter'):
        camera.set_control_position('shutter_speed_dial','1',lambda:camera.word(camera.symbols['ui_input_settings']+0xb0)==28)
    camera.set_focus_mode('mf')
    assert camera.word('software_nd_drive_status')==0

def open_picker(camera):
    target=camera.setting_id(camera.inventory.items[camera.symbols['qfn_stock_drive']])
    camera.tap_control('command_control')
    camera.wait_until(lambda:camera.menu_is_open() and camera.menu()['setting_id']==target,'remapped DRIVE picker')

def option(index):
    label=('AUTO','ND2','ND4','ND8','ND16')[index]
    @card_files(CARD)
    @still_capture_inputs
    @walkthrough('Select '+label+' through the remapped DRIVE picker',start_from=ready)
    def selected(camera,guide):
        with guide.step('Press the command control to choose DRIVE'):
            open_picker(camera)
        item=camera.inventory.items[camera.symbols['qfn_stock_drive']]
        value=item['choice_capacity']-5+index
        with guide.step('Choose SOFTWARE ND '+label):
            select_choice(camera,value)
            assert camera.menu()['selected_item']['value']==value
        camera.press('menu')
        def verify(camera,guide):
            with guide.step('View '+label+' in shooting mode'):result(camera,index+1)
        camera.verify_option('qfn_stock_drive',value,verify)
    selected.walkthrough_factory=True
    return selected
for _index,_name in enumerate(('auto','nd2','nd4','nd8','nd16')):
    globals()[_name]=option(_index)

@card_files(CARD)
@still_capture_inputs
@walkthrough('Cancel a remapped DRIVE preview',start_from=nd4)
def cancel(camera,guide):
    with guide.step('Preview STILL IMAGE in the remapped picker'):
        open_picker(camera);select_choice(camera,0)
    with guide.step('Cancel and retain ND4'):
        camera.press('back');result(camera,3)

@card_files(CARD)
@still_capture_inputs
@walkthrough('Switch from ND4 to STILL IMAGE with the remapped picker',start_from=nd4)
def stock(camera,guide):
    with guide.step('Select STILL IMAGE through the command control'):
        open_picker(camera);select_choice(camera,0);camera.press('menu')
    with guide.step('Return to ordinary shooting'):
        camera.wait_until(lambda:camera.word(camera.symbols['software_nd_control']+8) in (0,6),'DRIVE mode completion',seconds=30)
        assert camera.word(camera.symbols['software_nd_control']+24)==0
        assert camera.word('software_nd_control')==camera.word('software_nd_user_selected')==0
        assert camera.word('software_nd')==0
        assert camera.word('ui_input_settings')==0x22
