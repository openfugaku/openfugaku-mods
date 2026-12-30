"""FILM EFFECTS > DATE STAMP > STAMP, STYLE, FORMAT and CORNER: every option applied through
native input, a photograph taken, the stamp's pixels asserted in the saved
JPEG against the renderer the camera runs, and the choice read back from
FUJIMOD/SETTINGS.JSN."""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.photos import keep_photo

from . import stamp_pixels as pixels

PAGE, ON, STYLE, FORMAT, CORNER = ('date_stamp_item', 'date_stamp_on_item', 'date_stamp_style_item',
                                   'date_stamp_format_item', 'date_stamp_corner_item')
STYLES = ('ORANGE LED', 'WHITE', 'YELLOW')
FORMATS = ('YMD', 'DMY', 'MDY', 'TIME')
FORMAT_LABELS = ("'YY MM DD", "DD MM 'YY", "MM DD 'YY", 'TIME')
CORNERS = ('RIGHT', 'LEFT')
CORNER_LABELS = ('BOTTOM RIGHT', 'BOTTOM LEFT')
NEGATED = (0, 3, 4)          # negative_last_status: with core 1, CPU0 alone, core 1 canceled


def _shots(camera):
    return camera.word('date_stamp_shots')


def _photo(camera, guide, text, caption):
    camera.return_to_shooting()
    pixels.settle(camera)
    photo = camera.take_photo()
    keep_photo(camera, photo, caption)
    with guide.step(text):
        return camera.card_file(photo['path'])


def _reference(camera, guide):
    """The scene with the stamp OFF, and the proof that OFF never runs the pass."""
    camera.prepare_still_capture()
    pixels.flat_scene(camera, guide, live_detail=True)
    off = _photo(camera, guide, 'View a photograph without a date stamp', 'STAMP OFF')
    assert _shots(camera) == 0, 'OFF costs nothing: the pass never runs'
    return off


def _turn_on(camera, guide):
    apply_menu_choice(camera, guide, ON, 1, 'ON')
    camera.wait_until(lambda: pixels.saved(camera, on='on'), 'STAMP ON saved', seconds=10)


def _verify(camera, guide, off, label, saved, **look):
    shots = _shots(camera)
    jpeg = _photo(camera, guide, f'View the photograph with {label}', label)
    assert _shots(camera) == shots + 1, 'one stamp pass per shot'
    assert camera.word('date_stamp_last_status') == 0
    pixels.check(guide, jpeg, off, label=label, **look)
    camera.wait_until(lambda: pixels.saved(camera, **saved), f'{label} saved', seconds=10)


@still_capture_inputs
@walkthrough('Print the date on photographs', role='hero', feature='date_stamp',
             hero=(ref(menu=PAGE), ref(menu=ON)))
def stamp_on_off(camera, guide):
    off = _reference(camera, guide)
    with guide.step('Find DATE STAMP on the FILM EFFECTS page'):
        camera.select_menu_item(ref(menu=PAGE))
        # A declared row is published by its record's key.
        record = camera.inventory.items[camera.symbols[PAGE]]
        assert camera.menu()['selected_item']['value'] == record['key']
    apply_menu_choice(camera, guide, ON, 1, 'ON')
    camera.verify_option(ON, 1, lambda camera, guide: _verify(camera, guide, off, 'STAMP ON', dict(on='on')))
    apply_menu_choice(camera, guide, ON, 0, 'OFF')

    def verify_off(camera, guide):
        shots = _shots(camera)
        again = _photo(camera, guide, 'View the photograph with STAMP OFF', 'STAMP OFF')
        assert _shots(camera) == shots, 'OFF returns before reading the clock or the plane'
        pixels.absent(again, off)
        camera.wait_until(lambda: pixels.saved(camera), 'STAMP OFF saved', seconds=10)
    camera.verify_option(ON, 0, verify_off)


def _styles(camera, guide, indexes):
    off = _reference(camera, guide)
    _turn_on(camera, guide)
    # A choice commits only when it changes the value: the default is chosen last.
    for index in indexes:
        apply_menu_choice(camera, guide, STYLE, index, STYLES[index])
        camera.verify_option(STYLE, index, lambda camera, guide, index=index: _verify(
            camera, guide, off, f'STYLE {STYLES[index]}', dict(on='on', style=pixels.STORED_STYLE[STYLES[index]]),
            style=STYLES[index]))


@still_capture_inputs
@walkthrough('Choose the date stamp style', role='hero', feature='date_stamp', hero=ref(menu=STYLE))
def stamp_style(camera, guide):
    _styles(camera, guide, (1, 0))


@still_capture_inputs
@walkthrough('Choose the yellow date stamp style', feature='date_stamp')
def stamp_style_yellow(camera, guide):
    _styles(camera, guide, (2, 0))


def _formats(camera, guide, indexes):
    off = _reference(camera, guide)
    _turn_on(camera, guide)
    # A choice commits only when it changes the value: the default is chosen last.
    for index in indexes:
        apply_menu_choice(camera, guide, FORMAT, index, FORMAT_LABELS[index])
        camera.verify_option(FORMAT, index, lambda camera, guide, index=index: _verify(
            camera, guide, off, f'FORMAT {FORMAT_LABELS[index]}',
            dict(on='on', format=pixels.STORED_FORMAT[FORMATS[index]]), fmt=FORMATS[index]))


@still_capture_inputs
@walkthrough('Choose what the date stamp shows', role='hero', feature='date_stamp', hero=ref(menu=FORMAT))
def stamp_format(camera, guide):
    _formats(camera, guide, (1, 2))


@still_capture_inputs
@walkthrough('Show the time in the date stamp', feature='date_stamp')
def stamp_format_time(camera, guide):
    _formats(camera, guide, (3, 0))


@still_capture_inputs
@walkthrough('Choose the corner of the date stamp', role='hero', feature='date_stamp', hero=ref(menu=CORNER))
def stamp_corner(camera, guide):
    off = _reference(camera, guide)
    _turn_on(camera, guide)
    for index in (1, 0):
        apply_menu_choice(camera, guide, CORNER, index, CORNER_LABELS[index])
        camera.verify_option(CORNER, index, lambda camera, guide, index=index: _verify(
            camera, guide, off, f'CORNER {CORNER_LABELS[index]}',
            dict(on='on', corner=pixels.STORED_CORNER[CORNERS[index]]), corner=CORNERS[index]))


@card_files({'FUJIMOD/SETTINGS.JSN': (json.dumps({'film-negative': {'negative': 'on'}}) + '\n').encode()})
@walkthrough('Print the date on color negatives', feature='date_stamp')
def stamp_on_negative(camera, guide):
    """The stamp is drawn in the negative's colors of its STYLE, so it inverts back with the picture."""
    assert camera.word('negative_enabled') == 1
    off = _reference(camera, guide)
    assert camera.word('negative_shots') > 0 and camera.word('negative_last_status') in NEGATED
    _turn_on(camera, guide)
    for index in (1, 2, 0):
        apply_menu_choice(camera, guide, STYLE, index, STYLES[index])
        _verify(camera, guide, off, f'NEGATIVE, STYLE {STYLES[index]}',
                dict(on='on', style=pixels.STORED_STYLE[STYLES[index]]), style=STYLES[index], negative=True,
                visible=1.5)          # WHITE's ink on a negative is near the density of this mid gray (2.4 levels)
        assert camera.word('negative_last_status') in NEGATED
