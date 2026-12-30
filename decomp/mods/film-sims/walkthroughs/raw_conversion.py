"""Every added film in playback RAW CONVERSION: chosen through native input,
converted, and checked in the converted JPEG's development and MakerNote.
Every list and picker screen keeps RAW CONVERSION's info area as stock draws
it (tools/walkthroughs/raw_conversion_screen.py), in STOCK and X100VI."""
from io import BytesIO
import json
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import SETTINGS, card_files, still_capture_inputs
from tools.walkthroughs.films.catalog import CARD_FILES, CARD_IDS, catalog, selected_photo_dimensions, target_builtins
from tools.walkthroughs.films.icons import expected_icons, film_slug, record_icon
from tools.walkthroughs.films.photo import added_film_mode
from tools.walkthroughs.films.selection import picker
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.native_settings import option
from tools.walkthroughs.raw_conversion_screen import check_list, check_picker
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.target import built
from tools.walkthroughs.text_entry import drawn_texts
from .prepared import films_ready
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER

PICKER = 'film_raw_conversion_picker'
ICON_WORD = 1                                  # the picker's list draws record word 1
# PLAYBACK MENU's RAW CONVERSION row and RAW CONVERSION's FILM SIMULATION row.
# PLAYBACK MENU's RAW CONVERSION row is found by its child node (X70 key 0xac, X100T 0xb0).
FILM_SIMULATION_KEY = 2
# Stock RAW CONVERSION picker key of Velvia (keys 0..10: PROVIA, Velvia, ...).
VELVIA_KEY = 1
NEUTRAL = 19                                   # lib/films identity: Neutral
FILM_FIRST = 14                                # lib/films: its first built-in film's native value
ADDED_BUILTINS = tuple(film for film in target_builtins() if film.value >= 14)


def _development(camera):
    """The scan context the conversion was developed with (dev+0x104..0x114)."""
    from tools.bringup.still_film_inputs import layout
    from tools.walkthroughs.films.observe import memory
    native = layout(camera.catalog.firmware_id)
    raw = memory(camera, native.options, native.snapshot_bytes)
    return {offset: struct.unpack_from('<I', raw, offset)[0] for offset in (0x104, 0xe8, 0xec, 0x108, 0x114)}


@card_files(CARD_FILES)
@still_capture_inputs
@walkthrough('Prepare a RAW photograph for RAW CONVERSION', start_from=films_ready)
def raw_ready(camera, guide):
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert camera.card_file(photo['path'][:-4] + '.RAF').startswith(b'FUJIFILMCCD-RAW ')


def _color_space_shots(camera):
    """How many stills the color-space mod's last pass has converted (0 without the mod)."""
    address = camera.symbols.get('color_space_shots')
    return camera.word(address) if address else 0


def _no_end_pass(camera, converted_before, film):
    """A conversion is a still development. On a body that links lib/film-tables/still (the X-E2S, X70, X-T10) a
    ported color film's table carries the conversion to sRGB (film_tables_converts), so the color-space mod's last
    pass never runs and `color_space_shots` is unchanged; no still lacked its table (film_tables_missing). On the
    X100T film-tables/still is not linked, so the color-space pass runs once for the X100VI color films (14..18),
    which develop in Adobe RGB working codes; Neutral, ACROS and stock films develop in sRGB and run no pass.
    `film_tables_missing` is only exported by film-tables/still, so its presence is the per-body signal for the
    table-carrying layout."""
    label = film.label
    if 'film_tables_missing' in camera.symbols:
        assert _color_space_shots(camera) == converted_before, label
        assert camera.word(camera.symbols['film_tables_missing']) == 0, (label, camera.word(camera.symbols['film_tables_missing']))
    elif FILM_FIRST <= film.value < NEUTRAL:
        assert _color_space_shots(camera) == converted_before + 1, label
    else:
        assert _color_space_shots(camera) == converted_before, label


def _open_picker(camera, guide):
    camera.press('menu', navigation=True)
    with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
        camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == camera.symbols['ui_raw_conversion_node'], 20)
    camera.press('right', navigation=True)
    with guide.step('Choose FILM SIMULATION'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == FILM_SIMULATION_KEY, 16)
    check_list(camera, guide)
    native = picker(camera, PICKER)
    camera.press('right', navigation=True)
    assert camera.menu()['pointer'] == native['node']
    assert camera.menu()['setting_id'] == native['setting']
    return native


def _choose(camera, guide, film):
    native = _open_picker(camera, guide)
    with guide.step(f'Choose {film.label}'):
        select_value(camera, film.key)
        assert camera.menu()['selected_item']['value'] == film.key
        drawn, expected = record_icon(camera, film.key, name=PICKER, word=ICON_WORD), expected_icons(camera, film_slug(film))[0]
        assert drawn == expected, (film.label, hex(drawn), hex(expected))
    check_picker(camera, guide)
    camera.press('menu')
    return native


def _store(camera, guide, before):
    """MENU/OK stores the conversion. Stock saves the JPEG after the key is
    consumed and only then closes RAW CONVERSION, so the result is presented
    once both have happened; returns the converted JPEG's path."""
    page = camera.menu()['pointer']
    with guide.action():
        camera.press('menu', capture=False)
        camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                          'converted JPEG on drained SD media', seconds=30)
        camera.wait_until(lambda: not camera.menu_is_open() or camera.menu()['pointer'] != page,
                          'RAW CONVERSION closed after STORE', seconds=15)
    path, = set(saved_photos(camera.board, strict=True)) - before
    return path


def _convert(camera, guide, film):
    before = set(saved_photos(camera.board, strict=True))
    converted_before = _color_space_shots(camera)
    shift_before = camera.word(camera.symbols['film_wb_shift_applied'])
    camera.press('q')
    with guide.step('Press Q to create the JPEG'):
        camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                          'RAW CONVERSION preview', seconds=30)
    path = _store(camera, guide, before)
    developed = _development(camera)
    payload = camera.card_file(path)
    with guide.step(f'View the {film.label} conversion'):
        with Image.open(BytesIO(payload)) as image:
            assert image.size == selected_photo_dimensions(camera), image.size
        # Added films develop from PROVIA's processing index with their native
        # value in the filter field (lib/films film_translate).
        assert developed == {0x104: 1, 0xe8: 0, 0xec: 0, 0x108: 0, 0x114: film.value}, developed
        film_mode = added_film_mode(payload, film.value)
        # lib/film-engine/exr2/wb-shift: a built-in film's conversion reads its WB SHIFT factors as an X100VI film (the RAF's
        # shift is 0: the X100VI's unity words, red | blue << 16); Neutral and card films keep this body's.
        applied = camera.word(camera.symbols['film_wb_shift_applied'])
        ported = film.value != NEUTRAL and film.value < CARD_IDS[0]
        assert applied == (0x04000400 if ported else shift_before), hex(applied)
        _no_end_pass(camera, converted_before, film)
    guide.report.setdefault('raw_conversions', []).append(
        dict(film=film.value, path=path, development={hex(k): v for k, v in developed.items()},
             film_mode=film_mode))


def _ycc(payload):
    import numpy as np
    with Image.open(BytesIO(payload)) as image:
        image.draft('YCbCr', image.size)
        return np.asarray(image, np.int16)


def _as_shot(value, name):
    """Shoot the film at FINE+RAW, open RAW CONVERSION on that RAF and create the JPEG without changing a row: the
    conversion opens on the film it was shot with and develops the shot's own JPEG (the JPEG the shot saved went
    through the chain once, on its RAF preview, and was a RAW+JPEG repeat)."""
    @card_files(CARD_FILES)
    @still_capture_inputs
    @walkthrough(name, start_from=films_ready)
    def as_shot(camera, guide):
        from tools.walkthroughs.films.choices import choose_film
        films = catalog(camera).films
        film = next(film for film in films if film.value == value)
        choose_quality(camera, guide, *RAW_QUALITIES[0])
        choose_film(camera, guide, films.index(film))
        camera.prepare_still_capture()
        camera.return_to_shooting()
        photo = camera.take_photo()
        shot = camera.card_file(photo['path'])
        camera.enter_playback(photo)
        camera.press('menu', navigation=True)
        with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
            camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == camera.symbols['ui_raw_conversion_node'], 20)
        camera.press('right', navigation=True)
        with guide.step(f'RAW CONVERSION opens on {film.label}'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == FILM_SIMULATION_KEY, 16)
            if value >= FILM_FIRST:
                assert camera.word(camera.symbols['film_raw_conversion_key']) == film.key
        before = set(saved_photos(camera.board, strict=True))
        converted_before = _color_space_shots(camera)
        camera.press('q')
        with guide.step('Press Q to create the JPEG'):
            camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                              'RAW CONVERSION preview', seconds=30)
        path = _store(camera, guide, before)
        converted = camera.card_file(path)
        with guide.step(f'The {film.label} conversion is its shot'):
            assert _development(camera)[0x114] == value, _development(camera)
            _no_end_pass(camera, converted_before, film)
            a, b = _ycc(shot), _ycc(converted)
            assert a.shape == b.shape, (a.shape, b.shape)
            # The conversion develops the JPEG's pixels, which image_warp's mapping took from all but the plane's last
            # Cb/Cr pair (lib/still-passes warp_plane), so its last column's pair stages read the pair before: that
            # changes the last 16-pixel 4:2:2 MCU, and the decoder's chroma interpolation one column more.
            difference = abs(a - b)[:, :-17]
            if film.slug.startswith('acros'):
                # ACROS's grain (film-grain) is seeded per capture, so no two developments share its pattern.
                difference = difference[..., 1:]
            assert not difference.any(), dict(max=int(difference.max()), mean=float(difference.mean()),
                                              differing=float((difference.max(axis=2) > 0).mean()))
    as_shot.__name__ = f'as_shot_{value:02}'
    as_shot.walkthrough_factory = True
    return as_shot


def _guide(value, name, title):
    @card_files(CARD_FILES)
    @still_capture_inputs
    @walkthrough(title, start_from=raw_ready)
    def converted(camera, guide):
        film = next(film for film in catalog(camera).films if film.value == value)
        native = _choose(camera, guide, film)
        with guide.step(f'View FILM SIMULATION {film.label}'):
            assert camera.word(native['value_address']) == film.key
            assert camera.menu()['selected_item']['value'] == FILM_SIMULATION_KEY
        camera.verify_option(PICKER, option(native, film.key),
                             lambda camera, guide: _convert(camera, guide, film))
    converted.__name__ = name
    converted.walkthrough_factory = True
    return converted


# Stock right-aligns the picked film's name at LCD x=540; the last glyph's side
# bearing leaves up to 12 pixels.
NAME_RIGHT = 525


def _screen(style, label):
    """RAW CONVERSION's list and FILM SIMULATION picker on a stock film (Velvia)
    and an added one, then BACK to the list: no row value left of the list, and
    the picked film's name whole and readable under the preview."""
    @card_files({**CARD_FILES, SETTINGS: json.dumps({'menu': {'style': style}}).encode()})
    @still_capture_inputs
    @walkthrough(f'RAW CONVERSION film names stay readable in {label}', start_from=raw_ready)
    def screen(camera, guide):
        film = ADDED_BUILTINS[0]
        _open_picker(camera, guide)
        with guide.step('Choose Velvia'):
            select_value(camera, VELVIA_KEY)
            assert camera.menu()['selected_item']['value'] == VELVIA_KEY
        assert check_picker(camera, guide)[2] >= NAME_RIGHT
        with guide.step(f'Choose {film.label}'):
            select_value(camera, film.key)
            assert camera.menu()['selected_item']['value'] == film.key
        assert check_picker(camera, guide)[2] >= NAME_RIGHT, f'{film.label} is not right-aligned as stock names are'
        camera.press('back', navigation=True)
        with guide.step('Return to the RAW CONVERSION list'):
            assert camera.menu()['selected_item']['value'] == FILM_SIMULATION_KEY
        check_list(camera, guide)
    screen.__name__ = f'screen_{style}'
    screen.walkthrough_factory = True
    return screen


screen_stock = _screen('stock', 'STOCK')
if built('menu-theme'):
    screen_x100vi = _screen('x100vi', 'X100VI')

for _index, _film in enumerate(ADDED_BUILTINS):
    globals()[f'builtin_{_index + 1:02}'] = _guide(
        _film.value, f'builtin_{_index + 1:02}', f'Convert a RAW photograph with {_film.label}')
if built('card-films'):
    for _index, _ident in enumerate(CARD_IDS):
        globals()[f'card_{_index + 1:02}'] = needs_linked(CARD_LOADER)(_guide(
            _ident, f'card_{_index + 1:02}', f'Convert a RAW photograph with card film {_ident}'))

globals()['as_shot_00'] = _as_shot(0, 'A PROVIA RAW conversion develops as its shot')
for _film in ADDED_BUILTINS:
    globals()[f'as_shot_{_film.value:02}'] = _as_shot(
        _film.value, f'A {_film.label} RAW conversion develops as its shot')
