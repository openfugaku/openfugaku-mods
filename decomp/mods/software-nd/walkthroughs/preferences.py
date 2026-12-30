"""Cold-boot preferences and durable changes through native Fn input."""
import json
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files,still_capture_inputs
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.settings_save import wait_saved
from .controls import settled
PATH='FUJIMOD/SETTINGS.JSN'

def fixture(selected):
    return {PATH:json.dumps({'software_nd':{'selected':selected,'strength':'nd4'},
                            'controls':{'function':{'fn6':'software_nd'}}}).encode()}

def loaded(camera):
    camera.wait_until(lambda:camera.word(camera.symbols['software_nd_settings']+52)>0,'Software ND preferences load')
    settled(camera)

def saved(camera,selected):
    card=CardFiles.for_board(camera.board)
    wait_saved(camera,'software_nd_settings',lambda:not card.state()['busy'],'Software ND preference save')
    value=json.loads(card.read(PATH,max_bytes=16384))['software_nd']
    assert value.get('selected',False)==selected,value
    assert value['strength']=='nd4',value
    assert set(value)<= {'selected','strength'},value

@still_capture_inputs
@card_files(fixture(True))
@walkthrough('Restore Software ND at boot and leave it with Fn')
def selected(camera,guide):
    with guide.step('Restore the saved ND4 selection'):
        loaded(camera)
        assert camera.word('software_nd_control')==1
        assert camera.word(camera.symbols['software_nd_control']+4)==2
        assert camera.word('software_nd_user_selected')==1
        assert camera.word('ui_input_settings')==0x21
    with guide.step('Tap Fn to return to Still Image'):
        camera.press('fn');settled(camera)
        assert camera.word('software_nd_control')==0
        assert camera.word('software_nd_user_selected')==0
        assert camera.word('ui_input_settings') in (0x21,0x22,0x23,0x24)
        saved(camera,False)

@still_capture_inputs
@card_files(fixture(False))
@walkthrough('Remember ND4 while Software ND is off')
def remembered(camera,guide):
    with guide.step('Start in Still Image with ND4 remembered'):
        loaded(camera)
        assert camera.word('software_nd_control')==0
        assert camera.word(camera.symbols['software_nd_control']+4)==2
        assert camera.word('ui_input_settings') in (0x21,0x22,0x23,0x24)
    with guide.step('Tap Fn to restore ND4'):
        camera.press('fn');settled(camera)
        assert camera.word('software_nd_control')==1
        assert camera.word(camera.symbols['software_nd_control']+4)==2
        assert camera.word('software_nd_user_selected')==1
        assert camera.word('ui_input_settings')==0x21
        saved(camera,True)
