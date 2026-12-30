"""Native status layouts and accepted-source progress during real acquisition."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import PhotoInventory,completed_capture_photos,saved_photos
from .controls import nd4,result

@still_capture_inputs
@walkthrough('Show Software ND in native shooting display modes',start_from=nd4)
def layouts(camera,guide):
    for label in ('standard','info_off','info_panel','standard'):
        with guide.step('Select '+label.replace('_',' ')+' display'):
            camera.set_display_level(label)
            result(camera,3)
            if label!='info_off':
                assert 0<camera.word('FM_StockDisplay_sequenceStatus')<=24

@still_capture_inputs
@walkthrough('Show accepted-source progress while saving one aligned photo',start_from=nd4)
def capture(camera,guide):
    sequence=camera.symbols['software_nd_sequence']
    stream=camera.symbols['FM_BurstStack_observation']
    from emulator.testbed.guest_calls import guest_call
    before=saved_photos(camera.board)
    stage=camera._shutter_stages()
    with guide.step('Press the shutter to start the aligned exposures'):
        with guide.action(capture=False),camera._input():
            stage('half_press')
            try:stage('full_press')
            finally:stage('released')
        camera.wait_until(lambda:camera.word('FM_StockDisplay_sequenceProgressSeen')&2,
                          'drawn first accepted source count',seconds=10)
        assert camera.word(sequence+4)==1000
        assert camera.word(sequence+8)>0
        assert camera.word(stream+8)==100
        assert camera.word(stream+44)==69
        assert guest_call(camera.board,camera.symbols['FM_BurstStack_active'])==1
        assert 0<=guest_call(camera.board,camera.symbols['FM_BurstStack_elapsedMs'])<=1000
        assert camera.word('FM_StockDisplay_sequenceProgressStatus')>0
    with guide.step('Save the completed aligned photograph'):
        inventory=PhotoInventory(camera.board)
        photos={}
        def complete():
            nonlocal photos
            found=completed_capture_photos(camera,inventory,before,1)
            if found is not None:photos=found
            return bool(photos) and camera.word(sequence)==6
        camera.wait_until(complete,'one aligned JPEG and released capture ownership',seconds=20,
                          track_frames=False,max_run_instructions=300000)
        assert camera.word(sequence+4)==1000
        assert camera.word(sequence+8)>0
        assert guest_call(camera.board,camera.symbols['FM_BurstStack_elapsedMs'])==1000
        assert camera.word(stream+44)==0
        assert guest_call(camera.board,camera.symbols['FM_BurstStack_active'])==0
        assert guest_call(camera.board,camera.symbols['x70_record_frame_sink_pending'])==0
        assert camera.word('FM_StockDisplay_sequenceProgressSeen')&2
        assert camera.word('software_nd')==0
        photo,=photos.values()
        assert tuple(photo['dimensions'])==(4896,3264)
        guide.report['software_nd_status_capture']=photo
