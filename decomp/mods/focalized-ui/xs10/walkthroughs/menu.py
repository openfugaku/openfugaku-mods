"""X-S10 3.11 in the Focal menu, driven by the X-S10's focus lever, MENU/OK and DISP/BACK.

- SET UP > FUJIMOD SET-UP: MENU STYLE (STOCK alone) and HIDE FEATURES (every feature HIDE and SHOW; FOCALIZED UI is
  not one of them). After each choice the hidden set every feature's gate reads (lib/features) holds that feature's
  key or not, and no other key changed. The X-E4's guide (focalized-ui/xe4/walkthroughs) with the X-T3's HIDE
  FEATURES check.
- I.Q. > FILM SIMULATION, a live picker (the table kind FOCAL_XP4_MENU_LIVE_PICKER_KIND): moving the focus applies
  the film before OK, BACK keeps it, and every film applies (by index: the ACROS and monochrome films are
  captioned by icons only). The card shows every film (HIDE FILMS hides MONOCHROME and SEPIA until a set is
  saved). After each film the settings store holds what stock's own FILM SIMULATION screen leaves there for that
  film (STOCK_FILMS, a record of the stock screens, not of this code's mapping), and no other byte of the store
  changed. The films film-sims adds (NOSTALGIC Neg., REALA ACE, Neutral, Positive Film) are no stock films: they stand on
  PROVIA (lib/films/picker/xpp/choice.c), so the store holds PROVIA's byte, lib/films' chosen key holds the film and the
  processing latch names it, as the X-T4's film-sims guide checks.
- I.Q. > COLOR CHROME EFFECT and COLOR CHROME FX BLUE, and SHOOTING SETTING > FILTER SETTING at the FILTER dial
  position: live pickers too, where BACK puts back the choice the picker opened on (FOCAL_XT3_MENU_LIVE_BACK_RESTORES)
  and OK keeps the focused one.
- The same picker lists every ACROS and MONOCHROME filter as a film of its own, where stock's list has one row a
  group, which takes the filter the group remembers. Stock changes a remembered filter only inside the group's own
  list (STOCK_FILTER_BYTES), so the focus only passing the filters leaves both groups what they remembered: while
  the focus is on a filter its group holds it (stock's applier stores a filter no other way), and the group takes
  its own back when the focus goes on to a film outside it. A filter chosen with OK stays with its group, as after
  stock's own filter list. The guide does not say which film BACK leaves in use: after BACK on a film of no group
  both groups remember what they did when the picker opened, whichever it is.
- SHOOTING SETTING > ISO, a page picker (FOCAL_XP4_PROPERTY_ISO_AUTO): in M the list offers AUTO1 to AUTO3
  and no plain AUTO, as stock's does; each AUTO profile is held once chosen (stock stores it as another code of its
  ISO table, which the list reads back as stock's list does), opens its page of settings (ISO AUTO SETTING) and
  BACK returns to the list; a fixed sensitivity opens none.
- I.Q. > WHITE BALANCE in M: MENU/OK hands the row to stock's own list (FOCAL_XT3_MENU_WB_PROPERTY), where MENU/OK
  on a mode opens stock's WB SHIFT.
The bytes the live picker guides expect are what stock's own lists stored for the same keys (stock boot, no mods,
the same emulator, 2026-12-22; stock's live settings bank read before and after each key). Stock's lists apply
the row under the cursor. FILM SIMULATION, RIGHT, DOWN: +0x2e9 1 to 4, and DISP/BACK kept 4. WHITE BALANCE,
RIGHT, DOWN: +0x289 0 to 2, DISP/BACK kept 2. COLOR CHROME EFFECT, RIGHT, UP: +0x308 0 to 1, DISP/BACK put 0
back, MENU/OK kept 1. COLOR CHROME FX BLUE: the same at +0x309. FILTER SETTING, RIGHT, DOWN: +0x287 2 to 3,
DISP/BACK put 2 back, MENU/OK kept 3. At AUTO stock's cursor skips WHITE BALANCE and the two colour chrome rows.
- I.Q. > MONOCHROMATIC COLOR in M with ACROS: the row reads its two values as stock's row writes them, each set
  right in three places after its caption. Stock (stock boots, no mods, the same emulator, 2026-12-23; +0x2f8 warm
  to cool and +0x2fa magenta to green, 18 for 0 and one less for each step up): "WC  0 MG  0" as found,
  "WC +1 MG +1" with 17 and 17, "WC+12 MG-10" with 6 and 28. MENU/OK hands the row to stock's own grid, where UP
  and DOWN store the warm to cool value and LEFT and RIGHT the other at once and MENU/OK keeps both. The Focal
  row showed no value.
- AF/MF SETTING > AF-C CUSTOM SETTINGS in M (setting 0x4c5, one of FOCAL_XT3_MENU_STOCK_LISTS): MENU/OK hands the
  row to stock's own screen, which names each set (SET 1 MULTI PURPOSE to SET 6 CUSTOM) and shows its picture and
  three values. Stock (stock boots, no mods, the same emulator, 2026-12-23): the screen opens on the set in use;
  the set under the cursor is stored at once (+0x42d, 0 for SET 1); DISP/BACK puts the opening set back and
  MENU/OK keeps the set under the cursor, both returning to stock's AF/MF SETTING tab with the cursor on the row.
  The Focal page listed six rows captioned 1 to 6; MENU/OK on one stored the set and then left for stock's menu.
- SET UP > BUTTON/DIAL SETTING > EDIT/SAVE QUICK MENU in M, the still row and the movie row (settings 0x36d and
  0x36e, two of FOCAL_XT3_MENU_ROW_CHOICE_LISTS): the list of 16, 12, 8 and 4 SLOTS. Stock (the same stock
  boots): the list opens with the cursor on the count in use (+0x25b still, +0x25c movie; 0 is 16 SLOTS) and,
  once the cursor leaves it, marks that row with a short gray bar; the count under the cursor is stored at once
  and DISP/BACK puts the opening count back; MENU/OK or RIGHT opens the Q menu editor of the count under the
  cursor and keeps it. The Focal page opened on 16 SLOTS and marked nothing. It stores nothing before MENU/OK,
  which hands the row to stock's editor.
- SET UP > BUTTON/DIAL SETTING > FOCUS LEVER SETTING in M (setting 0x607): a page of two settings, PUSH and TILT,
  each a list of its own. Stock's row shows no value (the same stock boots, and stock's row-value reader: no value
  while the row a list holds opens a table of its own, FOCAL_XT3_MENU_HELD_PAGE_VALUES naming the settings it
  excepts). The Focal page drew PUSH there, the row word of the row the page's cursor was last on. The two
  EDIT/SAVE QUICK MENU rows below it keep their slot counts, as stock's.
- I.Q. > GRAIN EFFECT in M: a page of two lists, whose names and values the guide compares with stock's own page
  (stock boots of the same emulator, 2026-12-28): two columns headed ROUGHNESS and SIZE, STRONG, WEAK and OFF under
  the one, LARGE and SMALL under the other; LEFT and RIGHT change the column, MENU/OK sets and DISP/BACK puts both
  values back. The values are stored at +0x30a (0 STRONG, 1 WEAK, 2 OFF) and +0x30b (0 SMALL, 1 LARGE). Stock's I.Q.
  row reads OFF with ROUGHNESS OFF and otherwise shows a badge of the two values, WEAK over SMALL for 1 and 0: the
  icons STOCK_GRAIN_BADGES, by the ids stock's row asked its artwork for. The Focal page showed the two values with
  no names, and the row showed nothing.
- Every row of every tab has a name. MY MENU is not walked: its rows are the photographer's own.
Each guide ends on the setting it started on."""

import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511.focal_nav import clean
from emulator.viewer.xt3_511.static_symbols import local_symbols

from . import _handoff as handoff

SET_UP = 'SET UP'
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
SHOOTING = 'SHOOTING SETTING'
ISO = 'ISO'  # the X-S10's ISO AUTO SETTING row: AUTO1 to AUTO3, each opening its page
# The mode dial boots at AUTO, where stock locks shooting settings; M is the catalog position the X-S10 still setup
# uses (firmware/x-s10/3.11/walkthrough.json observation.still_setup).
MODE_DIAL = 'M'
FOCALIZED_UI = 'FOCALIZED UI'
PROVIA = 0  # its picker key
# lib/films/three-film-choice FILM_BODY_FIRST: the keys of the films film-sims adds, in FILM_BODY_NAMES order, after the
# stock films' keys.
FIRST_ADDED_FILM = 0x20
# The guides' SD card holds no film files, so the only card film is the built-in LEICA X (key 0x24, after the four
# added films). It stands on PROVIA in stock's records, as the added films do (card-films/xs10/walkthroughs/menu.py).
FIRST_CARD_FILM, CARD_IN_USE = 0x24, 0xff
# What stock's own FILM SIMULATION screens leave in the settings store, by the picker key of the film: a record of
# the X-S10 3.11 booted without Fujimod (strict emulator, mode dial AUTO, 2026-12-22). I.Q. > FILM SIMULATION was
# walked with the focus lever, one film a step, and into the ACROS and MONOCHROME filter lists; the whole of settings
# bank 0 (the target's audit.persistent.settings_bank0) was read before and after every key. Each move changed the
# film byte at STOCK_FILM_BYTE to the value below, and a filter row also wrote the same value to its group's
# remembered-filter byte (STOCK_FILTER_BYTES); MENU/OK changed nothing. The expectations are these screen values,
# never a value this code's own mapping gives; test_menu.py says they agree with the image's setting-code table.
STOCK_FILM_BYTE = 0x2eb
STOCK_FILMS = {
    0x17: 0,                                 # AUTO
    0x00: 1, 0x03: 4, 0x01: 2,               # PROVIA, Velvia, ASTIA
    0x0e: 15, 0x0d: 14, 0x0c: 13,            # CLASSIC CHROME, PRO Neg. Hi, PRO Neg. Std
    0x0f: 16, 0x10: 17, 0x11: 18,            # CLASSIC Neg., ETERNA, ETERNA BLEACH BYPASS
    0x13: 20, 0x15: 22, 0x14: 21, 0x16: 23,  # ACROS, +Ye, +R, +G FILTER
    0x08: 9, 0x0a: 11, 0x09: 10, 0x0b: 12,   # MONOCHROME, +Ye, +R, +G FILTER
    0x05: 6,                                 # SEPIA
}
STOCK_FILTER_BYTES = {0x2ee: (0x13, 0x15, 0x14, 0x16), 0x2f1: (0x08, 0x0a, 0x09, 0x0b)}  # ACROS, MONOCHROME
# Bytes of the bank stock itself rewrites while its menu is in use, no film setting: on the same stock boot, opening
# stock's own menu to the I.Q. page changed +0x7a7c (232 to 203), +0x7a7d (3 to 4) and +0x7a7f (32 to 0) once, before
# any film key; no later key of the film lists changed them. What they hold is not known.
STOCK_MENU_BYTES = frozenset({0x7a7c, 0x7a7d, 0x7a7f})
# Picker keys the filter guide names: each group's film with no filter (the first row of its filter list), two
# ACROS filters, and the first film after the groups.
ACROS, ACROS_YE, ACROS_R, MONOCHROME, SEPIA = 0x13, 0x15, 0x14, 0x08, 0x05
# HIDE FILMS with nothing hidden, so the picker lists MONOCHROME and SEPIA too.
EVERY_FILM = {'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}'}


def _film_reads(key):
    """What the camera holds once the film with picker key `key` applied: (the store's film byte, lib/films' chosen
    key, film-sims' latched film: 1 + its index for an added film, 0 for a stock film, CARD_IN_USE for a card film)."""
    if key >= FIRST_CARD_FILM:
        assert key == FIRST_CARD_FILM, hex(key)
        return STOCK_FILMS[PROVIA], key, CARD_IN_USE
    if key >= FIRST_ADDED_FILM:
        return STOCK_FILMS[PROVIA], key, key - FIRST_ADDED_FILM + 1
    return STOCK_FILMS[key], 0, 0


def _settings(camera, offset=0, size=None):
    """Bytes of settings bank 0, the whole bank by default."""
    bank = camera.target['audit']['persistent']['settings_bank0']
    return camera.read(int(bank['address'], 16) + offset, int(bank['size'], 16) - offset if size is None else size)


def _film_held(camera):
    return (_settings(camera, STOCK_FILM_BYTE, 1)[0], nav.mod_int(camera, 'film_choice_key'),
            nav.mod_int(camera, 'film_sims_active'))


def _filter_byte(key):
    """The store offset of the remembered filter stock's filter list also writes for picker key `key`, or None."""
    return next((offset for offset, keys in STOCK_FILTER_BYTES.items() if key in keys), None)
# Stock's live settings bank: the bytes stock's own lists changed (stock boot, no mods, emulator, 2026-12-22).
BANK = 0x01b60504
COLOR_CHROME_EFFECT, COLOR_CHROME_FX_BLUE, FILTER = BANK + 0x308, BANK + 0x309, BANK + 0x287
WHITE_BALANCE = BANK + 0x289
UI_SETP_WB, UI_SETP_WB_TUNING = 0x3c5, 0x475  # the settings of stock's WHITE BALANCE list and its WB SHIFT screen


def _remembered(camera):
    """{store offset: the filter the group remembers} of the ACROS and MONOCHROME groups."""
    return {offset: _settings(camera, offset, 1)[0] for offset in STOCK_FILTER_BYTES}


def _focus_film(camera, direction, key, groups):
    """Move the focus of the open FILM SIMULATION picker one film a press, `direction` being 'down' or 'up',
    until it is on the film with picker key `key`. After every press the camera holds the focused film as stock's
    screen stores it, a focused filter's group remembers that filter, and every other group remembers what
    `groups` ({store offset: byte}) says it did before the focus came."""
    for _ in range(nav.state(camera).choices):
        before = nav.state(camera)
        if before.choice_key == key:
            return
        camera.press(direction, until=lambda: nav.state(camera).choice != before.choice,
                     description='the next film')
        # The live picker names the applied choice once stock took it, or counts a refusal.
        camera.wait_until(lambda: nav.state(camera).picker_current == nav.state(camera).choice
                          or nav.state(camera).apply_refused != before.apply_refused, 'the focused film to apply')
        focused = nav.state(camera).choice_key
        assert nav.state(camera).apply_refused == before.apply_refused, (hex(focused), nav.state(camera).apply_refused)
        camera.wait_until(lambda: _film_held(camera) == _film_reads(focused), f'the camera to hold film {focused:#x}')
        expected = dict(groups)
        if _filter_byte(focused) is not None:
            expected[_filter_byte(focused)] = STOCK_FILMS[focused]
        assert _remembered(camera) == expected, (hex(focused), _remembered(camera), expected)
    raise AssertionError(f'the FILM SIMULATION picker lists no film {key:#x} {direction} from where it opened')


def _fujimod_set_up(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')


@walkthrough('Choose MENU STYLE on the X-S10', role='test')
def menu_style(camera, guide):
    _fujimod_set_up(camera)
    style = lambda: nav.local_int(camera, 'xt3_style')
    assert dict(nav.window(camera))['MENU STYLE'] == 'STOCK' and style() == 0, (nav.window(camera), style())
    # X100VI needs the X-T3's menu tree (xt3_tree_none.c Focalized_xt3StyleCount).
    opened = nav.open_picker(camera, 'MENU STYLE')
    assert opened.choices == 1 and nav.choice_label(camera) == 'STOCK', (opened.choices, nav.choice_label(camera))
    with guide.step('Choose MENU STYLE > STOCK'):
        camera.press('menu_ok', until=lambda: not nav.state(camera).picker, description='MENU STYLE STOCK')
    assert dict(nav.window(camera))['MENU STYLE'] == 'STOCK' and style() == 0
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    nav.close_page(camera)


def _hidden_features(camera):
    """(every feature key in row order, the hidden ones) of lib/features' set: what fm_feature_hidden answers from."""
    words = local_symbols(camera.inventory.build / 'mods.elf',
                          {('features.c', name) for name in ('keys', 'bits', 'count')})
    read = lambda name: struct.unpack(f'<{words["features.c", name][1] // 4}I',
                                      camera.read(*words['features.c', name]))
    keys, bits, count = read('keys'), read('bits'), read('count')[0]
    return keys[:count], {key for n, key in enumerate(keys[:count]) if bits[n // 32] >> (n % 32) & 1}


@walkthrough('Hide and show every feature in HIDE FEATURES on the X-S10', role='test')
def hide_features(camera, guide):
    _fujimod_set_up(camera)
    nav.enter_group(camera, 'HIDE FEATURES')
    features = nav.row_labels(camera)
    # FOCALIZED UI is no HIDE FEATURES row on X-Processor 4 bodies: the page lives only in this menu and the stock
    # menu has no FujiMod row, so hiding it would lock the page out (the X-T3 guide asserts the same).
    assert FOCALIZED_UI not in features and features, features
    keys, shown = _hidden_features(camera)
    assert len(keys) == len(features), (keys, features)
    count = lambda: nav.mod_int(camera, 'fm_features_hidden_count')
    for feature, key in zip(features, keys):
        assert key not in shown, (feature, key, shown)
        nav.goto_row(camera, feature)
        assert dict(nav.window(camera))[feature] == 'SHOW', (feature, nav.window(camera))
        for index, choice, hidden in ((1, 'HIDE', shown | {key}), (0, 'SHOW', shown)):
            nav.open_picker(camera, feature)
            item = nav.picker_item(camera)
            assert item == f'fm_feature_row_{key}', (feature, key, item)
            nav.move_choice(camera, index)
            assert nav.choice_label(camera) == choice, (feature, nav.choice_label(camera))
            with guide.step(f'Choose HIDE FEATURES > {feature} > {choice}'):
                nav.apply_choice(camera, index)

            def applied(camera, guide, feature=feature, choice=choice, hidden=hidden):
                with guide.step(f'View HIDE FEATURES > {feature} > {choice}'):
                    assert dict(nav.window(camera))[feature] == choice, (feature, nav.window(camera))
                    assert _hidden_features(camera)[1] == hidden, (feature, choice, _hidden_features(camera))
                    assert count() == len(hidden), (feature, count())
            camera.verify_option(item, index, applied)
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


def _tab(camera, title):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, title))


def _close(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Choose every FILM SIMULATION in its live picker on the X-S10', role='test')
@card_files(EVERY_FILM)
def film_simulation(camera, guide):
    # At the boot position AUTO every film applies; in M stock refuses the AUTO film.
    _tab(camera, IMAGE_QUALITY)
    original = dict(nav.window(camera)).get('FILM SIMULATION') or nav.row_values(camera, ['FILM SIMULATION'])[
        'FILM SIMULATION']
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    start, count, value = opened.picker_current, opened.choices, opened.value
    assert count >= 2, count
    # Live: the focus move applies the next film while the picker is still open.
    nav.move_choice(camera, (start + 1) % count)
    camera.wait_until(lambda: nav.state(camera).apply_count == opened.apply_count + 1,
                      'the live picker to apply the focused film')
    live = nav.state(camera)
    moved = nav.choice_label(camera)
    with guide.step(f'Move FILM SIMULATION to {moved}'):
        pass
    assert live.picker == 1 and live.picker_current == (start + 1) % count, (live.picker, live.picker_current)
    # BACK closes the picker and keeps the film it applied.
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    nav.wait_row_shows(camera, 'FILM SIMULATION', moved)
    with guide.step(f'BACK keeps FILM SIMULATION {moved}'):
        pass
    # BACK re-reads the live setting: the stock film is no longer the one the picker opened on.
    assert nav.state(camera).value != value, (nav.state(camera).value, value)
    # Every film by its index: the ACROS and monochrome films are captioned by icons only. The film the picker
    # opened on is applied last, so the camera ends as it began.
    keys = {}
    for index in [i for i in range(count) if i != start] + [start]:
        before = _settings(camera)
        nav.open_picker(camera, 'FILM SIMULATION')
        nav.move_choice(camera, index)
        key = keys[index] = nav.state(camera).choice_key
        caption = nav.choice_label(camera) or f'film {index + 1}'
        with guide.step(f'Choose FILM SIMULATION > {caption}'):
            nav.apply_choice(camera, index)
        camera.wait_until(lambda key=key: _film_held(camera) == _film_reads(key), f'the camera to hold {caption}')
        # The store differs from before this film only in the bytes stock's film screens write for it: the film
        # byte, and for a filter its own group's remembered byte, which holds the filter as stock's filter list
        # leaves it. A group the focus left on its way keeps what it remembered (film_filter_memory).
        after = _settings(camera)
        changed = {offset: (before[offset], after[offset]) for offset in range(len(after))
                   if after[offset] != before[offset]}
        assert set(changed) <= {STOCK_FILM_BYTE, _filter_byte(key)}, (
            caption, hex(key), {hex(offset): values for offset, values in changed.items()})
        if _filter_byte(key) is not None:
            assert after[_filter_byte(key)] == STOCK_FILMS[key], (caption, hex(key), after[_filter_byte(key)])
    # Every stock film and every added film was one of the choices.
    assert len(set(keys.values())) == count, keys
    assert {key for key in keys.values() if key < FIRST_ADDED_FILM} == set(STOCK_FILMS), sorted(keys.values())
    assert any(key >= FIRST_ADDED_FILM for key in keys.values()), sorted(keys.values())
    assert nav.open_picker(camera, 'FILM SIMULATION').picker_current == start
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    nav.wait_row_shows(camera, 'FILM SIMULATION', original)
    assert nav.state(camera).value == value, (nav.state(camera).value, value)
    assert camera.focal_health().error == 0
    _close(camera)


@walkthrough('Pass the ACROS and MONOCHROME filters in FILM SIMULATION on the X-S10', role='test')
@card_files(EVERY_FILM)
def film_filter_memory(camera, guide):
    _tab(camera, IMAGE_QUALITY)
    original = dict(nav.window(camera)).get('FILM SIMULATION') or nav.row_values(camera, ['FILM SIMULATION'])[
        'FILM SIMULATION']
    store = _settings(camera)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    start, value = opened.choice_key, opened.value
    held = _remembered(camera)
    # A camera on which no filter was ever chosen remembers each group's film with no filter: on the stock boot
    # the ACROS row gave the film byte 20 and the MONOCHROME row 9 (STOCK_FILMS).
    assert held == {0x2ee: STOCK_FILMS[ACROS], 0x2f1: STOCK_FILMS[MONOCHROME]}, held
    assert _filter_byte(start) is None and _filter_byte(SEPIA) is None, hex(start)

    def close(key, caption):
        camera.press(key, until=lambda: nav.state(camera).picker == 0, description=caption)

    def changed():
        # The bank against the one before the picker first opened, less the bytes stock's menu rewrites itself.
        after = _settings(camera)
        return {hex(offset): (store[offset], after[offset]) for offset in range(len(after))
                if after[offset] != store[offset] and offset not in STOCK_MENU_BYTES}

    # Down the list over all eight filters to the film after them. The focus leaves each group on its +G FILTER.
    with guide.step('Move FILM SIMULATION down past every ACROS and MONOCHROME filter to SEPIA'):
        _focus_film(camera, 'down', SEPIA, held)
    with guide.step('BACK from SEPIA: both groups remember the filter they did'):
        close('back', 'BACK out of the picker')
    assert _remembered(camera) == held, _remembered(camera)
    assert set(changed()) <= {hex(STOCK_FILM_BYTE)}, changed()
    # OK on a filter chooses it: its group remembers it, as after stock's own ACROS filter list.
    nav.open_picker(camera, 'FILM SIMULATION')
    _focus_film(camera, 'up', ACROS_R, held)
    with guide.step('Choose FILM SIMULATION > ACROS+R FILTER'):
        close('menu_ok', 'ACROS+R FILTER chosen')
    chosen = {**held, _filter_byte(ACROS_R): STOCK_FILMS[ACROS_R]}
    assert _remembered(camera) == chosen and _film_held(camera) == _film_reads(ACROS_R), (
        _remembered(camera), _film_held(camera))
    assert set(changed()) <= {hex(STOCK_FILM_BYTE), hex(_filter_byte(ACROS_R))}, changed()
    # The camera ends as it began: ACROS with no filter chosen, then the film the picker first opened on.
    nav.open_picker(camera, 'FILM SIMULATION')
    _focus_film(camera, 'up', ACROS, chosen)
    with guide.step('Choose FILM SIMULATION > ACROS'):
        close('menu_ok', 'ACROS chosen')
    assert _remembered(camera) == held, _remembered(camera)
    nav.open_picker(camera, 'FILM SIMULATION')
    _focus_film(camera, 'up', start, held)
    close('menu_ok', 'the first film chosen')
    nav.wait_row_shows(camera, 'FILM SIMULATION', original)
    assert nav.state(camera).value == value, (nav.state(camera).value, value)
    assert not changed(), changed()
    assert camera.focal_health().error == 0
    _close(camera)


@walkthrough('Choose every ISO AUTO profile on the X-S10', role='test')
def iso_auto(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, SHOOTING)
    opened = nav.open_picker(camera, ISO)
    start, depth, count = opened.picker_current, opened.depth, opened.choices
    labels = [clean(text) for text in nav.picker_choices(camera)]  # a fixed sensitivity is drawn in glyphs only
    captions = [label or f'value {index + 1}' for index, label in enumerate(labels)]
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    held = nav.focused(camera)
    # Stock stores an AUTO profile as a code of its ISO table that names no row (AUTO3 in M is 7); the list and the
    # row read the profile back as stock's own list does. In M stock's list has no plain AUTO, only AUTO1 to AUTO3.
    assert start < count and held == (ISO, labels[start]), (start, count, held, captions)
    assert 'AUTO' not in captions and [c for c in captions if c.startswith('AUTO')] == ['AUTO1', 'AUTO2', 'AUTO3'], captions

    def choose(index):
        """Choose value `index`; the rows of the page it opens (BACK returns to the list), or None."""
        nav.open_picker(camera, ISO)
        nav.move_choice(camera, index)
        key = nav.state(camera).choice_key
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description=f'{captions[index]} chosen')
        if nav.state(camera).depth != depth + 2:
            # A fixed sensitivity is stored as its own row key.
            camera.wait_until(lambda: nav.state(camera).value == key and nav.focused(camera) == (ISO, labels[index]),
                              f'ISO to read {captions[index]}')
            with guide.step(f'Choose SHOOTING SETTING > ISO > {captions[index]}: no page'):
                pass
            return None
        rows = nav.window(camera)
        with guide.step(f'Choose SHOOTING SETTING > ISO > {captions[index]}: its page opens'):
            pass
        assert rows and all(name for name, _ in rows) and camera.page_kind() == 'rows', (rows, camera.page_kind())
        # BACK returns over the picker's level to the list, with ISO focused and the chosen profile held.
        camera.press('back', until=lambda: nav.state(camera).depth == depth, description='BACK to the list')
        assert nav.focused(camera) == (ISO, labels[index]), (nav.focused(camera), captions[index])
        return [name for name, _ in rows]

    # Every AUTO profile opens its page; a fixed sensitivity (the first value) opens none. The held value goes last.
    pages = {}
    for index in [0] + [i for i, c in enumerate(captions) if c.startswith('AUTO')]:
        if index == start:
            continue
        rows = choose(index)
        assert (rows is not None) == captions[index].startswith('AUTO'), (captions[index], rows)
        if rows is not None:
            pages[captions[index]] = rows
    rows = choose(start)
    if rows is not None:
        pages[captions[start]] = rows
    assert sorted(pages) == ['AUTO1', 'AUTO2', 'AUTO3'], pages
    assert nav.state(camera).value == opened.value, (nav.state(camera).value, opened.value)
    assert camera.focal_health().error == 0
    _close(camera)


def _back_restores(camera, guide, label, address, step, stock):
    """The live picker of `label`: one focus move applies the next choice, BACK puts the first back, OK keeps the
    moved one. `stock` is the byte stock's own list held before and after the same move."""
    byte = lambda: camera.read(address, 1)[0]
    opened = nav.open_picker(camera, label)
    start, count = opened.picker_current, opened.choices
    assert byte() == stock[0], (label, byte(), stock)
    other = (start + step) % count
    nav.move_choice(camera, other)
    camera.wait_until(lambda: nav.state(camera).apply_count == opened.apply_count + 1,
                      'the live picker to apply the focused choice')
    caption = nav.choice_label(camera) or f'choice {other + 1}'
    with guide.step(f'Move {label} to {caption}'):
        pass
    assert byte() == stock[1], (label, byte(), stock)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    camera.wait_until(lambda: byte() == stock[0], f'{label} as it was before the picker')
    with guide.step(f'BACK puts {label} back'):
        pass
    assert nav.open_picker(camera, label).picker_current == start
    with guide.step(f'Choose {label} > {caption}'):
        nav.apply_choice(camera, other)
    camera.wait_until(lambda: byte() == stock[1], f'{label} to hold {caption}')
    # The guide ends on the setting it started on.
    nav.open_picker(camera, label)
    nav.apply_choice(camera, start)
    camera.wait_until(lambda: byte() == stock[0], f'{label} as it was')
    assert camera.focal_health().error == 0


@walkthrough('Back out of the colour chrome and filter live pickers on the X-S10', role='test')
def live_picker_back(camera, guide):
    # At AUTO stock locks the colour chrome rows; M is the still setup position.
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, IMAGE_QUALITY)
    # OFF is the last choice of both lists: stock's UP from it is WEAK.
    _back_restores(camera, guide, 'COLOR CHROME EFFECT', COLOR_CHROME_EFFECT, -1, (0, 1))
    _back_restores(camera, guide, 'COLOR CHROME FX BLUE', COLOR_CHROME_FX_BLUE, -1, (0, 1))
    _close(camera)
    camera.set_mode_dial('FILTER')
    _tab(camera, SHOOTING)
    _back_restores(camera, guide, 'FILTER SETTING', FILTER, 1, (2, 3))
    _close(camera)


def _stock_setting(camera):
    """The setting of stock's open menu table (header: u16 index, u8 kind, u8 flags, u16 property), or None."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else None


@walkthrough("Open stock's WHITE BALANCE list from the Focal menu on the X-S10", role='test')
def white_balance(camera, guide):
    # At AUTO stock locks WHITE BALANCE (its own cursor skips the row) and the page dims it.
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, IMAGE_QUALITY)
    nav.goto_row(camera, 'WHITE BALANCE')
    with guide.step('Choose I.Q. > WHITE BALANCE'):
        pass
    held = camera.read(WHITE_BALANCE, 1)[0]
    stock_list = lambda: not nav.page_open(camera) and camera.menu_open() and _stock_setting(camera) == UI_SETP_WB
    handoff.press_ok(camera, stock_list, "stock's WHITE BALANCE list")
    with guide.step("MENU/OK opens stock's WHITE BALANCE list"):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    # Stock's own keys from here: MENU/OK on the mode opens WB SHIFT, MENU/OK there sets the shift it shows.
    camera.press('menu_ok', until=lambda: _stock_setting(camera) == UI_SETP_WB_TUNING, description="stock's WB SHIFT")
    with guide.step('MENU/OK on the mode opens WB SHIFT'):
        pass
    camera.press('menu_ok', until=lambda: _stock_setting(camera) not in (UI_SETP_WB, UI_SETP_WB_TUNING),
                 description="stock's menu page after WB SHIFT")
    handoff.leave_stock(camera)
    with guide.step('MENU/OK keeps the shift; DISP/BACK leaves the menu'):
        pass
    assert camera.read(WHITE_BALANCE, 1)[0] == held, (held, camera.read(WHITE_BALANCE, 1)[0])
    assert camera.focal_health().error == 0, camera.focal_health()


# MONOCHROMATIC COLOR at M: the film in use, the warm to cool value and the magenta to green value in the bank
# (18 is 0, one less a step up), and the setting of stock's own grid.
FILM_M, MONO_WC, MONO_MG = BANK + 0x2e9, BANK + 0x2f8, BANK + 0x2fa
UI_SETP_MONO_COLOR = 0x458
BANK_BYTES = 0x95f8
# Bytes of the bank that move with no key pressed, and the ones stock rewrites when its own menu opens or closes
# (seen on stock boots of this emulator): no settings.
BANK_NOISE = frozenset((0x1c, 0x3c, 0x40, 0xac, 0xbc, 0xc0, 0x400, 0x7a7c, 0x7a7d, 0x7a7f, 0x8c30, 0x8dab))


def _film_to(camera, direction, key):
    """Take the film with picker key `key` in FILM SIMULATION's live picker, `direction` from the film in use,
    and leave the picker with BACK, which keeps it."""
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    for _ in range(opened.choices):
        before = nav.state(camera)
        if before.choice_key == key:
            break
        camera.press(direction, until=lambda: nav.state(camera).choice != before.choice, description='the next film')
        camera.wait_until(lambda: nav.state(camera).picker_current == nav.state(camera).choice,
                          'the focused film to apply')
    else:
        raise AssertionError(f'no film {key:#x} {direction} from the film in use')
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')


@walkthrough('The MONOCHROMATIC COLOR row reads the two values of stock\'s grid on the X-S10', role='test')
def monochromatic_color(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, IMAGE_QUALITY)
    start = bytes(camera.read(BANK, BANK_BYTES))
    film = camera.read(FILM_M, 1)[0]
    assert (camera.read(MONO_WC, 1)[0], camera.read(MONO_MG, 1)[0]) == (18, 18)

    def changed():
        after = bytes(camera.read(BANK, BANK_BYTES))
        return {hex(at): (start[at], after[at]) for at in range(BANK_BYTES)
                if start[at] != after[at] and at not in BANK_NOISE}

    def row_reads(text):
        nav.goto_row(camera, 'MONOCHROMATIC COLOR')
        nav.wait_row_shows(camera, 'MONOCHROMATIC COLOR', text)

    def grid(keys):
        """MENU/OK on the row opens stock's grid; each (key, byte, value) there stores at once; MENU/OK keeps the
        values, and the Focal page is opened on the row again."""
        nav.goto_row(camera, 'MONOCHROMATIC COLOR')
        stock_grid = lambda: (not nav.page_open(camera) and camera.menu_open()
                              and _stock_setting(camera) == UI_SETP_MONO_COLOR)
        handoff.press_ok(camera, stock_grid, "stock's MONOCHROMATIC COLOR grid")
        for key, byte, value in keys:
            camera.press(key, until=lambda: camera.read(byte, 1)[0] == value, description=f'{key} to store {value}')
        camera.press('menu_ok', until=lambda: not stock_grid(), description='MENU/OK to keep the values')
        handoff.leave_stock(camera)
        _tab(camera, IMAGE_QUALITY)

    _film_to(camera, 'down', ACROS)
    with guide.step('MONOCHROMATIC COLOR with ACROS'):
        row_reads('WC  0 MG  0')
    grid([('up', MONO_WC, 17), ('right', MONO_MG, 17)])
    with guide.step('One step warmer and one step greener'):
        row_reads('WC +1 MG +1')
    grid([('up', MONO_WC, wc) for wc in range(16, 5, -1)] + [('left', MONO_MG, mg) for mg in range(18, 29)])
    with guide.step('Twelve steps warmer, ten steps towards magenta'):
        row_reads('WC+12 MG-10')
    assert changed() == {hex(FILM_M - BANK): (film, STOCK_FILMS[ACROS]), hex(MONO_WC - BANK): (18, 6),
                         hex(MONO_MG - BANK): (18, 28)}, changed()
    grid([('down', MONO_WC, wc) for wc in range(7, 19)] + [('right', MONO_MG, mg) for mg in range(27, 17, -1)])
    row_reads('WC  0 MG  0')
    _film_to(camera, 'up', PROVIA)
    camera.wait_until(lambda: changed() == {}, 'the bank as the guide found it')
    assert camera.focal_health().error == 0
    _close(camera)


# AF-C CUSTOM SETTINGS at M: the set in use in the bank (0 is SET 1), the setting of stock's own set screen, and
# the row's place in stock's AF/MF SETTING tab.
AFC_SET = 0x42d
UI_SETP_AFC_SET_CALL = 0x4c5
AFC_ROW = 'AF-C CUSTOM SETTINGS'


@walkthrough("Choose an AF-C CUSTOM SETTINGS set in stock's own screen from the Focal menu on the X-S10",
             role='test')
def afc_custom_settings(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, 'AF/MF SETTING')
    start = bytes(camera.read(BANK, BANK_BYTES))
    assert start[AFC_SET] == 0, start[AFC_SET]

    def changed():
        after = bytes(camera.read(BANK, BANK_BYTES))
        return {hex(at): (start[at], after[at]) for at in range(BANK_BYTES)
                if start[at] != after[at] and at not in BANK_NOISE}

    sets = lambda: not nav.page_open(camera) and camera.menu_open() and _stock_setting(camera) == UI_SETP_AFC_SET_CALL
    nav.goto_row(camera, AFC_ROW)
    assert nav.focused(camera) == (AFC_ROW, ''), nav.focused(camera)
    handoff.press_ok(camera, sets, "stock's AF-C CUSTOM SETTINGS screen")
    with guide.step("MENU/OK on AF-C CUSTOM SETTINGS opens stock's screen on the set in use"):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    assert camera.cursor_row() == 0 and changed() == {}, (camera.cursor_row(), changed())
    # Stock's own keys from here. The set under the cursor is stored at once; DISP/BACK puts the opening set back.
    camera.press('down', until=lambda: camera.read(BANK + AFC_SET, 1)[0] == 1, description='SET 2 to be stored')
    with guide.step('DOWN: SET 2 is stored at once'):
        pass
    assert changed() == {hex(AFC_SET): (0, 1)}, changed()
    handoff.on_the_row(camera, 'back', "DISP/BACK out of stock's screen")
    with guide.step('DISP/BACK puts SET 1 back and returns to the row in the Focal menu'):
        pass
    assert changed() == {}, changed()
    # The screen again; MENU/OK there keeps the set under the cursor.
    handoff.press_ok(camera, lambda: sets() and camera.cursor_row() == 0, 'the screen again')
    camera.press('down', until=lambda: camera.read(BANK + AFC_SET, 1)[0] == 1, description='SET 2 to be stored')
    handoff.on_the_row(camera, 'menu_ok', 'MENU/OK to keep SET 2')
    with guide.step('MENU/OK keeps SET 2 and returns to the row in the Focal menu'):
        pass
    assert changed() == {hex(AFC_SET): (0, 1)}, changed()
    # The screen opens on the set kept; SET 1 again.
    handoff.press_ok(camera, lambda: sets() and camera.cursor_row() == 1, 'the screen on SET 2')
    camera.press('up', until=lambda: camera.read(BANK + AFC_SET, 1)[0] == 0, description='SET 1 to be stored')
    handoff.on_the_row(camera, 'menu_ok', 'MENU/OK to keep SET 1')
    assert changed() == {}, changed()
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


# EDIT/SAVE QUICK MENU at M, the still and the movie row of SET UP > BUTTON/DIAL SETTING: the row on that page, the
# byte of the slot count in the bank (0 is 16 SLOTS, 3 is 4 SLOTS), the byte that is 1 while stock's editor is open,
# the setting of stock's list and the setting of its Q menu editors.
Q_SLOT_LISTS = ((1, 0x25b, 0x209, 0x36d, 0x31b), (2, 0x25c, 0x20a, 0x36e, 0x31c))
Q_SLOT_ROW = 'EDIT/SAVE QUICK MENU'
Q_SLOT_COUNTS = ['16 SLOTS', '12 SLOTS', '8 SLOTS', '4 SLOTS']
# The accent bar's column of a list below a tab's, in 720x480 screen pixels, and stock's gray of the row a list
# holds (the stock list: 34 rows of (90, 90, 90), 4 below the top of the 42 rows the cursor's bar takes).
BAR_COLUMN = (95, 40, 98, 440)
HELD_BAR = (90, 90, 90)
# What stock's own menu writes into the bank once its cursor stands on the SET UP tab, and keeps after the menu
# is left (a stock boot at M with no row key pressed, 2026-12-22; +0x8c30 too, one of BANK_NOISE): no setting
# of a row.
SETUP_VISIT = {
    0x2c: (0, 1), 0x38: (0, 1), 0x44: (0, 6), 0x5c: (0, 3), 0x70: (0, 1), 0x7c: (0, 1), 0x84: (0, 4), 0x88: (5, 2),
    0x90: (5, 0), 0x98: (5, 0), 0xa0: (5, 0), 0xbd: (0, 2), 0xc1: (0, 2), 0xc8: (0, 6), 0x12a: (0, 100),
    0x12c: (0, 100), 0x12e: (0, 100), 0x4a1: (0, 3), 0x8c14: (0, 112), 0x8c15: (0, 23), 0x8c1c: (0, 1),
    0x8c3c: (1, 0), 0x8c54: (0, 1), 0x8c92: (0, 100), 0x8c94: (0, 40), 0x8c95: (0, 3), 0x8dd6: (0, 24),
    0x8dd8: (43, 45), 0x8dd9: (0, 3), 0x8dda: (0, 1), 0x8ddb: (3, 37), 0x8ddc: (0, 49), 0x8dde: (2, 3),
    0x8ddf: (3, 4), 0x8de0: (0, 1), 0x8de1: (2, 0), 0x8de2: (4, 0), 0x8de3: (1, 0)}


def _bar_rows(camera, held):
    """The screen rows of the bar column that show the mark of the row a list holds (`held`), or else the
    cursor's accent bar (SET UP's blue)."""
    left, top, right, bottom = BAR_COLUMN
    pixels = camera.pixels(BAR_COLUMN)
    width = right - left
    is_bar = (lambda pixel: pixel == HELD_BAR) if held else (lambda pixel: pixel[2] - pixel[0] > 100)
    return [top + y for y in range(bottom - top) if all(is_bar(pixel) for pixel in pixels[y * width:(y + 1) * width])]


@walkthrough('Open EDIT/SAVE QUICK MENU on the slot count in use, for stills and for movies, on the X-S10',
             role='test')
def quick_menu_slots(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    start = bytes(camera.read(BANK, BANK_BYTES))

    def changed():
        after = bytes(camera.read(BANK, BANK_BYTES))
        return {at: (start[at], after[at]) for at in range(BANK_BYTES)
                if start[at] != after[at] and at not in BANK_NOISE}

    def stock(setting):
        return not nav.page_open(camera) and camera.menu_open() and _stock_setting(camera) == setting

    def open_list(index):
        nav.goto_index(camera, index)
        assert nav.focused(camera)[0] == Q_SLOT_ROW, nav.focused(camera)
        camera.press('menu_ok', until=lambda: nav.state(camera).depth == 2, description='the list of slot counts')

    visit = {}                          # stock's menu has not been through its SET UP tab yet
    for index, at, editing, setting, editor in Q_SLOT_LISTS:
        _tab(camera, 'SET UP')
        nav.enter_group(camera, 'BUTTON/DIAL SETTING')
        held = start[at]
        assert 0 < held < len(Q_SLOT_COUNTS), held
        open_list(index)
        camera.wait_until(lambda: len(_bar_rows(camera, False)) > 30, "the cursor's bar")
        with guide.step(f'The list opens on {Q_SLOT_COUNTS[held]}, the count in use'):
            cursor = _bar_rows(camera, False)
        assert [name for name, _ in nav.window(camera)] == Q_SLOT_COUNTS, nav.window(camera)
        assert nav.state(camera).row == held and _bar_rows(camera, True) == [], (nav.state(camera).row, held)
        # The cursor on the count above: the count in use keeps stock's gray mark, and nothing is stored.
        camera.press('up', until=lambda: nav.state(camera).row == held - 1, description='the count above')
        camera.wait_until(lambda: len(_bar_rows(camera, True)) > 30, 'the mark of the count in use')
        with guide.step(f'UP: {Q_SLOT_COUNTS[held]} keeps the mark of the count in use'):
            mark = _bar_rows(camera, True)
        assert mark == list(range(cursor[0] + 4, cursor[-1] - 3)), (mark[0], mark[-1], cursor[0], cursor[-1])
        assert changed() == visit, changed()
        nav.leave_group(camera)
        with guide.step('DISP/BACK leaves the list with the count as it was'):
            pass
        assert changed() == visit and nav.state(camera).row == index, (changed(), nav.state(camera).row)
        # MENU/OK on the count above is stock's Q menu editor of that count, which keeps it.
        open_list(index)
        camera.press('up', until=lambda: nav.state(camera).row == held - 1, description='the count above')
        handoff.press_ok(camera, lambda: stock(editor), "stock's Q menu editor")
        with guide.step(f"MENU/OK on {Q_SLOT_COUNTS[held - 1]} opens stock's editor of that count"):
            open_editor = bytes(camera.read(BANK, BANK_BYTES))
        assert camera.focal_health().error == 0, camera.focal_health()
        assert open_editor[at] == held - 1, open_editor[at]
        # DISP/BACK leads back to the count the editor was opened with, which the camera keeps. All the editor changed in
        # the bank was the byte that says it is open (stock's SET UP tab itself moves other bytes until its menu is left).
        handoff.on_the_row(camera, 'back', "DISP/BACK out of stock's editor")
        in_list = bytes(camera.read(BANK, BANK_BYTES))
        assert nav.state(camera).row == held - 1 and in_list[at] == held - 1, (nav.state(camera).row, in_list[at])
        with guide.step(f'DISP/BACK leads back to the list, on {Q_SLOT_COUNTS[held - 1]}'):
            pass
        # The editor of the opening count puts that count back.
        camera.press('down', until=lambda: nav.state(camera).row == held, description='the opening count')
        handoff.press_ok(camera, lambda: stock(editor), "stock's Q menu editor")
        handoff.on_the_row(camera, 'back', "DISP/BACK out of stock's editor")
        assert camera.read(BANK + at, 1)[0] == held, camera.read(BANK + at, 1)[0]
        nav.close_page(camera)
        with guide.step('The opening count again, the menu closed'):
            pass
        # Stock's menu went through its SET UP tab: its own bytes of that visit, and no other.
        visit = SETUP_VISIT
        assert changed() == visit, {hex(at): pair for at, pair in changed().items() if visit.get(at) != pair}
    assert camera.focal_health().error == 0, camera.focal_health()


# The value column of a row of a list below a tab's, left and right in 720x480 screen pixels: a value starts at
# 510, the longest caption of the page ends before it and the focus arrow stands right of it.
VALUE_COLUMN = (496, 660)


def _value_ink(camera):
    """The count of pixels in the value column of the focused row that are not the colour of its band."""
    rows = _bar_rows(camera, False)
    pixels = camera.pixels((VALUE_COLUMN[0], rows[0] + 2, VALUE_COLUMN[1], rows[-1] - 1))
    return len(pixels) - max(pixels.count(pixel) for pixel in set(pixels))


@walkthrough('FOCUS LEVER SETTING shows no value on the BUTTON/DIAL SETTING page of the X-S10', role='test')
def focus_lever_row(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, 'SET UP')
    nav.enter_group(camera, 'BUTTON/DIAL SETTING')

    def focus(index, label):
        nav.goto_index(camera, index)
        assert nav.focused(camera)[0] == label, nav.focused(camera)
        camera.wait_until(lambda: len(_bar_rows(camera, False)) > 30, "the cursor's bar")
        rows = _bar_rows(camera, False)
        camera.wait_until(lambda: _bar_rows(camera, False) == rows, 'the page to rest')

    focus(1, Q_SLOT_ROW)
    with guide.step('EDIT/SAVE QUICK MENU shows its slot count'):
        still = _value_ink(camera)
    focus(2, Q_SLOT_ROW)
    movie = _value_ink(camera)
    focus(0, 'FOCUS LEVER SETTING')
    with guide.step('FOCUS LEVER SETTING shows no value'):
        lever = _value_ink(camera)
    assert still > 20 and movie > 20 and lever == 0, (still, movie, lever)
    # The page of the row is as before: PUSH and TILT, each with its own value.
    camera.press('menu_ok', until=lambda: nav.state(camera).depth == 2, description='the page of the two settings')
    with guide.step('MENU/OK opens PUSH and TILT, each with its value'):
        rows = nav.window(camera)
    assert len(rows) == 2 and rows[0][0] == 'PUSH' and rows[1][0].startswith('TILT') and rows[0][1], rows
    _close(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


# GRAIN EFFECT in M on stock's own screens (see the head of this file): what each stored byte means, and the badge
# stock's I.Q. row shows by (ROUGHNESS, SIZE) byte: ICO_VALS_GRAIN_S_L, _S_S, _W_L and _W_S.
GRAIN = BANK + 0x30a
STOCK_ROUGHNESS, STOCK_SIZE = ('STRONG', 'WEAK', 'OFF'), ('SMALL', 'LARGE')
STOCK_GRAIN_BADGES = {(0, 1): 0x6a5, (0, 0): 0x6a6, (1, 1): 0x6a7, (1, 0): 0x6a8}
BADGE_PLANE = 0x10e000  # xt3_film_icons.c: the characters that draw stock's icons as a row's badge


@walkthrough("GRAIN EFFECT names its two values as stock's page does on the X-S10", role='test')
def grain_effect(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    _tab(camera, IMAGE_QUALITY)
    start = bytes(camera.read(BANK, BANK_BYTES))

    def held():
        return tuple(camera.read(GRAIN, 2))

    def changed():
        after = bytes(camera.read(BANK, BANK_BYTES))
        return {hex(at): (start[at], after[at]) for at in range(BANK_BYTES)
                if start[at] != after[at] and at not in BANK_NOISE}

    def page_shows(roughness, size, field):
        rows = [('ROUGHNESS', STOCK_ROUGHNESS[roughness]), ('SIZE', STOCK_SIZE[size])]
        camera.wait_until(lambda: nav.window(camera) == rows and nav.state(camera).editor_field == field,
                          f'the page to show {rows} with the focus on {rows[field][0]}')

    def row_shows(roughness, size):
        badge = STOCK_GRAIN_BADGES.get((roughness, size))
        nav.goto_row(camera, 'GRAIN EFFECT')
        nav.wait_row_shows(camera, 'GRAIN EFFECT', 'OFF' if badge is None else chr(BADGE_PLANE + badge))

    def choose(key, values):
        """Open the page, change one value with `key` (SIZE's after RIGHT) and leave the page open on it."""
        now = held()
        nav.enter_group(camera, 'GRAIN EFFECT')
        page_shows(*now, 0)
        field = int(values[0] == now[0])
        if field:
            camera.press('right', until=lambda: nav.state(camera).editor_field == 1, description='the focus on SIZE')
        before = nav.window(camera)
        camera.press(key, until=lambda: nav.window(camera) != before,
                     description=f'{key} to change the value')
        page_shows(*values, field)
        assert held() == now, (held(), now)     # nothing is stored before MENU/OK

    def leave(key, values):
        camera.press(key, until=lambda: nav.state(camera).depth == 0, description=f'{key} to leave the page')
        camera.wait_until(lambda: held() == values, f'the camera to hold {values}')
        row_shows(*values)

    assert held() == (2, 0), held()
    with guide.step('GRAIN EFFECT with ROUGHNESS OFF'):
        row_shows(2, 0)
    choose('down', (1, 0))
    with guide.step('ROUGHNESS WEAK'):
        pass
    leave('menu_ok', (1, 0))
    with guide.step('MENU/OK keeps it: the row shows WEAK and SMALL'):
        pass
    choose('up', (1, 1))
    with guide.step('SIZE LARGE'):
        pass
    leave('menu_ok', (1, 1))
    choose('down', (0, 1))
    leave('menu_ok', (0, 1))
    choose('up', (0, 0))
    leave('menu_ok', (0, 0))
    assert set(changed()) == {hex(GRAIN - BANK)}, changed()
    choose('up', (1, 0))
    with guide.step('DISP/BACK leaves both values as they were'):
        leave('back', (0, 0))
    choose('down', (2, 0))
    leave('menu_ok', (2, 0))
    camera.wait_until(lambda: changed() == {}, 'the bank as the guide found it')
    assert camera.focal_health().error == 0, camera.focal_health()
    _close(camera)


def _row_names(camera):
    """The name of each row of the list shown. UP on the first row goes to the last, so a list of two pages takes one
    press."""
    names, rows = {}, nav.state(camera).rows
    for _ in range(rows + 1):
        current = nav.state(camera)
        names.update({current.top + at: name for at, (name, _) in enumerate(nav.window(camera))})
        if len(names) == rows:
            return [names[at] for at in range(rows)]
        camera.press('up', until=lambda: nav.state(camera).row != current.row, description='the row above')
    raise AssertionError(f'{len(names)} of {rows} rows seen: {names}')


@walkthrough('Every row of every menu tab has a name on the X-S10', role='test')
def row_names(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    nav.open_page(camera)
    titles = [title for title in nav.tab_titles(camera) if 'MY MENU' not in title]
    assert len(titles) >= 6 and all(titles), titles
    unnamed = {}
    for title in titles:
        nav.rail_to(camera, nav.tab_index(camera, title))
        with guide.step(f'The rows of {title}'):
            labels = _row_names(camera)
        assert labels, title
        if empty := [index for index, label in enumerate(labels) if not label]:
            unnamed[title] = empty, labels
    assert unnamed == {}, unnamed
    assert camera.focal_health().error == 0, camera.focal_health()
    _close(camera)
