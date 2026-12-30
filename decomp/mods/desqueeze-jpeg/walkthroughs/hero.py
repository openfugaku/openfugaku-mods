from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import assert_color_photo, keep_photo, latest_saved_photo
from tools.walkthroughs.framing.outcomes import ASPECTS, FACTORS, apply_menu_choice,manual_focus
from tools.walkthroughs.framing.size import choose_size

@still_capture_inputs
@walkthrough('Prepare the 1.60X JPEG comparison', role='test', feature='desqueeze_jpeg')
def desqueeze_ready(camera, guide):
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    choose_size(camera, guide, 2)
    desqueeze = ref(menu='shape_desqueeze_item')
    with guide.step(t'Choose {desqueeze.path()}'):
        camera.select_menu_item(desqueeze)
    camera.open_menu_item(desqueeze)
    with guide.step('Hold DOWN to choose 1.60X'):
        camera.hold_until('down', lambda menu: menu['selected_item']['value'] == 4)
    camera.press('menu')


@walkthrough('Record the JPEG with desqueeze OFF', start_from=desqueeze_ready,
             role='test', feature='desqueeze_jpeg')
def desqueeze_off(camera, guide):
    apply_menu_choice(camera, guide, 'shape_jpeg_item', 1, 'OFF')
    camera.return_to_shooting()
    photo = camera.take_photo()
    assert tuple(photo['dimensions']) == ASPECTS[4].dimensions[2]
    guide.report.setdefault('photo_color', []).append(assert_color_photo(camera, photo))
    with guide.step('DESQUEEZE JPEG OFF: the recorded picture', hold=2):
        camera.enter_playback(photo)
    camera.half_press_shutter()
    camera.return_to_shooting()


@walkthrough('Desqueezed JPEG', start_from=desqueeze_off, role='hero', feature='desqueeze_jpeg',
             hero=ref(menu='shape_jpeg_item'))
def desqueeze_jpeg(camera, guide):
    keep_photo(camera, latest_saved_photo(camera, strict=True), 'OFF')
    apply_menu_choice(camera, guide, 'shape_jpeg_item', 0, 'ON')
    camera.return_to_shooting()
    photo = camera.take_photo()
    keep_photo(camera, photo, 'ON')
    width, height = ASPECTS[4].dimensions[2]
    expected_width = ((width*FACTORS[4]+1599)//1600)*16
    assert tuple(photo['dimensions']) == (expected_width, height)
    guide.report.setdefault('photo_color', []).append(assert_color_photo(camera, photo))
    with guide.step('DESQUEEZE JPEG ON: the recorded picture', hold=2, still=True):
        camera.enter_playback(photo)
    camera.half_press_shutter()
    camera.return_to_shooting()
