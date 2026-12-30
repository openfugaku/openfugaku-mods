"""The date stamp on the JPEG of every IMAGE QUALITY with RAW and every ASPECT
RATIO, through native input: the JPEG carries the stamp the renderer draws for
its own frame, in its corner, and the RAF's sensor data is byte-identical to
the stamp-off shot's."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import (
    ASPECT_INDEX, RAW_QUALITIES, choose_aspect, choose_quality, shoot_pair,
)
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice

from . import stamp_pixels as pixels
from .options import ON

REPEAT = 6
DIGITAL_CROP = {140: 2, 200: 4}      # factor in percent: its choice


# The RAF comparison needs the two shots exposed alike. Program AE settles a
# step apart from one shot to the next on the flat scene once more mods are
# in the image (CFA mean 1566.9 and 1578.8, the whole frame 0.76 % apart,
# however long it settled), so a RAW pair is shot at a fixed exposure.
RAW_ISO = 400


def _capture(camera, guide, *, quality=None, aspect='3:2', crop=None):
    if quality:
        fixed_exposure(camera, guide, RAW_ISO)
    if aspect != '3:2':
        choose_aspect(camera, guide, aspect)
    # The warm-up shot is a JPEG: a RAW+JPEG shot costs twice the CPU, and
    # exposure follows the shots, not the quality.
    pixels.flat_scene(camera, guide, live_detail=True)
    if quality:
        choose_quality(camera, guide, *quality)
    size = ASPECTS[ASPECT_INDEX[aspect]].dimensions[0]
    if crop:
        apply_menu_choice(camera, guide, 'digital_crop_item', DIGITAL_CROP[crop], f'DIGITAL CROP {crop / 100:.2f}x')
        assert camera.word('FM_DigitalCrop_choice') == DIGITAL_CROP[crop]
        size = (size[0] * 100 // crop) & ~15, (size[1] * 100 // crop) & ~7
    shots = camera.word('date_stamp_shots')
    pair = shoot_pair(
        camera, guide, effect='DATE STAMP', raw=bool(quality), size=size, settle=pixels.settle,
        choose_off=lambda: apply_menu_choice(camera, guide, ON, 0, 'OFF'),
        choose_on=lambda: apply_menu_choice(camera, guide, ON, 1, 'ON'))
    assert camera.word('date_stamp_shots') == shots + 1, 'one stamp pass, the ON shot'
    # RAW+JPEG: the RAF preview's encode stamps the plane, and the JPEG's
    # encode of that plane is a repeat (6).
    assert camera.word('date_stamp_last_status') == (REPEAT if quality else 0)
    read = lambda state: camera.card_file(pair[state]['photo']['path'])
    pixels.check(guide, read('ON'), read('OFF'), label=f'{aspect} {quality[0] if quality else "JPEG"}')
    guide.report['date_stamp'] = dict(size=size, passes=1)


def _quality_guide(quality):
    @walkthrough(f'Shoot {quality[0]} with the date stamp')
    def selected(camera, guide):
        _capture(camera, guide, quality=quality)
    selected.walkthrough_factory = True
    return selected


def _aspect_guide(aspect):
    @walkthrough(f'Shoot {aspect.label} with the date stamp')
    def selected(camera, guide):
        _capture(camera, guide, aspect=aspect.label)
    selected.walkthrough_factory = True
    return selected


fine_raw, normal_raw, ultrafine_raw = (_quality_guide(quality) for quality in RAW_QUALITIES)
(aspect_17_6, aspect_65_24, aspect_2_35_1, aspect_16_9, aspect_3_2, aspect_4_3, aspect_5_4, aspect_7_6,
 aspect_1_1) = (_aspect_guide(aspect) for aspect in ASPECTS)


@walkthrough('Shoot 65:24 FINE+RAW with the date stamp')
def xpan_fine_raw(camera, guide):
    _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='65:24')



@walkthrough('Shoot 16:9 FINE+RAW with the date stamp')
def wide_fine_raw(camera, guide):
    _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='16:9')


@walkthrough('Shoot 1:1 FINE+RAW with the date stamp')
def square_fine_raw(camera, guide):
    _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='1:1')


@walkthrough('Shoot FINE+RAW at DIGITAL CROP 2.00x with the date stamp')
def digital_crop_fine_raw(camera, guide):
    _capture(camera, guide, quality=RAW_QUALITIES[0], crop=200)


@walkthrough('Shoot 16:9 FINE+RAW at DIGITAL CROP 1.40x with the date stamp')
def wide_digital_crop_fine_raw(camera, guide):
    _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='16:9', crop=140)
