"""X-S10 3.11: an added film's tone curves, chroma row and luma bands reach the still's develop (lib/films/xt4
curve.c and chroma.c).

The guide chooses films on the I.Q. FILM SIMULATION picker and takes a still after each: PROVIA, NOSTALGIC Neg.,
REALA ACE, then PROVIA again. A build that links Focalized UI opens its Focal page on MENU/OK in place of the stock
menu, so there the film is chosen on the Focal page's FILM SIMULATION picker (`emulator.viewer.xs10_311.focal_nav`),
whose choices carry the stock picker's keys; otherwise on the stock picker. A first still is taken before them,
because the first still after the setup is exposed apart from the later ones (the X-S10 still guides).

On the still-capture board profile, RECC develops each still band through the colour pages the firmware programs.
The tone page's three channel curves are 31 knots each at 0xfff86224, 0xfff86264 and 0xfff862a4: 16 words, two
knots to a word with the earlier low, and the last word holding one knot. The segment nibbles are at 0xfff8621c
and 0xfff86220. Only a still programs that page, and the RECC device keeps
each word's last write, so the guide reads the page from the device's state after each still. It checks:

- **Registers.** The NOSTALGIC Neg. still's curves are the recipe's three channels (lib/films/xt4's
  `xt4_film_recipes`, from X100VI 1.31's records). REALA ACE's recipe has one curve, PROVIA's record word for word,
  and the hook gives it to all three channels, so its still programs the PROVIA still's words. Both PROVIA stills
  program the same words, and the header is the standard one on every still. `film_sims_curve_applied` counts the
  added films' builds only.
- **Pixels on the grey ramp.** The board's scene (colour bars) holds a grey ramp in its bottom quarter, 16 to 235
  across the frame. NOSTALGIC Neg.'s curves lie below PROVIA's in the deep shadows in all three channels (by 272 to
  427 of 16383 at inputs 32 to 128, where PROVIA's still is 4 to 20 of 255), and its blue curve lies below
  PROVIA's from input 1536 up (by up to 580; PROVIA's still is 126 of 255 there). Its
  matrix alone would do the opposite on a grey: its rows sum to 1106, 1041 and 1024, so red and green rise and blue
  keeps its level. So the ramp must come out darker in its deep shadows, and lower in blue in its upper half.
  REALA ACE (PROVIA's curves, matrix rows summing to 1024) keeps the grey ramp within 2 levels of PROVIA's, and the
  two PROVIA stills match.
- **Chroma row and luma bands.** RECC's YCbCr page (0xfff87000) holds the 2x2 chroma matrix at +0x238 (m00 low,
  m01 high) and +0x23c (m11 low, m10 high), signed 13-bit Q10, and the luma bands at +0x258 (four edges, a byte
  each) and +0x25c..+0x26c (five words: signed 11-bit correction low, 10-bit gain from bit 16). At COLOR 0 stock's
  scales are unity (0x80 x 0x80 x 0x40 >> 20), so each added-film still's page must hold its own recipe's chroma
  (m00 c0, m01 c2, m10 c3, m11 c1: the base read's order c0, c2, c3, c1 as a row-major 2x2) and bands (edges,
  corrections, gains) word for word, and both PROVIA stills stock's same words. `film_sims_chroma_applied` and `film_sims_luma_applied` count the added films' builds only,
  and `film_sims_chroma_unmatched` (a chroma base read whose task latched nothing) stays 0. On the scene's colour
  bars, the added films' chroma differs from PROVIA's while the two PROVIA stills match.
- **Latch.** A function watch records every call of `film_slot_for_stored` (the slot computation that latches the
  film) and `film_curve_select` during each still, with core and profile. Live view keeps building its own profile
  on other cores while the still's profile is built, so the two builds can interleave: lib/films/xt4 latches per
  profile (latch.c, tests/test_latch.py). The guide checks that each still window holds both profiles' builds, the
  still's on a core of its own, and reports whether a live slot computation fell between a still build's slot
  computation and its curve stage.

The guide leaves the film at PROVIA."""
from io import BytesIO
import json
import struct

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools import firmware_registry, stock_facts
from tools.walkthroughs.fixtures import still_capture_inputs

from emulator.viewer.xt4_212.stock_menu import StockMenu

L = (6240, 4160)
PROVIA, NOSTALGIC, REALA = 0x00, 0x20, 0x21          # picker keys (lib/films/three-film-choice FILM_BODY_FIRST = 0x20)
FIRST_ADDED = NOSTALGIC                                # the added films' keys start here and end the picker
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'                # the Focal rail's tab holding FILM SIMULATION
NAMES = {PROVIA: 'PROVIA', NOSTALGIC: 'NOSTALGIC Neg.', REALA: 'REALA ACE'}
RECIPE_INDEX = {NOSTALGIC: 0, REALA: 1}
RECIPE_SIZE, RECIPE_CHANNELS, RECIPE_POINTS, KNOTS = 244, 3, 54, 31   # struct xt4_film_recipe (film_xt4.h)
RECIPE_BOUNDS, RECIPE_CHROMA, RECIPE_CORRECTIONS, RECIPE_GAINS = 4, 26, 34, 44
RECC = 'xp4-still-recc'                                # the RECC device; its words are keyed by offset from 0xfff82000
TONE_PAGE = 0x4000                                     # 0xfff86000
YCBCR_PAGE = 0x5000                                    # 0xfff87000
SWITCHES, CHROMA, BOUNDS, BANDS = 0x200, (0x238, 0x23c), 0x258, 0x25c
HEADER, CURVES = (0x21c, 0x220), (0x224, 0x264, 0x2a4)
STANDARD = (3, 3, 4, 5, 6, 6, 6, 7, 6, 6)
SLOT_OFFSET = 0x5a                                     # film_slot_for_stored(profile + 0x5a, stored)


def _symbols():
    facts = stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json')
    rows = json.loads(facts.read_text())['facts']['mod_symbols']['value']['symbols']
    return rows['film_slot_for_stored']['address'], rows['film_curve_select']['address']


def _open_picker(menu, films):
    menu.move_to(menu.find_row(lambda child: menu.table_rows(child) == films))
    picker = menu.open_highlighted()
    assert menu.table_rows(picker) == films, hex(menu.table_rows(picker))


def _check_choice(camera, key):
    assert camera.mod_value('film_choice_key') == key, hex(camera.mod_value('film_choice_key'))
    assert camera.mod_value('film_sims_active') == (RECIPE_INDEX[key] + 1 if key in RECIPE_INDEX else 0)


def _choose(camera, guide, key):
    if getattr(camera, 'focalized_ui_menu', None) is not None:
        return _choose_focal(camera, guide, key)
    menu = StockMenu(camera)
    films = camera.mod_address('xpp_stock_film_menu_rows')
    menu.open()
    iq = menu.node()
    _open_picker(menu, films)
    keys = menu.keys()
    with guide.step(f'Choose FILM SIMULATION > {NAMES[key]}'):
        menu.move_to(keys.index(key))
        menu.choose(iq)
        _check_choice(camera, key)
    menu.close()


def _choose_focal(camera, guide, key):
    """FILM SIMULATION > the film with picker key `key` on the Focal page, then back to the shooting screen. The
    added films end the list, so they are looked for from the last choice back, the stock films from the first."""
    from emulator.viewer.xs10_311 import focal_nav as nav
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    count = nav.open_picker(camera, 'FILM SIMULATION').choices
    for index in (range(count - 1, -1, -1) if key >= FIRST_ADDED else range(count)):
        nav.move_choice(camera, index)
        if nav.state(camera).choice_key == key:
            break
    else:
        raise AssertionError(f'the Focal FILM SIMULATION picker lists no key {key:#x}')
    with guide.step(f'Choose FILM SIMULATION > {NAMES[key]}'):
        nav.apply_choice(camera, index)
        _check_choice(camera, key)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)


def _page(camera, page=TONE_PAGE):
    """{offset in the page: word} of one of RECC's parameter pages as the device holds it."""
    state, = json.loads(camera.board.native.device_states(RECC))
    assert 'words' in state, sorted(state)
    return {int(offset) - page: value for offset, value in state['words'].items()
            if page <= int(offset) < page + 0x1000}


def _signed(value, bits):
    return ((value & ((1 << bits) - 1)) ^ (1 << (bits - 1))) - (1 << (bits - 1))


def _ycbcr(words):
    """The YCbCr page's chroma matrix {m00, m01, m10, m11}, band edges and (correction, gain) bands, and switches."""
    m = {'m00': _signed(words.get(CHROMA[0], 0), 13), 'm01': _signed(words.get(CHROMA[0], 0) >> 16, 13),
         'm11': _signed(words.get(CHROMA[1], 0), 13), 'm10': _signed(words.get(CHROMA[1], 0) >> 16, 13)}
    edges = tuple((words.get(BOUNDS, 0) >> 8 * i) & 0xff for i in range(4))
    bands = tuple((_signed(words.get(BANDS + 4 * i, 0), 11), (words.get(BANDS + 4 * i, 0) >> 16) & 0x3ff)
                  for i in range(5))
    return dict(matrix=m, edges=edges, bands=bands, switches=hex(words.get(SWITCHES, 0)),
                words={hex(o): hex(words[o]) for o in (SWITCHES, *CHROMA, BOUNDS, *range(BANDS, BANDS + 20, 4))
                       if o in words})


def _looks(camera, key):
    """The recipe's chroma (c0..c3), band edges, corrections and gains."""
    data = camera.read(camera.mod_address('xt4_film_recipes') + RECIPE_SIZE * RECIPE_INDEX[key], RECIPE_SIZE)
    return dict(chroma=struct.unpack_from('<4h', data, RECIPE_CHROMA), edges=tuple(data[RECIPE_BOUNDS:RECIPE_BOUNDS + 4]),
                corrections=struct.unpack_from('<5h', data, RECIPE_CORRECTIONS),
                gains=struct.unpack_from('<5H', data, RECIPE_GAINS))


def _bars(image):
    """Median (Cb, Cr) of the colour bars (top three quarters, eight bars; white and black included), -128..127."""
    ycc = np.asarray(image.convert('YCbCr'), dtype=np.float64)
    h, w, _ = ycc.shape
    rows = ycc[int(h * 0.2):int(h * 0.6)]
    return np.array([np.median(rows[:, int(w * (n + 0.3) / 8):int(w * (n + 0.7) / 8), 1:].reshape(-1, 2), axis=0)
                     for n in range(8)]) - 128


def _curves(words):
    """The three channels' 31 knots, and the 10 segment nibbles, from the page's words."""
    header = [(words[HEADER[k // 8]] >> 4 * (k % 8)) & 0xf for k in range(10)]
    channels = []
    for base in CURVES:
        knots = []
        for k in range(16):
            word = words[base + 4 * k]
            knots += [word & 0xffff, word >> 16]
        channels.append(tuple(knots[:KNOTS]))
    return tuple(header), channels


def _recipe(camera, key):
    base = camera.mod_address('xt4_film_recipes') + RECIPE_SIZE * RECIPE_INDEX[key]
    data = camera.read(base, RECIPE_SIZE)
    points = [struct.unpack_from(f'<{KNOTS}H', data, RECIPE_POINTS + 2 * KNOTS * n) for n in range(3)]
    return points if data[RECIPE_CHANNELS] else [points[0]] * 3


def _ramp(image):
    """Per-band medians (48 bands across the ramp's middle rows) of R, G, B and luma, 0..255."""
    pixels = np.asarray(image.convert('RGB'), dtype=np.float64)
    h, w, _ = pixels.shape
    rows = pixels[int(h * 0.82):int(h * 0.95), int(w * 0.04):int(w * 0.96)]
    bands = np.array_split(rows, 48, axis=1)
    rgb = np.array([np.median(band.reshape(-1, 3), axis=0) for band in bands])
    luma = rgb @ np.array([0.299, 0.587, 0.114])
    return np.column_stack([rgb, luma])


def _calls(state, slot, curve):
    """(callee, core, instructions, profile) of each watched call, in instruction order."""
    rows = []
    for row in state['states']:
        r0 = row['registers'][0]
        rows.append((row['callee'], row['core'], row['instructions'], r0 - SLOT_OFFSET if row['callee'] == slot else r0))
    return sorted(rows, key=lambda row: row[2])


def _interleaved(calls, slot, curve):
    """Curve stages whose own profile's slot computation is separated from them by another profile's."""
    found = []
    for n, (callee, core, at, profile) in enumerate(calls):
        if callee != curve:
            continue
        last = next((m for m in range(n - 1, -1, -1) if calls[m][0] == slot and calls[m][3] == profile), None)
        if last is None:
            continue
        others = [c for c in calls[last + 1:n] if c[0] == slot and c[3] != profile]
        if others:
            found.append(dict(profile=hex(profile), core=core, slot_at=calls[last][2], curve_at=at,
                              between=[(hex(c[3]), c[1], c[2]) for c in others]))
    return found


def _shoot(camera, guide, text, slot, curve):
    native = camera.board.native
    native.function_watch_begin([slot, curve], quota=1 << 16, state_limit=1 << 16)
    counters = ('film_sims_curve_applied', 'film_sims_chroma_applied', 'film_sims_luma_applied',
                'film_sims_chroma_unmatched')
    before = {name: camera.mod_value(name) for name in counters}
    with guide.step(text):
        photo = camera.take_photo()
        data = camera.card_file(photo['path'])
        assert data, photo['path']
        image = Image.open(BytesIO(data))
        image.load()
        assert image.size == L, (photo['path'], image.size)
    calls = native.function_watch_state()
    native.function_watch_end()
    words = _page(camera)
    assert all(base + 4 * k in words for base in CURVES for k in range(16)) and all(a in words for a in HEADER), \
        f'{text}: the tone page holds no curves ({len(words)} words)'
    return dict(image=image, ramp=_ramp(image), tone=_curves(words), ycbcr=_ycbcr(_page(camera, YCBCR_PAGE)),
                bars=_bars(image), counts={name: camera.mod_value(name) - before[name] for name in counters},
                applied=camera.mod_value('film_sims_curve_applied') - before['film_sims_curve_applied'],
                calls=_calls(calls, slot, curve), dropped=calls['dropped_states'])


@still_capture_inputs
@walkthrough('An added film\'s tone curves, chroma and luma bands reach the still on the X-S10', role='test')
def film_tone_capture(camera, guide):
    camera.prepare_still_capture()
    slot, curve = _symbols()
    _choose(camera, guide, PROVIA)
    _shoot(camera, guide, 'Take a first still (the setup\'s exposure)', slot, curve)
    shots = {}
    for key, label in ((PROVIA, 'PROVIA'), (NOSTALGIC, 'NOSTALGIC'), (REALA, 'REALA'), (PROVIA, 'PROVIA again')):
        _choose(camera, guide, key)
        shots[label] = _shoot(camera, guide, f'Take a still with {NAMES[key]}', slot, curve)
    nostalgic, reala = _recipe(camera, NOSTALGIC), _recipe(camera, REALA)

    with guide.step('Each still programs its film\'s tone curves'):
        for label, shot in shots.items():
            assert shot['tone'][0] == STANDARD, (label, shot['tone'][0])
        assert shots['NOSTALGIC']['tone'][1] == [tuple(p) for p in nostalgic], shots['NOSTALGIC']['tone'][1]
        assert shots['REALA']['tone'][1] == [tuple(p) for p in reala], shots['REALA']['tone'][1]
        assert shots['PROVIA']['tone'][1] == shots['PROVIA again']['tone'][1] == shots['REALA']['tone'][1]
        assert shots['NOSTALGIC']['tone'][1] != shots['PROVIA']['tone'][1]
        applied = {label: shot['applied'] for label, shot in shots.items()}
        print(f'FILM TONE curve builds per still {applied}')
        assert applied['NOSTALGIC'] > 0 and applied['REALA'] > 0, applied
        assert applied['PROVIA again'] == 0, applied

    with guide.step('NOSTALGIC Neg. darkens the ramp\'s shadows and its blue upper half; REALA ACE keeps it'):
        provia, again = shots['PROVIA']['ramp'], shots['PROVIA again']['ramp']
        deltas = {label: np.round(shots[label]['ramp'] - provia, 1) for label in ('NOSTALGIC', 'REALA', 'PROVIA again')}
        print('FILM TONE PROVIA ramp (R, G, B, Y per band):', np.round(provia, 1).tolist())
        for label, delta in deltas.items():
            print(f'FILM TONE {label} - PROVIA (R, G, B, Y per band):', delta.tolist())
        assert np.abs(again - provia).max() <= 1, np.abs(again - provia).max()
        assert np.abs(deltas['REALA'][:, 3]).max() <= 2, deltas['REALA'][:, 3]
        luma = provia[:, 3]
        # PROVIA's curve maps inputs 32..180 to about 4..20 of 255 through the shared stage, and 1536 up to 126 up.
        shadows = (luma > 2) & (luma < 20)
        upper = (provia[:, 2] > 126) & (provia[:, 2] < 235)
        assert shadows.sum() >= 2 and upper.sum() >= 6, (shadows.sum(), upper.sum())
        dark, blue = deltas['NOSTALGIC'][shadows, 3].mean(), deltas['NOSTALGIC'][upper, 2].mean()
        print(f'FILM TONE NOSTALGIC - PROVIA: shadow luma {dark:.2f} over {shadows.sum()} bands, '
              f'upper-half blue {blue:.2f} over {upper.sum()} bands')
        assert dark <= -1, dark
        assert blue <= -2, blue

    with guide.step('Each still programs its film\'s chroma row and luma bands'):
        looks = {label: _looks(camera, key) for label, key in (('NOSTALGIC', NOSTALGIC), ('REALA', REALA))}
        for label, shot in shots.items():
            print(f'FILM LOOK {label} YCbCr page', json.dumps(shot['ycbcr']), 'counts', json.dumps(shot['counts']))
        print('FILM LOOK recipes', json.dumps(looks))
        for label, shot in shots.items():
            assert shot['counts']['film_sims_chroma_unmatched'] == 0, (label, shot['counts'])
        for label, look in looks.items():
            page, counts = shots[label]['ycbcr'], shots[label]['counts']
            c0, c1, c2, c3 = look['chroma']
            m = page['matrix']
            assert (m['m00'], m['m01'], m['m10'], m['m11']) == (c0, c2, c3, c1), (label, m, look)
            assert page['edges'] == look['edges'], (label, page['edges'], look['edges'])
            assert page['bands'] == tuple(zip(look['corrections'], look['gains'])), (label, page['bands'], look)
            assert counts['film_sims_chroma_applied'] > 0 and counts['film_sims_luma_applied'] > 0, (label, counts)
        provia, again = shots['PROVIA'], shots['PROVIA again']
        assert provia['ycbcr']['words'] == again['ycbcr']['words'], (provia['ycbcr'], again['ycbcr'])
        assert again['counts']['film_sims_chroma_applied'] == again['counts']['film_sims_luma_applied'] == 0, \
            again['counts']
        assert provia['ycbcr']['words'] != shots['NOSTALGIC']['ycbcr']['words']

    with guide.step('The added films\' chroma reaches the colour bars; the PROVIA stills match'):
        deltas = {label: np.round(shots[label]['bars'] - shots['PROVIA']['bars'], 1)
                  for label in ('NOSTALGIC', 'REALA', 'PROVIA again')}
        print('FILM LOOK PROVIA bars (Cb, Cr):', np.round(shots['PROVIA']['bars'], 1).tolist())
        for label, delta in deltas.items():
            print(f'FILM LOOK {label} - PROVIA bars (Cb, Cr):', delta.tolist())
        assert np.abs(deltas['PROVIA again']).max() <= 1, deltas['PROVIA again']
        assert np.abs(deltas['NOSTALGIC']).max() >= 3 and np.abs(deltas['REALA']).max() >= 3, deltas

    with guide.step('Live view builds its own profile on other cores during each still'):
        report = {}
        for label, shot in shots.items():
            calls = shot['calls']
            profiles = {}
            for callee, core, _, profile in calls:
                profiles.setdefault(profile, set()).add((callee, core))
            report[label] = dict(calls=len(calls), dropped=shot['dropped'],
                                 profiles={hex(p): sorted((hex(c), k) for c, k in v) for p, v in profiles.items()},
                                 interleaved=_interleaved(calls, slot, curve))
            assert shot['dropped'] == 0, (label, shot['dropped'])
            # The still's profile is built for the still; live view's again and again around it.
            built = {p: sum(1 for c in calls if c[0] == slot and c[3] == p) for p in profiles}
            assert len(profiles) == 2 and 1 <= min(built.values()) < max(built.values()), (label, report[label])
            still = min(built, key=built.get)
            live = max(built, key=built.get)
            assert {core for _, core in profiles[still]}.isdisjoint({core for _, core in profiles[live]}), report[label]
            assert any(c[0] == curve and c[3] == still for c in calls), (label, 'no curve stage for the still')
        print('FILM TONE latch', json.dumps(report, default=str))
    _choose(camera, guide, PROVIA)
