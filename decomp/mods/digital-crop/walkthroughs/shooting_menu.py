"""DIGITAL CROP on interchangeable-lens EXR II bodies: every choice names the
attached lens's 35 mm-equivalent focal length, and each saves a centered crop
with the optical FocalLength kept and FocalLengthIn35mmFormat multiplied."""
import json
from io import BytesIO

from PIL import Image
from fujimod.walkthroughs import open_menu, ref, walkthrough
from decomp.mods.lib.settings.walkthroughs.safe_save import saved
from decomp.tools.mod import MODS
from tools.walkthroughs.fixtures import mounted_lens, still_capture_inputs
from tools.walkthroughs.framing.outcomes import (commit_menu_choice, manual_focus, select_choice)
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.lens import take_photo
from tools.walkthroughs.menu_labels import open_value, select_reference

FACTORS = (100, 125, 140, 160, 200)
# L 3:2 on the X-E2S and X-E2.
SENSOR = (4896, 3264)

shape = ref(menu='shape_item')
shape_menu = open_menu(shape, title='Shape & Aspect shooting menu')
crop = ref(menu='digital_crop_item')


def labels_for(equivalent_mm):
    """The choices' captions for a lens with this 35 mm equivalent (0: none)."""
    def label(factor):
        text = f'{factor // 100}.{factor % 100:02d}x'
        if not equivalent_mm:
            return text
        mm = (equivalent_mm * factor + 50) // 100
        return f'{mm}mm' if factor == 100 else f'{mm}mm ({text})'
    return [label(factor) for factor in FACTORS]


def crop_size(factor):
    """lib/shaped-capture's zoom window: whole 16- and 8-pixel units, centered."""
    width, height = SENSOR
    return (width * 100 // factor) & ~15, (height * 100 // factor) & ~7


def _page(camera):
    return camera.focalized_ui_menu.snapshot(camera.board)


def read_labels(camera, guide, expected, title):
    """Open DIGITAL CROP's choices and read each focused caption."""
    with guide.step(t'Choose {crop.path(relative_to=shape)}'):
        row = select_reference(camera, crop)
    open_value(camera, crop, row=row)
    seen = []
    for index in range(len(FACTORS)):
        select_choice(camera, index)
        page = _page(camera)
        seen.append(page.text(page.popup_focused_label))
    with guide.step(title, ', '.join(expected)):
        assert seen == expected, seen
    select_choice(camera, 0)
    commit_menu_choice(camera)


def choose(camera, guide, index, label):
    with guide.step(t'Choose {crop.path(relative_to=shape)}'):
        row = select_reference(camera, crop)
    open_value(camera, crop, row=row)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    commit_menu_choice(camera)
    page = _page(camera)
    assert camera.word('FM_DigitalCrop_choice') == index
    assert page.text(page.focused_value) == label, page.text(page.focused_value)


def check_photo(camera, guide, photo, factor, optical_mm, equivalent_mm):
    expected = crop_size(factor)
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        assert image.size == expected, (image.size, expected)
        exif = image.getexif().get_ifd(0x8769)
    assert (exif[0xA002], exif[0xA003]) == expected, exif
    assert float(exif[0x920A]) == optical_mm, exif[0x920A]
    assert exif[0xA405] == (equivalent_mm * factor + 50) // 100, exif[0xA405]
    guide.report.setdefault('digital_crop', []).append(dict(
        factor=factor, size=list(expected), focal_length=float(exif[0x920A]),
        focal_length_35mm=exif[0xA405]))


def shoot(camera, guide, index, label, optical_mm, equivalent_mm):
    choose(camera, guide, index, label)
    camera.return_to_shooting()
    with guide.step(f'Take a photo at {label}'):
        photo = take_photo(camera)
    check_photo(camera, guide, photo, FACTORS[index], optical_mm, equivalent_mm)


@still_capture_inputs
@walkthrough('DIGITAL CROP with the XF23mm', start_from=shape_menu, role='test')
def xf23_digital_crop(camera, guide):
    # The X-E2S mod image boot mounts the captured XF23mm F1.4 R (35 mm equivalent).
    expected = labels_for(35)
    read_labels(camera, guide, expected, 'Each choice names its focal length')
    camera.return_to_shooting()
    manual_focus(camera, guide)
    for index in (1, 2, 3, 4, 0):
        shoot(camera, guide, index, expected[index], 23.0, 35)


@mounted_lens('xf50mmf1.0-r-wr-lens')
@still_capture_inputs
@walkthrough('DIGITAL CROP with the XF50mm', start_from=shape_menu, role='test')
def xf50_digital_crop(camera, guide):
    expected = labels_for(75)
    read_labels(camera, guide, expected, 'Each choice names its focal length')
    camera.return_to_shooting()
    manual_focus(camera, guide)
    shoot(camera, guide, 2, expected[2], 50.0, 75)


@still_capture_inputs
@walkthrough('DIGITAL CROP with FINE+RAW', start_from=shape_menu, role='test')
def raw_digital_crop(camera, guide):
    expected = labels_for(35)
    camera.return_to_shooting()
    manual_focus(camera, guide)
    quality = ref(menu='ui_shooting_menu_node', key=0x3d)
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Choose FINE+RAW'):
        select_choice(camera, 2)
    camera.press('menu')
    choose(camera, guide, 4, expected[4])
    camera.return_to_shooting()
    assert input_setting(camera, 'ccd_raw') == 2
    with guide.step(f'Take a FINE+RAW photo at {expected[4]}'):
        photo = take_photo(camera)
    check_photo(camera, guide, photo, 200, 23.0, 35)
    raf = camera.card_file(photo['path'][:-4] + '.RAF')
    assert raf.startswith(b'FUJIFILMCCD-RAW '), photo['path']


def lens_equivalent(camera):
    """lib/lens's answer, in hundredths of a millimeter."""
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols['FM_Lens_equivalentFocalLength']) & 0xffffffff


# The XF16-80mm part has 16 zoom steps, 16 mm (24 mm equivalent) to 80 mm (120 mm).
@mounted_lens('xf16-80-lens')
@still_capture_inputs
@walkthrough('DIGITAL CROP follows the zoom ring', start_from=shape_menu, role='test')
def zoom_digital_crop(camera, guide):
    read_labels(camera, guide, labels_for(24), 'At 16mm each choice names its focal length')
    camera.return_to_shooting()
    with guide.step('Turn the zoom ring to 80mm'):
        # A wait predicate only reads; lib/lens is asked once stock holds the step.
        target = json.loads((MODS / 'targets' / f'{camera.catalog.firmware_id}.json').read_text())
        step = int(target['lens_zoom_step_address'], 16)
        camera.board.session.set_lens_zoom_step(15)
        camera.wait_until(lambda: camera.word(step) == 15, 'the lens reports the 80mm step', seconds=5)
        assert lens_equivalent(camera) == 12000
    expected = labels_for(120)
    read_labels(camera, guide, expected, 'Each choice now names the longer focal length')
    camera.return_to_shooting()
    manual_focus(camera, guide)
    shoot(camera, guide, 1, expected[1], 80.0, 120)


def saved_choice(camera):
    """DIGITAL CROP's value in FUJIMOD/SETTINGS.JSN, None until a save has written it."""
    document = saved(camera)
    return (document or {}).get('digital_crop', {}).get('value')


# The owner's X-E2S chose OFF after 1.40x and held 1.40x a few seconds later.
@walkthrough('DIGITAL CROP returns to OFF from every factor', start_from=shape_menu, role='test')
def off_digital_crop(camera, guide):
    expected = labels_for(35)
    for index in range(1, len(FACTORS)):
        for choice in (index, 0):
            choose(camera, guide, choice, expected[choice])
            with guide.step(f'SETTINGS.JSN saves {expected[choice]}'):
                camera.wait_until(lambda: saved_choice(camera) == choice,
                                  f'DIGITAL CROP {choice} saved', seconds=10)
            assert camera.word('FM_DigitalCrop_choice') == choice
