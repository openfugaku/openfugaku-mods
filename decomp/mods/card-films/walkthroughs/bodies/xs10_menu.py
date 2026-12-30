"""X-S10 3.11: film files of FUJIMOD/FILMS on the SD card in the Focal menu's IMAGE QUALITY SETTING > FILM SIMULATION
(lib/films/picker/xpp/cards.c with three-film-choice's film_cards_body_xt4.h).

The files are this repository's own test films (card-films/tests/fixtures/authored): 201WARM.JSN gives every group
on CLASSIC Neg., 202MUTED.JSN only a chroma row on CLASSIC CHROME. LEICA X (213) is the mod's built-in card film and
needs no file. The loader publishes them in file-number order after the added films, at choice keys from 0x24.

- `card_film_choices` chooses each card film and restores the first film.
- `card_film_still` takes stills through a card film and compares what stock holds around it (`_stock`). Stock's own
  records are the reference, not the mod's: the settings bank's film setting, read as the bytes of settings bank 0,
  the live parameters' film cache, the film icon stock draws on the shooting screen, and the FilmMode tag (0x1401)
  stock writes in each JPEG. A card film stands on PROVIA in stock's records, as the added films do, so stock shows
  PROVIA/STANDARD while one is selected, and a stock film chosen after it leaves the bank exactly as the same film did
  before it, but for the bytes a still itself changes (its counters). The picker is live, and walking down it over the
  ACROS rows leaves the filter ACROS remembers (property 0x447) as it was (lib/focal/xpp-menu-model live.c). The
  still's RECC pages (film-sims' tone.py reads them) hold the card film's recipe, and the curve the file's points.
- `card_film_matches_added_film` writes the mod's own added film Neutral as a file on PROVIA (203TWIN.JSN), and
  takes a still with each. The two photographs must be the same picture;
  PROVIA's must not be.
- `card_film_restored` starts with SETTINGS.JSN naming film 201 and its file: the film is chosen
  and a still is developed with it. The fixture writes that file; `card_film_kept` shows the camera writes the same
  section when the film is chosen on the Focal page.
- `card_film_kept` chooses Test Warm on the Focal page (one write of SETTINGS.JSN, stock's film setting stays PROVIA),
  starts the camera again on the card's own files (`restart_with_sd_card`) and finds the film chosen; a stock film
  chosen after it clears the saved name; Test Muted chosen and its file deleted before the next start leaves the
  stock film and no error.
- `card_film_menu_reset` answers stock's STILL MENU RESET with OK while Test Warm is chosen: stock's film setting holds
  PROVIA already, so the mod has to take the card film back itself, in use and in SETTINGS.JSN, at once and after the
  next start. The file stays on the card and in the list.
- `card_film_file_removed` starts with SETTINGS.JSN naming it and no such file on the card: no row, no film chosen. The
  emulated card cannot be changed while the camera runs, so the removal is the next start's.
- `card_films_feature` hides and shows the card rows with HIDE FEATURES > CARD FILMS.
"""
import importlib
from io import BytesIO
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

from decomp.mods.lib.films.picker.xpp.tests import card_film_xt3 as card
from emulator.viewer.xs10_311 import focal_nav as nav

tone = importlib.import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.tone')

ROOT = Path(__file__).resolve().parents[5]
FIXTURES = ROOT / 'decomp/mods/card-films/tests/fixtures/authored'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
WARM_FILE, MUTED_FILE = (f'FUJIMOD/FILMS/{name}' for name in ('201WARM.JSN', '202MUTED.JSN'))
FILES = {path: (FIXTURES / Path(path).name).read_bytes() for path in (WARM_FILE, MUTED_FILE)}
CHOSEN = b'{"stock_choices":{"current":{"values":[{"setting":"film_simulation","value":"card_201"}]}}}\n'
IMAGE_QUALITY, SET_UP, FILM = 'IMAGE QUALITY SETTING', 'SET UP', 'FILM SIMULATION'
CARD_FIRST = 0x24                   # the first card film key: after the stock keys and the four added films
WARM, MUTED = CARD_FIRST, CARD_FIRST + 1
LOADED = (201, 202, 213)            # file numbers in list order; 213 is the built-in LEICA X
NEUTRAL = 0x22                      # the added film with the file's twin below
TWIN_FILE = 'FUJIMOD/FILMS/203TWIN.JSN'         # that film on PROVIA (lib/films/picker/xpp/tests/test_card_convert_xt4.py)
TWIN = (FIXTURES / '203TWIN.JSN').read_bytes()
PROVIA, CLASSIC_CHROME, ACROS_G = 0, 0xe, 0x16     # stock picker keys (menu_tables.json)
FILM_MODE = {PROVIA: 0x000, CLASSIC_CHROME: 0x600}     # the MakerNote's values (tools/film_sim_recipes.py)
BANK, BANK_SIZE = 0x1b60504, 0x95f8                    # targets/xs10-311.json audit settings_bank0
# The bank's bytes of properties 0x446 (UI_SETP_FILM_SIM) and 0x447 (its ACROS filter). Stock's setting writer
# 0x010bd574 dispatches them to 0x010e462c and 0x010e4ef0, whose mirror bytes +0x69 and +0x6c are as far apart.
# ACROS_BYTE is stock's memory of the last ACROS filter; the live picker sets it while the focus is on one of those
# rows and takes it back after.
FILM_BYTE, ACROS_BYTE = 0x2e9, 0x2ec
FILM_ICON = 682, 434, 718, 470      # stock's film icon on the shooting screen (left, top, right, bottom)


def _loaded(camera, ids=LOADED):
    camera.wait_until(lambda: nav.mod_int(camera, 'film_card_shown') == len(ids)
                      and nav.mod_int(camera, 'film_card_count') == len(ids), 'the card films to load', seconds=20)
    held = camera.read(camera.mod_address('film_card_ids'), len(ids))
    assert tuple(held) == tuple(ids), tuple(held)


def _settings_read(camera):
    """Wait until lib/menu-stock-choices' section of SETTINGS.JSN was read: x70_settings_io's loads, errors, found and
    applied (words 5, 7, 9 and 10, after the file's eight words)."""
    io = camera.mod_address('x70_stock_choice_settings') + 32
    camera.wait_until(lambda: struct.unpack('<11i', camera.read(io, 44))[5] > 0, 'SETTINGS.JSN to be read', seconds=20)
    words = struct.unpack('<11i', camera.read(io, 44))
    assert (words[7], words[9], words[10]) == (0, 1, 1), words


def _open_tab(camera, title):
    nav.open_page(camera)
    tab = nav.tab_index(camera, title)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)


def _rows(camera):
    """(caption, key) of every choice of the open picker, list order."""
    rows = []
    for index in range(nav.state(camera).choices):
        nav.move_choice(camera, index)
        rows.append((nav.choice_label(camera), nav.state(camera).choice_key))
    return rows


def _choose(camera, guide, key, name):
    """FILM SIMULATION > the film with picker key `key` on the Focal page, then the shooting screen."""
    _open_tab(camera, IMAGE_QUALITY)
    count = nav.open_picker(camera, FILM).choices
    for index in (range(count - 1, -1, -1) if key >= tone.FIRST_ADDED else range(count)):
        nav.move_choice(camera, index)
        if nav.state(camera).choice_key == key:
            break
    else:
        raise AssertionError(f'the FILM SIMULATION picker lists no key {key:#x}')
    with guide.step(f'Choose FILM SIMULATION > {name}'):
        nav.apply_choice(camera, index)
    nav.close_page(camera)
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)
    assert camera.focal_health().error == 0


def _film_mode(data):
    """The FilmMode (0x1401) values of a JPEG's MakerNote, as stock wrote them."""
    with Image.open(BytesIO(data)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'JPEG lacks the native Fuji MakerNote'
    offset, = struct.unpack_from('<I', maker, 8)
    count, = struct.unpack_from('<H', maker, offset)
    return [word & 0xffff for tag, kind, length, word in
            (struct.unpack_from('<HHII', maker, offset + 2 + 12 * n) for n in range(count)) if tag == 0x1401]


def _stock(camera):
    """What stock holds: settings bank 0 and the live parameters' film."""
    return dict(bank=camera.read(BANK, BANK_SIZE),
                cache=camera.read(camera.mod_address('live_params_film_cache'), 1)[0])


def _changed(before, after):
    return {n: (a, b) for n, (a, b) in enumerate(zip(before['bank'], after['bank'])) if a != b}


def _shoot(camera, guide, name):
    stock = _stock(camera)
    with guide.step(f'Take a still with {name}'):
        photo = camera.take_photo()
        data = camera.card_file(photo['path'])
        assert data, photo['path']
        image = Image.open(BytesIO(data))
        image.load()
        assert image.size == tone.L, (photo['path'], image.size)
    return dict(image=image, mode=_film_mode(data), tone=tone._curves(tone._page(camera)),
                ycbcr=tone._ycbcr(tone._page(camera, tone.YCBCR_PAGE)), bars=tone._bars(image), stock=stock,
                icon=camera.pixels(FILM_ICON),
                counters=set(_changed(stock, _stock(camera))))


def _recipe(camera, slot):
    """Card film `slot`'s published recipe: chroma, bands and curve."""
    size = tone.RECIPE_SIZE
    data = camera.read(camera.mod_address('film_card_recipes') + size * slot, size)
    return dict(chroma=struct.unpack_from('<4h', data, tone.RECIPE_CHROMA),
                edges=tuple(data[tone.RECIPE_BOUNDS:tone.RECIPE_BOUNDS + 4]),
                bands=tuple(zip(struct.unpack_from('<5h', data, tone.RECIPE_CORRECTIONS),
                                struct.unpack_from('<5H', data, tone.RECIPE_GAINS))),
                curve=struct.unpack_from(f'<{tone.KNOTS}H', data, tone.RECIPE_POINTS))


def _chroma(page):
    m = page['matrix']
    return m['m00'], m['m11'], m['m01'], m['m10']


@card_files(FILES)
@walkthrough('Choose the card films on the X-S10', role='test')
def card_film_choices(camera, guide):
    _loaded(camera)
    _open_tab(camera, IMAGE_QUALITY)
    original = nav.open_picker(camera, FILM).picker_current
    rows = _rows(camera)
    cards = [(index, *row) for index, row in enumerate(rows) if row[1] >= CARD_FIRST]
    assert [key for _, _, key in cards] == [CARD_FIRST + n for n in range(len(LOADED))], rows
    assert [index for index, _, _ in cards] == list(range(len(rows) - len(LOADED), len(rows))), rows
    names = [json.loads(FILES[path])['name'] for path in (WARM_FILE, MUTED_FILE)] + ['LEICA X']
    assert [label.upper() for _, label, _ in cards] == [name.upper() for name in names], cards
    # From the last row, where the walk down the list ended: the live picker applies every row it passes.
    for (index, label, key), identity in reversed(list(zip(cards, LOADED))):
        if not nav.state(camera).picker:
            nav.open_picker(camera, FILM)
        nav.move_choice(camera, index)
        with guide.step(f'Choose FILM SIMULATION > {label}'):
            nav.apply_choice(camera, index)
        nav.wait_row_shows(camera, FILM, label)
        assert nav.mod_int(camera, 'film_choice_key') == key, (label, nav.mod_int(camera, 'film_choice_key'), key)
        assert nav.local_int(camera, 'selected_card_id') == identity, (label, identity)
    nav.open_picker(camera, FILM)
    with guide.step('Choose the first film again'):
        nav.apply_choice(camera, original)
    assert nav.mod_int(camera, 'film_choice_key') == 0 and nav.local_int(camera, 'selected_card_id') == 0
    assert nav.open_picker(camera, FILM).picker_current == original
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@still_capture_inputs
@card_files(FILES)
@walkthrough('Take a still with a card film on the X-S10', role='test')
def card_film_still(camera, guide):
    camera.prepare_still_capture()
    _loaded(camera)
    _choose(camera, guide, PROVIA, 'PROVIA')
    _shoot(camera, guide, 'PROVIA (the setup\'s exposure)')
    _choose(camera, guide, ACROS_G, 'ACROS +G FILTER')
    acros_g = _stock(camera)
    shots = {}
    for label, key, name in (('PROVIA', PROVIA, 'PROVIA'), ('CC', CLASSIC_CHROME, 'CLASSIC CHROME'),
                             ('WARM', WARM, 'Test Warm'), ('CC after WARM', CLASSIC_CHROME, 'CLASSIC CHROME'),
                             ('MUTED', MUTED, 'Test Muted'), ('PROVIA after MUTED', PROVIA, 'PROVIA')):
        _choose(camera, guide, key, name)
        assert nav.mod_int(camera, 'film_choice_key') == (key if key >= CARD_FIRST else 0), name
        shots[label] = _shoot(camera, guide, name)
    stock = {label: shot['stock'] for label, shot in shots.items()}
    counters = set.union(*(shot['counters'] for shot in shots.values()))
    print('CARD FILM stock', {label: (shot['stock']['cache'], [hex(m) for m in shot['mode']],
                                      {hex(k): v for k, v in _changed(stock['PROVIA'], shot['stock']).items()})
                              for label, shot in shots.items()}, 'counters', sorted(map(hex, counters)),
          'after ACROS +G', acros_g['bank'][ACROS_BYTE])

    with guide.step('Stock holds PROVIA under a card film and its own film again after it'):
        assert not counters & {FILM_BYTE, ACROS_BYTE}, counters
        assert set(_changed(stock['PROVIA'], stock['CC'])) - counters == {FILM_BYTE}, \
            _changed(stock['PROVIA'], stock['CC'])
        assert stock['PROVIA']['cache'] != stock['CC']['cache'], stock['CC']['cache']
        for label, like in (('WARM', 'PROVIA'), ('MUTED', 'PROVIA'), ('CC after WARM', 'CC'),
                            ('PROVIA after MUTED', 'PROVIA')):
            changed = {k: v for k, v in _changed(stock[like], stock[label]).items() if k not in counters}
            assert not changed, (label, changed)
            assert stock[label]['cache'] == stock[like]['cache'], label
            assert shots[label]['mode'] == shots[like]['mode'], (label, shots[label]['mode'])
            assert shots[label]['icon'] == shots[like]['icon'], label
        assert shots['PROVIA']['icon'] != shots['CC']['icon']
        assert shots['PROVIA']['mode'] == [FILM_MODE[PROVIA]] and shots['CC']['mode'] == [FILM_MODE[CLASSIC_CHROME]], \
            (shots['PROVIA']['mode'], shots['CC']['mode'])

    with guide.step('Test Warm\'s still is developed with the file\'s curve, chroma and luma bands'):
        recipe, shot = _recipe(camera, 0), shots['WARM']
        assert shot['tone'][0] == tone.STANDARD, shot['tone'][0]
        assert shot['tone'][1] == [recipe['curve']] * 3, shot['tone'][1]
        assert shot['tone'][1] != shots['PROVIA']['tone'][1]
        points = json.loads(FILES[WARM_FILE])['tone_curve']['combined']['points']      # and the file's own numbers
        assert max(abs(shot['tone'][1][0][knot] - point) for knot, point in zip(card.COMMON_KNOTS, points)) <= 24, \
            (shot['tone'][1][0], points)
        assert _chroma(shot['ycbcr']) == recipe['chroma'], (shot['ycbcr'], recipe)
        assert shot['ycbcr']['edges'] == recipe['edges'] and shot['ycbcr']['bands'] == recipe['bands'], \
            (shot['ycbcr'], recipe)
        assert recipe['edges'] == tuple(json.loads(FILES[WARM_FILE])['luma']['bounds']), recipe

    with guide.step('Test Muted\'s still keeps CLASSIC CHROME\'s curve and bands and has the file\'s chroma'):
        recipe, shot = _recipe(camera, 1), shots['MUTED']
        assert shot['tone'] == shots['CC']['tone'], shot['tone']
        assert shot['ycbcr']['bands'] == shots['CC']['ycbcr']['bands'], (shot['ycbcr'], shots['CC']['ycbcr'])
        assert _chroma(shot['ycbcr']) == recipe['chroma'] != _chroma(shots['CC']['ycbcr']), (shot['ycbcr'], recipe)

    with guide.step('The card films\' color reaches the photographs, and the stock films match before and after'):
        moved = {label: float(np.abs(shots[label]['bars'] - shots[like]['bars']).max())
                 for label, like in (('WARM', 'PROVIA'), ('MUTED', 'CC'), ('CC after WARM', 'CC'),
                                     ('PROVIA after MUTED', 'PROVIA'))}
        print('CARD FILM color bars (largest Cb, Cr difference)', moved)
        assert moved['WARM'] >= 3 and moved['MUTED'] >= 3, moved
        assert moved['CC after WARM'] <= 1 and moved['PROVIA after MUTED'] <= 1, moved


@still_capture_inputs
@card_files({TWIN_FILE: TWIN})
@walkthrough('An added film written as a card film gives the same photograph on the X-S10', role='test')
def card_film_matches_added_film(camera, guide):
    camera.prepare_still_capture()
    _loaded(camera, (203, 213))
    _choose(camera, guide, PROVIA, 'PROVIA')
    _shoot(camera, guide, 'PROVIA (the setup\'s exposure)')
    shots = {}
    for label, key, name in (('added', NEUTRAL, 'Neutral'), ('card', CARD_FIRST, 'Neutral file'),
                             ('PROVIA', PROVIA, 'PROVIA')):
        _choose(camera, guide, key, name)
        shots[label] = np.asarray(_shoot(camera, guide, name)['image'].convert('YCbCr'), np.int16)
    def difference(label):
        moved = np.abs(shots[label] - shots['added'])
        return moved.mean(axis=(0, 1)).round(3).tolist(), np.percentile(moved, 99.9, axis=(0, 1)).tolist()
    same, other = difference('card'), difference('PROVIA')
    print('CARD FILM and the added film it copies: (mean, 99.9 % of pixels) difference in Y, Cb, Cr', same,
          'PROVIA', other)
    with guide.step('The card film\'s photograph is the added film\'s'):
        assert max(same[0]) <= 0.5 and max(same[1]) <= 2, same
    with guide.step('PROVIA\'s photograph is another picture'):
        assert max(other[0][1:]) >= 2 and max(other[1][1:]) >= 6, other


def _chosen(camera):
    """The picker row the I.Q. page opens FILM SIMULATION on: (caption, key); closes the page."""
    _open_tab(camera, IMAGE_QUALITY)
    nav.open_picker(camera, FILM)
    row = nav.choice_label(camera), nav.state(camera).choice_key
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    nav.close_page(camera)
    return row


@still_capture_inputs
@card_files({SETTINGS: CHOSEN, **FILES})
@walkthrough('Start with a chosen card film on the X-S10', role='test')
def card_film_restored(camera, guide):
    camera.prepare_still_capture()
    _loaded(camera)
    _settings_read(camera)
    assert nav.local_int(camera, 'selected_card_id') == 201
    # film_choice_key is the last row chosen in this run, so it is still 0: a start resolves the file number.
    assert _chosen(camera) == ('Test Warm', WARM)
    shot, recipe = _shoot(camera, guide, 'the restored Test Warm'), _recipe(camera, 0)
    with guide.step('The film chosen before the start develops the still'):
        assert shot['tone'][1] == [recipe['curve']] * 3, shot['tone'][1]
        assert _chroma(shot['ycbcr']) == recipe['chroma'], (shot['ycbcr'], recipe)


@still_capture_inputs
@card_files({SETTINGS: CHOSEN, MUTED_FILE: FILES[MUTED_FILE]})
@walkthrough('Start without the chosen card film\'s file on the X-S10', role='test')
def card_film_file_removed(camera, guide):
    camera.prepare_still_capture()      # the mode dial at M, where the list has no AUTO film of stock's
    _loaded(camera, (202, 213))
    _settings_read(camera)
    # The start still remembers file 201 and selects no other film: stock processing on stock's own setting.
    assert nav.local_int(camera, 'selected_card_id') == 201
    assert (nav.mod_int(camera, 'film_choice_key'), nav.mod_int(camera, 'film_sims_active')) == (0, 0)
    chosen = _chosen(camera)
    assert chosen[1] == PROVIA, chosen
    _open_tab(camera, IMAGE_QUALITY)
    with guide.step('FILM SIMULATION lists only the files on the card'):
        nav.open_picker(camera, FILM)
        cards = [row for row in _rows(camera) if row[1] >= CARD_FIRST]
    assert [key for _, key in cards] == [CARD_FIRST, CARD_FIRST + 1], cards
    assert [label.upper() for label, _ in cards] == ['TEST MUTED', 'LEICA X'], cards
    nav.close_page(camera)


@card_files(FILES)
@walkthrough('Hide and show CARD FILMS on the X-S10', role='test')
def card_films_feature(camera, guide):
    _loaded(camera)
    _open_tab(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.enter_group(camera, 'HIDE FEATURES')
    for option, choice, shown in ((1, 'HIDE', 0), (0, 'SHOW', len(LOADED))):
        nav.choose_label(camera, 'CARD FILMS', choice)

        def verify(camera, guide, choice=choice, shown=shown):
            with guide.step(f'HIDE FEATURES > CARD FILMS is {choice}'):
                nav.wait_row_shows(camera, 'CARD FILMS', choice)
                camera.wait_until(lambda: nav.mod_int(camera, 'film_card_shown') == shown,
                                  f'the card films after {choice}')
            assert nav.mod_int(camera, 'film_cards_enabled') == int(choice == 'SHOW')
        camera.verify_option('fm_feature_row_33', option, verify)
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


keep = importlib.import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.keep')
menu_reset = importlib.import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.menu_reset')
# film_sims_active of a film that is not one of the added films (lib/film-engine/xp4/profile-latches/gate.c).
CARD_IN_USE = 0xff


def _card_chosen(camera, guide, key, name, saved, identity):
    """Choose the film on the Focal page: one write of SETTINGS.JSN, which then keeps `saved`; stock's own film
    setting holds the stock film the choice stands on."""
    requests, saves = keep._requests(camera), keep._io(camera, keep.IO_SAVES)
    _choose(camera, guide, key, name)
    assert keep._requests(camera) == requests + 1, (name, keep._requests(camera), requests)
    camera.wait_until(lambda: keep._io(camera, keep.IO_SAVES) == saves + 1 and keep._saved_film(camera) == saved,
                      f'SETTINGS.JSN to keep {saved!r}', seconds=30)
    assert nav.local_int(camera, 'selected_card_id') == identity, (name, nav.local_int(camera, 'selected_card_id'))
    assert nav.mod_int(camera, 'film_choice_key') == (key if key >= CARD_FIRST else 0), name


@card_files(FILES)
@walkthrough('A card film chosen in the Focal menu is kept over power off on the X-S10', role='test')
def card_film_kept(camera, guide):
    _loaded(camera)
    keep._started(camera)                   # the mode dial at M
    assert keep._saved_film(camera) in (None, ''), keep._saved_film(camera)
    _card_chosen(camera, guide, WARM, 'Test Warm', 'card_201', 201)
    # The section the camera wrote is the one `card_film_restored` starts from.
    assert json.loads(camera.card_file(SETTINGS))['stock_choices'] == json.loads(CHOSEN)['stock_choices'], \
        camera.card_file(SETTINGS)
    with guide.step('Stock\'s film setting holds PROVIA under the card film'):
        assert camera.read(BANK + FILM_BYTE, 1)[0] == keep.STOCK_FILMS[keep.PROVIA], camera.read(BANK + FILM_BYTE, 1)

    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _loaded(camera)
    keep._started(camera)
    _settings_read(camera)
    assert nav.local_int(camera, 'selected_card_id') == 201
    with guide.step('Test Warm is the film after the start'):
        assert _chosen(camera) == ('Test Warm', WARM)
    assert camera.read(BANK + FILM_BYTE, 1)[0] == keep.STOCK_FILMS[keep.PROVIA]
    assert (keep._requests(camera), keep._io(camera, keep.IO_SAVES)) == (0, 0), keep._io(camera, keep.IO_SAVES)

    # A stock film chosen after it clears the saved card film.
    _card_chosen(camera, guide, CLASSIC_CHROME, 'CLASSIC CHROME', '', 0)
    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _loaded(camera)
    keep._started(camera)
    assert keep._saved_film(camera) == '', keep._saved_film(camera)
    assert (nav.local_int(camera, 'selected_card_id'), nav.mod_int(camera, 'film_choice_key')) == (0, 0)
    with guide.step('No card film is chosen after the start'):
        assert _chosen(camera)[1] < tone.FIRST_ADDED

    # The chosen film's file deleted while the camera was off: no row, the stock film, no error.
    _card_chosen(camera, guide, MUTED, 'Test Muted', 'card_202', 202)
    with guide.step('Switch the camera off, delete the film\'s file and start it again'):
        camera.restart_with_sd_card(without=[MUTED_FILE])
    _loaded(camera, (201, 213))
    keep._started(camera)
    _settings_read(camera)
    assert (nav.mod_int(camera, 'film_choice_key'), nav.mod_int(camera, 'film_sims_active')) == (0, 0)
    with guide.step('The stock film is in use without the chosen film\'s file'):
        chosen = _chosen(camera)
        assert chosen[1] < tone.FIRST_ADDED, chosen
    assert camera.read(BANK + FILM_BYTE, 1)[0] == keep.STOCK_FILMS[keep.PROVIA]
    assert camera.focal_health().error == 0, camera.focal_health()


@card_files(FILES)
@walkthrough('STILL MENU RESET takes a card film back on the X-S10', role='test')
def card_film_menu_reset(camera, guide):
    def taken_back(text):
        camera.wait_until(lambda: keep._held(camera) == keep._reads(keep.PROVIA), f'PROVIA in use {text}', seconds=5)
        assert nav.local_int(camera, 'selected_card_id') == 0, nav.local_int(camera, 'selected_card_id')
        with guide.step(f'FILM SIMULATION is PROVIA {text}'):
            assert _chosen(camera)[1] == PROVIA

    _loaded(camera)
    keep._started(camera)                   # the mode dial at M
    _card_chosen(camera, guide, WARM, 'Test Warm', 'card_201', 201)
    camera.wait_until(lambda: keep._held(camera) == (keep.STOCK_FILMS[keep.PROVIA], WARM, CARD_IN_USE),
                      'Test Warm in use', seconds=5)
    menu_reset._reset(camera, guide, 'STILL MENU RESET')
    taken_back('after STILL MENU RESET')
    camera.wait_until(lambda: keep._saved_film(camera) == '', 'SETTINGS.JSN to keep no film', seconds=30)
    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _loaded(camera)                         # both files are still on the card
    keep._started(camera)
    _settings_read(camera)
    taken_back('after the next start')
    assert keep._saved_film(camera) == '', keep._saved_film(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
