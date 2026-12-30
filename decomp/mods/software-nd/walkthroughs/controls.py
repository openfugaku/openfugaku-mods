"""Native Software ND choice commits, Fn tap/hold and shooting-view picker."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.function import assign_function
from tools.walkthroughs.framing.outcomes import select_choice
ITEM='software_nd_item'
LABELS=('OFF','AUTO','ND2','ND4','ND8','ND16')

def settled(camera):
    base=camera.symbols['software_nd_control']
    camera.wait_until(lambda:camera.word(base+8) in (0,6),'Software ND control completion',seconds=30,
                      track_frames=False)
    assert camera.word(base+24)==0,camera.board.read_memory(base,48,0).hex()

def picker(camera,guide):
    with guide.step('Hold Fn to choose Software ND strength'):
        camera.hold_until('fn',lambda menu:camera.function_shows(ITEM))

def result(camera,index):
    settled(camera)
    pages=((0x50,) if camera.word(camera.symbols['ui_input_settings']+0xf0)==5 else
           (0x29,0x2a,0x2b,0x2c,0x2d,0x2e))
    camera.wait_until(lambda:camera.render_probe()['current_page'] in pages,'native Software ND shooting page')
    base=camera.symbols['software_nd_control'];backend=camera.symbols['software_nd']
    assert camera.word(base)==int(index!=0)
    assert camera.word('software_nd_menu_status')==0
    assert camera.word('software_nd_user_selected')==int(index!=0)
    assert camera.word(camera.symbols['ui_input_settings']+0xb0)==28
    from emulator.testbed.guest_calls import guest_call
    if index:
        if camera.word(camera.symbols['ui_input_settings']+0xf0)!=2:
            camera.wait_until(lambda:0<camera.word('FM_StockDisplay_sequenceStatus')<=24,'native Software ND strength text')
        assert camera.word(base+4)==index-1
        source_settings=tuple(guest_call(camera.board,camera.symbols['ui_setting_current_value'],setting)
                             for setting in (0x268,0x2f8,0x266,0x190))
        assert source_settings==(20,5,1,0),source_settings # DRIVE 20, CL rate 5, ES 1, JPEG Fine 0.
        assert camera.word('ui_input_settings')==0x22
        assert camera.word(backend)==0
        observation=camera.symbols['FM_BurstStack_observation']
        assert camera.word(observation+44)==0
        assert guest_call(camera.board,camera.symbols['x70_record_frame_sink_pending'])==0
        assert camera.word(camera.symbols['FM_FrameExposure_state']+8)==(28,31,34,37,40)[index-1]
    else:
        assert camera.word('ui_input_settings')==0x22
        assert camera.word(backend)==0
        assert camera.word(camera.symbols['FM_BurstStack_observation']+44)==0
        assert guest_call(camera.board,camera.symbols['x70_record_frame_sink_pending'])==0

def verify(camera,guide,index):
    with guide.step('View '+LABELS[index]+' in shooting mode'):result(camera,index)

def select_one_second(camera):
    shutter_speed = camera.symbols['ui_input_settings'] + 0xb0
    target = 28
    dial = 'shutter_speed_dial'
    positions = camera.physical_controls()[dial]['positions']
    if any(position['id'] == '1' for position in positions):
        camera.set_control_position(dial, '1', lambda: camera.word(shutter_speed) == target)
        return

    # X-E2S's shutter dial has T in place of a one-second notch. The
    # command dial then steps the stock shutter-speed value.
    camera.set_control_position(dial, 'T', lambda: 13 <= camera.word(shutter_speed) <= 75)
    camera.return_to_shooting()
    for _ in range(63):
        current = camera.word(shutter_speed)
        if current == target:
            return
        camera.dial(1 if current < target else -1)
    raise AssertionError(('The native T shutter did not reach one second', camera.word(shutter_speed)))


@still_capture_inputs
@walkthrough('Assign SOFTWARE ND to Fn')
def ready(camera,guide):
    camera.prepare_still_capture()
    with guide.step('Select a one-second shutter'):
        with guide.action():
            select_one_second(camera)
    camera.set_focus_mode('mf')
    assert camera.word('software_nd_menu_status')==0
    assign_function(camera,guide,ITEM)

def option(index):
    @still_capture_inputs
    @walkthrough('Select '+LABELS[index]+' from the Software ND picker',start_from=ready)
    def selected(camera,guide):
        if not index:
            with guide.step('Tap Fn to activate Auto ND'):
                camera.press('fn');settled(camera)
                assert camera.word('software_nd_user_selected')==1
        picker(camera,guide)
        generation=camera.word(camera.symbols['software_nd_control']+12)
        with guide.step('Choose '+LABELS[index]):
            select_choice(camera,index)
            assert camera.word(camera.symbols['software_nd_control']+12)==generation
        camera.press('menu')
        camera.verify_option(ITEM,index,lambda camera,guide:verify(camera,guide,index))
    selected.walkthrough_factory=True
    return selected
for _index,_name in enumerate(('off','auto','nd2','nd4','nd8','nd16')):
    globals()[_name]=option(_index)

@still_capture_inputs
@walkthrough('Right selector opens the shared picker; Fn remembers strength',start_from=nd4)
def shooting_controls(camera,guide):
    generation=camera.word(camera.symbols['software_nd_control']+12)
    with guide.step('Press the right selector'):
        camera.press('right')
        assert camera.function_shows(ITEM)
    with guide.step('Preview ND16, then cancel'):
        select_choice(camera,5)
        assert camera.word(camera.symbols['software_nd_control']+12)==generation
        camera.press('back')
        result(camera,3)
    with guide.step('Tap Fn to turn Software ND off'):
        camera.press('fn');result(camera,0)
    with guide.step('Tap Fn to restore ND4'):
        camera.press('fn');result(camera,3)

@still_capture_inputs
@walkthrough('Reject an unsupported ND16 shutter and recover',start_from=nd16)
def invalid_shutter(camera,guide):
    import numpy as np
    from .pixels import published_pixels
    from PIL import Image
    from io import BytesIO
    from emulator.viewer.playback_transfers import capture_commands
    from emulator.viewer.x70_110.playback import STILL_START_PROBE
    def red_pixels(pixels):
        region=pixels[430:470,140*pixels.shape[1]//640:240*pixels.shape[1]//640,:3].astype(int)
        return int(np.count_nonzero((region[:,:,0]>180)&(region[:,:,0]>region[:,:,1]*1.3)&(region[:,:,0]>region[:,:,2]*1.3)))>20
    def red():return red_pixels(published_pixels(camera))
    with guide.step('Select 1/4000 with ND16'):
        with guide.action():
            camera.set_control_position('shutter_speed_dial','4000',lambda:camera.word(camera.symbols['ui_input_settings']+0xb0)==65)
        camera.wait_until(red,'native red shutter warning')
        assert red()
        assert camera.word('software_nd_control')==1
        # Assert the same settled frame Guide.step will save. Prerequisite
        # replay has no screenshot report, but still qualifies its pixels.
        frame=camera.capture()
        assert red_pixels(np.asarray(Image.open(BytesIO(frame.png())).convert('RGB'))),'Settled warning frame is not red'
    with guide.step('Full press refuses capture'):
        before=camera.word('software_nd_user_input_count')
        stage=camera._shutter_stages()
        with guide.action(),camera._input(),capture_commands(camera,start_probe=STILL_START_PROBE) as starts:
            stage('half_press')
            try:
                camera.wait_until(lambda:camera.word(camera.symbols['software_nd_arming']+24)==0xffffffde,'unsupported shutter admission')
                assert camera.word('software_nd_arming')==0
                stage('full_press')
                camera.wait_until(lambda:camera.word('software_nd_user_input_count')>=before+2,'refused S2 input')
            finally:stage('released')
        assert not starts,starts
        assert camera.word('software_nd_sequence')==0
        camera.wait_until(lambda:camera.word('software_nd_arming')==0,'refused shutter release')
        assert red()
    with guide.step('Select one second to recover'):
        with guide.action():
            select_one_second(camera)
        camera.wait_until(lambda:not red(),'native shutter warning cleared')
        result(camera,5)

@still_capture_inputs
@walkthrough('Take an aligned ND2 photo after a refused shutter',start_from=invalid_shutter)
def recovered_capture(camera,guide):
    with guide.step('Choose ND2 with the right selector'):
        camera.press('right')
        select_choice(camera,2)
        camera.press('menu')
        result(camera,2)
    with guide.step('Press the shutter to save one aligned photo'):
        photo=camera.take_photo()
        assert tuple(photo['dimensions'])==(4896,3264),photo
        assert len(photo['photos'])==1
        sequence=camera.symbols['software_nd_sequence']
        camera.wait_until(lambda:camera.word(sequence)==6,'Software ND completion and lock restoration',seconds=12)
        assert camera.word(sequence+4)==1000
        assert camera.word(sequence+8)>0
        assert camera.word('software_nd_control')==camera.word('software_nd_user_selected')==1
        backend=camera.symbols['software_nd']
        assert camera.word(backend)==0
        assert camera.word(camera.symbols['FM_BurstStack_observation']+44)==0
        from emulator.testbed.guest_calls import guest_call
        assert guest_call(camera.board,camera.symbols['x70_record_frame_sink_pending'])==0
