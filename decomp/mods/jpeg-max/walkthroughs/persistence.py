"""Global quality survives native POWER shutdown and retained-media cold boot."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECT_3_2, photo_dimensions
from .quality import applied_quality, assert_format, choose, quality, verify_quality, CHOICE_NAMES, KEYS
from ._persistence import saved_quality


def read_open_picker(camera, guide, index, title):
    """Open the native picker on the current choice and leave it with BACK."""
    camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step(title):
        assert camera.word('jpeg_max_enabled')==int(index in CHOICE_NAMES)
        assert_format(camera,index)
        assert camera.menu()['selected_item']['value']==KEYS[index]
        assert saved_quality(camera,CHOICE_NAMES.get(index,''))
    camera.press('back')
    camera.return_to_shooting()


@walkthrough('Keep IMAGE QUALITY after turning the camera off and on')
def power_cycle(camera,guide):
    camera.set_focus_mode('mf')
    for index in (5,1):
        choose(camera,guide,index)
        def committed(camera,guide,index=index):
            applied_quality(camera,guide,index)
        verify_quality(camera, index,committed)
        with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
            camera.power_cycle()
        camera.wait_until(lambda:camera.word('jpeg_max_enabled')==int(index==5),
                          'restore IMAGE QUALITY',seconds=15)
        read_open_picker(camera,guide,index,
                         'Read ULTRAFINE after restarting' if index==5 else 'Read NORMAL after restarting')


@walkthrough('Keep ULTRAFINE when it is chosen again')
def reselect(camera,guide):
    # Choosing the active extension again runs stock Apply while it is set.
    for index in (5,5,6,6,5):
        choose(camera,guide,index)
        def committed(camera,guide,index=index):
            applied_quality(camera,guide,index)
        verify_quality(camera, index,committed)
    read_open_picker(camera,guide,5,'Reopen IMAGE QUALITY on ULTRAFINE')


@still_capture_inputs
@walkthrough('Keep ULTRAFINE after a shot and after a restart')
def after_shot(camera,guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose(camera,guide,5)
    def committed(camera,guide):
        applied_quality(camera,guide,5)
    verify_quality(camera, 5,committed)
    photo=camera.take_photo()
    with guide.step('Keep ULTRAFINE after the shot'):
        assert (photo['width'],photo['height'])==photo_dimensions(camera,ASPECT_3_2)[0]
        assert camera.word('jpeg_max_enabled')==1
        assert camera.word('jpeg_max_value')==KEYS[5]
        assert_format(camera,5)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda:camera.word('jpeg_max_enabled')==1,'restore IMAGE QUALITY',seconds=15)
    read_open_picker(camera,guide,5,'Read ULTRAFINE after restarting')
    choose(camera,guide,5)
    def again(camera,guide):
        applied_quality(camera,guide,5)
    verify_quality(camera, 5,again)
