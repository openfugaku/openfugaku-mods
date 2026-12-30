"""The same six Software ND choices through stock Q staging and acceptance."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.quick import _assign_tile,_dial_to
from .controls import ITEM,LABELS,result,verify
from .pixels import assert_q_value

@still_capture_inputs
@walkthrough('Assign SOFTWARE ND to the quick menu')
def ready(camera,guide):
    camera.prepare_still_capture()
    with guide.step('Select a one-second shutter'):
        with guide.action():
            camera.set_control_position('shutter_speed_dial','1',lambda:camera.word(camera.symbols['ui_input_settings']+0xb0)==28)
    camera.set_focus_mode('mf')
    with guide.step('Hold Q to edit the quick menu'):
        camera.hold_until('q',lambda menu:menu['pointer']==camera.address('edit_quick_menu'))
    _assign_tile(camera,guide,ITEM,row=2,column=4)

def open_q(camera,guide):
    with guide.step('Open the Software ND quick-menu tile'):
        camera.press('q',navigation=True)
        camera.select_q_tile(2,4)
        assert camera.q_assignment(7)==ITEM

def option(index):
    @still_capture_inputs
    @walkthrough('Set '+LABELS[index]+' in the quick menu',start_from=ready)
    def selected(camera,guide):
        if not index:
            open_q(camera,guide)
            with guide.step('First activate ND2'):_dial_to(camera,ITEM,2)
            camera.press('menu');result(camera,2)
        open_q(camera,guide)
        generation=camera.word(camera.symbols['software_nd_control']+12)
        with guide.step('Preview '+LABELS[index]):
            _dial_to(camera,ITEM,index)
            assert camera.q_preview(ITEM)==index
            assert_q_value(camera,index)
            assert camera.word(camera.symbols['software_nd_control']+12)==generation
        camera.press('menu')
        camera.verify_option(ITEM,index,lambda camera,guide:verify(camera,guide,index))
    selected.walkthrough_factory=True
    return selected
for _index,_name in enumerate(('off','auto','nd2','nd4','nd8','nd16')):globals()[_name]=option(_index)

@still_capture_inputs
@walkthrough('Cancel a Software ND Q preview',start_from=nd4)
def cancel(camera,guide):
    open_q(camera,guide)
    generation=camera.word(camera.symbols['software_nd_control']+12)
    with guide.step('Preview Off without changing the camera'):
        _dial_to(camera,ITEM,0)
        assert_q_value(camera,0)
        assert camera.word(camera.symbols['software_nd_control']+12)==generation
        assert camera.word('software_nd_user_strength')==2
    camera.press('back')
    with guide.step('ND4 remains selected'):
        assert camera.word(camera.symbols['software_nd_control']+12)==generation
        result(camera,3)
