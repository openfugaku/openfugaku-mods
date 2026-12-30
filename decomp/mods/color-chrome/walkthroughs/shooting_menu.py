"""COLOR CHROME EFFECT and COLOR CHROME FX BLUE: every option applied through
native input and checked on the saved JPEG of a color-patch scene and in
FUJIMOD/SETTINGS.JSN; continuous drive; REALA ACE's built-in correction."""
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools import still_timing_record
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.drive import burst_offered, hold_burst, select_burst_drive
from tools.walkthroughs.films.catalog import card_film_fixture, selected_photo_dimensions
from tools.walkthroughs.films.choices import choose_added_film
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.photos import keep_photo
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.menu_labels import select_reference
from tools.walkthroughs.target import stock_setting_ids

from decomp.mods.lib.color_chrome import law  # noqa: E402
from tools.walkthroughs import saved_settings

from ._law import predicted

LEVELS = ('OFF', 'WEAK', 'STRONG')
CARD_FILES, CARD_IDS = card_film_fixture()
# Six saturated patches and a gray one on a mid-gray field (sRGB scene values).
PATCHES = {'red': (200, 30, 30), 'yellow': (230, 200, 30), 'green': (40, 150, 50),
           'cyan': (40, 170, 200), 'blue': (30, 50, 170), 'magenta': (180, 40, 150), 'gray': (128, 128, 128)}
FIELD = 110
PATCH = 560                       # px, side
INSET = 120                       # px measured inside each patch edge
CONTINUOUS_DRIVE = 1
# The X-T20 emulator saves this scene with a strong yellow cast (gray Cb 75, Cr 154; cyan Cb 129, Cr 29), so its gray
# patch is a saturated color and its cyan patch a green one: the law deepens the first and leaves the second.
SCENE_HUES_CAST = ('xt20-211',)
DAYLIGHT = 5                      # WHITE BALANCE's row key
APPLIED = (0, 3)                  # with core 1, or on CPU0 alone
NOSTALGIC_NEG = 17
REALA_ACE = 18
# Each body's film tables by film ID, and the films whose table takes COLOR CHROME with it (`srgb_in_table`).
FILM_TABLES = Path(__file__).resolve().parents[2] / 'lib/film-tables/still/tables.json'
SAVED_DEFAULTS = {'effect': 'off', 'blue': 'off'}
# Observed drop against law.py's prediction for the patch's stored OFF
# pixels: JPEG rounding and shot-to-shot exposure (up to 1 level here).
TOLERANCE = 1.5


def _origin(index):
    column, row = index % 4, index // 4
    return 300 + column * (PATCH + 560), 600 + row * (PATCH + 900)


def _patch_scene(camera, guide):
    width, height = selected_photo_dimensions(camera)
    rgb = np.full((height, width, 3), FIELD, np.uint8)
    for index, color in enumerate(PATCHES.values()):
        x, y = _origin(index)
        rgb[y:y + PATCH, x:x + PATCH] = color
    data = rgb.tobytes()
    with guide.fixture('A color-patch scene: red, yellow, green, cyan, blue, magenta and gray on mid gray'):
        camera.set_scene_rgb(width, height, data)
    guide.report['patch_scene'] = dict(width=width, height=height, patches=PATCHES, sha256=sha256(data).hexdigest())


def _planes(camera, photo):
    """A saved JPEG's stored Y, Cb, Cr."""
    path = photo['path']
    store = camera.photo_store
    payload = store.get(path).payload if path in store else camera.card_file(path)
    with Image.open(BytesIO(payload)) as image:
        assert image.size == selected_photo_dimensions(camera), image.size
        image.draft('YCbCr', image.size)
        return np.asarray(image if image.mode == 'YCbCr' else image.convert('YCbCr'), np.float32)


def _blocks(camera, photo):
    """Stored Y, Cb, Cr inside each patch of a saved JPEG."""
    planes = _planes(camera, photo)
    out = {}
    for index, name in enumerate(PATCHES):
        x, y = _origin(index)
        out[name] = planes[y + INSET:y + PATCH - INSET, x + INSET:x + PATCH - INSET]
    return out


def _means(blocks):
    return {name: block.reshape(-1, 3).mean(axis=0) for name, block in blocks.items()}


def _patches(camera, photo):
    """Mean stored Y, Cb, Cr inside each patch of a saved JPEG."""
    return _means(_blocks(camera, photo))


def _drop(before, after):
    """Luma drop and chroma change per patch, rounded for the report."""
    return {name: dict(luma=round(float(before[name][0] - after[name][0]), 3),
                       chroma=round(float(np.hypot(*(after[name][1:] - before[name][1:]))), 3))
            for name in PATCHES}


def _predicted_reala_step(patches):
    """law.py's further drop from REALA ACE's built-in correction to COLOR
    CHROME STRONG, per patch: the luma before the built-in pass is the one the
    built-in pass maps to the measured value; STRONG is applied to that."""
    built, strong = (law.tables(law.config(law.load(), effect, 0, True)) for effect in (0, 2))
    out = {}
    for name, (y, cb, cr) in patches.items():
        pairs = np.zeros((1, 256, 4), np.uint8)
        pairs[..., 0] = pairs[..., 1] = np.arange(256)
        pairs[..., 2], pairs[..., 3] = round(cb), round(cr)
        before = int(np.argmin(np.abs(law.apply(pairs, *built)[0, :, 0].astype(int) - round(y))))
        out[name] = float(round(y) - law.apply(pairs[:, before:before + 1], *strong)[0, 0, 0])
    return out


def _has_table(camera, film):
    """Whether lib/film-tables ships `film`'s table for this body. REALA ACE's holds its built-in correction."""
    return str(film) in json.loads(FILM_TABLES.read_text())['bodies'].get(camera.catalog.firmware_id, {})


def _composed(camera, film):
    """Whether this body composes COLOR CHROME into `film`'s table. The X-T20 does not: its tables are fitted to
    the sRGB output and the ordinary pass runs after them."""
    return film in json.loads(FILM_TABLES.read_text())['srgb_in_table'].get(camera.catalog.firmware_id, ())


def _predicted_composed_step(patches, body, film):
    """The drop from a table film's OFF photograph to COLOR CHROME STRONG where the law is composed into the film's
    table (lib/film-tables): the camera's two composed tables, the film's table with the law at OFF / OFF (REALA
    ACE's bank: its built-in correction) or at STRONG taken at each node and the conversion to sRGB. Per patch, the
    working code the OFF table takes to the patch (from lib/color-space's inverse, corrected by the table's own
    output), then both tables at it."""
    from tools.film_model import camera_table as ct
    from tools.film_model import film_tables as ft
    words = ft.words(body, next(name for name, (identity, _) in ft.IDENTITY.items() if identity == film))
    name = 'REALA_ACE' if film == REALA_ACE else None
    off, strong = (ct.with_srgb(words, film=name, chrome=chrome) for chrome in (None, (2, 0)))
    out = {}
    for name, srgb in patches.items():
        working = ct.color_space(0, [srgb])[0]
        for _ in range(6):
            working = np.clip(working + srgb - ct.lookup(off, [working], ct.rgb_kernel)[0], 0, 255)
        out[name] = float(ct.lookup(off, [working], ct.rgb_kernel)[0, 0]
                          - ct.lookup(strong, [working], ct.rgb_kernel)[0, 0])
    return out


def _saved(camera, key):
    section = saved_settings.section(camera, 'color-chrome', {})
    if section is None:
        return None
    return section.get(key, SAVED_DEFAULTS[key])


def _word(camera, name):
    return camera.word(camera.symbols[name])


def _assert_pass(camera, effect, blue):
    """The last shot's pass applied these levels from the ordinary bank. The X-Processor Pro pass records the
    levels; the EXR II one records the bank."""
    assert _word(camera, 'color_chrome_last_status') in APPLIED, _word(camera, 'color_chrome_last_status')
    if 'color_chrome_last_bank' in camera.symbols:
        assert _word(camera, 'color_chrome_last_bank') == 0
    else:
        assert _word(camera, 'color_chrome_last_levels') == effect | blue << 4, _word(camera, 'color_chrome_last_levels')


def _view_row(camera, guide, label, item):
    with guide.step(f'View {label.rsplit(" ", 1)[0]} with {label}'):
        # The menu tree places each setting's row in SHOOTING MENU, or in a
        # COLOR CHROME card; its labels route to the row either way.
        select_reference(camera, ref(menu=item))


def _fixed_white_balance(camera, guide):
    """WHITE BALANCE DAYLIGHT on the X-T20, whose AUTO moves between two shots of this scene (gray Cb 75 to 92
    on 2.11), so a patch's change would not be the pass's alone. Set after the scene, whose fixture puts AUTO back."""
    if camera.catalog.firmware_id != 'xt20-211':
        return
    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_WB']
    route = camera.catalog.data['native_menu']['settings'][str(setting)]
    camera.return_to_shooting()
    with guide.action(navigation=True, capture=False):
        camera.change_stock_setting(setting, DAYLIGHT, **route, settle=True, opens_page=True)
    camera.return_to_shooting()


def _reference(camera, guide):
    # A fixed manual exposure, as in reala_ace: program AE alternates between
    # neighboring exposures on this scene by frame timing, and main-sync's
    # emulator put the OFF shot a step off the STRONG shot (green 41 vs 39).
    # ISO 400 keeps the gray patch under the FX BLUE law's knee (ISO 200 does not).
    fixed_exposure(camera, guide, 400)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _patch_scene(camera, guide)
    _fixed_white_balance(camera, guide)
    camera.return_to_shooting()
    # Every level's shot follows a playback visit. On the X100T 1.11 emulator
    # the stills before the first one are brighter-mapped differently (gray
    # 205 vs 231 at 1/250 F8 ISO 400, settings block unchanged), so view one
    # shot first and every compared shot shares the state.
    camera.enter_playback(camera.take_photo())
    camera.half_press_shutter()
    camera.return_to_shooting()
    # Let the live view settle after the scene change before the reference shot.
    settle_exposure(camera)
    photo = camera.take_photo()
    with guide.step('View a photograph of the patches with COLOR CHROME OFF'):
        return _patches(camera, photo)


def _levels(camera, guide, item, label, saved_key, level_of):
    """Every level of one row: WEAK, OFF, STRONG (a choice commits only when
    it changes the value). Each level's drop on each patch must match law.py
    applied to that patch's OFF value."""
    reference = _reference(camera, guide)
    shots, drops, blocks = {}, {}, {}
    for index in (1, 0, 2):
        level = LEVELS[index]
        apply_menu_choice(camera, guide, item, index, level)

        def verify(camera, guide, index=index, level=level):
            _view_row(camera, guide, f'{label} {level}', item)
            camera.return_to_shooting()
            count = _word(camera, 'color_chrome_shots')
            photo = camera.take_photo()
            keep_photo(camera, photo, level)
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with {label} {level}'):
                blocks[level] = _blocks(camera, photo)
                patches = _means(blocks[level])
                shots[level] = patches
                drops[level] = _drop(reference, patches)
                if index:
                    assert _word(camera, 'color_chrome_shots') == count + 1, 'one pass per shot'
                    _assert_pass(camera, *level_of(index))
                else:
                    assert _word(camera, 'color_chrome_shots') == count, 'OFF never runs the pass'
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera, saved_key) == level.lower(),
                              f'{label} {level} saved', seconds=10)
        camera.verify_option(item, index, verify)
    over_off = {level: _drop(shots['OFF'], shots[level]) for level in LEVELS[1:]}
    expected = {level: predicted(blocks['OFF'], *level_of(i + 1)) for i, level in enumerate(LEVELS[1:])}
    guide.report[f'{saved_key}_patches'] = dict(over_reference=drops, over_off=over_off, predicted=expected)
    for level in LEVELS[1:]:
        for name in PATCHES:
            observed, law_drop = over_off[level][name]['luma'], expected[level][name]
            assert abs(observed - law_drop) <= TOLERANCE, (level, name, observed, law_drop)
    affected = [name for name in PATCHES if expected['STRONG'][name] >= 3]
    assert affected, expected
    for name in affected:
        assert 0.5 < over_off['WEAK'][name]['luma'] < over_off['STRONG'][name]['luma'], (name, over_off)
        assert over_off['STRONG'][name]['chroma'] < TOLERANCE, ('chroma kept', name, over_off)
    # The emulator renders the gray patch with a slight tint, above the law's
    # chroma knee: it may lose a level or two, as the law predicts, no more. The
    # OFF shot is a separate exposure, so its gray can land a level off the
    # others' (CUPERTINO's frame timing does); bound the drop by the law's
    # prediction plus the same tolerance as every patch, not by a fixed count.
    if camera.catalog.firmware_id not in SCENE_HUES_CAST:
        assert expected['STRONG']['gray'] < 3, expected
    assert over_off['STRONG']['gray']['luma'] <= expected['STRONG']['gray'] + TOLERANCE, (expected, over_off)
    return affected


@still_capture_inputs
@walkthrough('Choose the Color Chrome effect', role='hero', hero=ref(menu='color_chrome_effect_item'))
def color_chrome_effect(camera, guide):
    affected = _levels(camera, guide, 'color_chrome_effect_item', 'COLOR CHROME EFFECT', 'effect',
                       lambda level: (level, 0))
    # The luma gate leaves bright saturated colors (the yellow patch) alone.
    assert 'red' in affected, affected
    if camera.catalog.firmware_id not in SCENE_HUES_CAST:
        assert 'gray' not in affected, affected


@still_capture_inputs
@walkthrough('Choose Color Chrome FX Blue', role='hero', hero=ref(menu='color_chrome_blue_item'))
def color_chrome_fx_blue(camera, guide):
    affected = _levels(camera, guide, 'color_chrome_blue_item', 'COLOR CHROME FX BLUE', 'blue',
                       lambda level: (0, level))
    assert 'blue' in affected and not {'red', 'yellow'} & set(affected), affected
    if camera.catalog.firmware_id not in SCENE_HUES_CAST:
        assert 'cyan' in affected, affected


# No hidden films, so the picker lists NOSTALGIC Neg.
@card_files({**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Shoot bursts with NOSTALGIC Neg. and Color Chrome')
def continuous_drive(camera, guide):
    """Burst frames at every burst rate run the single frame's passes, NOSTALGIC Neg.'s film table (a CPU pass where
    the body has one) and COLOR CHROME EFFECT STRONG, and each burst's first frame drops each patch by law.py's
    prediction for the single frame at OFF (composed into the film's table where lib/film-tables ships one, as in
    reala_ace). Stock develops a burst frame up to half a level from a single frame
    (X70 1.10 emulator, no effect: gray Y 0.5, mean |YCbCr| 0.30), inside the law's tolerance; a burst frame is not
    compared with the single STRONG frame pixel for pixel. Later frames are not compared: the X-E2S emulator exposes
    them from a different RAW (a PROVIA burst without any pass gives Y 249 against the single frame's 163; board
    unit xe2s-111:emulator:burst-raw). Fixed manual exposure: program AE alternates between neighboring exposures on
    this scene."""
    fixed_exposure(camera, guide, 200)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    wait_loaded(camera, CARD_IDS)
    _patch_scene(camera, guide)
    choose_added_film(camera, guide, NOSTALGIC_NEG)
    camera.return_to_shooting()
    off = _blocks(camera, camera.take_photo())
    composed = _composed(camera, NOSTALGIC_NEG)
    expected = (_predicted_composed_step(_means(off), camera.catalog.firmware_id, NOSTALGIC_NEG) if composed
                else predicted(off, 2, 0))
    tolerance = TOLERANCE + 0.5 if composed else TOLERANCE
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    camera.return_to_shooting()
    camera.take_photo()
    single_passes = still_timing_record.read(camera)['passes']
    drive = select_burst_drive(camera, guide)
    rates = drive['rates']
    assert input_setting(camera, 'cont_mode') == CONTINUOUS_DRIVE, drive
    guide.report['burst_rates'] = dict(setting_id=drive['setting_id'], rates=rates)
    assert len(rates) >= 2, rates
    found = {}
    for rate in rates:
        select_burst_drive(camera, guide, rate=rate)
        assert input_setting(camera, 'cont_mode') == CONTINUOUS_DRIVE
        paths = hold_burst(camera, guide, 3)
        with guide.step(f'View the burst photographs (rate {rate})'):
            assert _word(camera, 'color_chrome_last_status') in APPLIED
            passes = still_timing_record.read(camera)['passes']
            assert {order for order, counts in passes.items() if counts >= 3000} == \
                {order for order, counts in single_passes.items() if counts >= 3000}, (single_passes, passes)
            before, after = _means(off), _patches(camera, dict(path=paths[0]))
            found[rate] = {name: round(float(before[name][0] - after[name][0]), 3) for name in PATCHES}
    guide.report['burst_first_frames'] = dict(luma_drop=found, predicted=expected, composed=composed)
    for rate, drop in found.items():
        assert drop['red'] > 2 and drop['blue'] > 2, ('saturated patches deepen', rate, drop)
        for name in PATCHES:
            assert abs(drop[name] - expected[name]) <= tolerance, ('the law on the OFF frame', rate, name, drop, expected)


if not burst_offered():
    del continuous_drive


# No hidden films, so the picker lists every film the walkthrough orders by.
@card_files({**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Take REALA ACE photographs with their built-in Color Chrome')
def reala_ace(camera, guide):
    """REALA ACE's built-in correction (REALA bank) applies with COLOR CHROME and
    FX BLUE OFF, and STRONG darkens further from there. Where lib/film-tables
    ships REALA ACE's table, the table holds the correction and the pass counts
    no shot at OFF; elsewhere the pass runs it. STRONG is composed into the
    table too at COLOR SPACE sRGB, except on the X-T20, where the ordinary pass
    runs on the table's output. Both shots
    are at a fixed manual exposure (1/250, F8, ISO 200): program AE alternates
    between two neighboring exposures on this scene, and which one a shot gets
    follows frame timing, so a faster firmware moved the patches by an exposure
    step (yellow -3, gray -5) with the pass itself unchanged."""
    fixed_exposure(camera, guide, 200)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    wait_loaded(camera, CARD_IDS)
    _patch_scene(camera, guide)
    _fixed_white_balance(camera, guide)
    choose_added_film(camera, guide, REALA_ACE)
    camera.return_to_shooting()
    # One playback visit first, as in _reference (X100T: shots before it map darker).
    camera.enter_playback(camera.take_photo())
    camera.half_press_shutter()
    camera.return_to_shooting()
    count = _word(camera, 'color_chrome_shots')
    photo = camera.take_photo()
    with guide.step('View a REALA ACE photograph with COLOR CHROME OFF'):
        blocks = _blocks(camera, photo)
        built_in = _means(blocks)
        in_table, composed = _has_table(camera, REALA_ACE), _composed(camera, REALA_ACE)
        if in_table:
            assert _word(camera, 'color_chrome_shots') == count, 'REALA ACE takes its correction in its table'
        else:
            assert _word(camera, 'color_chrome_shots') == count + 1, 'REALA ACE runs its built-in correction'
            assert _word(camera, 'color_chrome_last_bank') == 1
            assert _word(camera, 'color_chrome_last_status') in APPLIED
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    camera.return_to_shooting()
    photo = camera.take_photo()
    with guide.step('View a REALA ACE photograph with COLOR CHROME STRONG'):
        strong = _patches(camera, photo)
        drop = _drop(built_in, strong)
        if composed:
            expected = _predicted_composed_step(built_in, camera.catalog.firmware_id, REALA_ACE)
        elif in_table:
            assert _word(camera, 'color_chrome_shots') == count + 1, 'STRONG runs the pass after the table'
            _assert_pass(camera, 2, 0)
            expected = predicted(blocks, 2, 0)
        else:
            assert _word(camera, 'color_chrome_last_bank') == 1
            expected = _predicted_reala_step(built_in)
        guide.report['reala_strong_over_built_in'] = dict(observed=drop, predicted=expected)
        for name in PATCHES:
            assert abs(drop[name]['luma'] - expected[name]) <= TOLERANCE + 0.5, (name, drop, expected)
        assert drop['red']['luma'] > 3, drop


for_each_theme(color_chrome_effect)
for_each_theme(color_chrome_fx_blue)
