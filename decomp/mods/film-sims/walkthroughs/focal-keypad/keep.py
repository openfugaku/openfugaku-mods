"""X-S10 3.11: a film film-sims adds, chosen on the Focal page's FILM SIMULATION picker, is kept over power off.

An added film (NOSTALGIC Neg., REALA ACE, Neutral, Positive Film) is a choice over PROVIA
(lib/films/picker/xpp/choice.c): stock's own
film setting holds PROVIA and FUJIMOD/SETTINGS.JSN keeps the film by its name, in the `stock_choices` section
(lib/menu-stock-choices). Stock's menu saves that section at its own checkpoint (a list opened, MENU/OK). The Focal
page runs without stock's menu, so it names the moments itself (`Focalized_xppMenuKept`): the page opened, MENU/OK or
BACK closed a picker, the page closed. A focus move of the live picker applies the film and is none of them.

The guides check, on the camera's own SD card and RAM:

- **One write a choice.** Moving the focus to the film applies it and requests no save
  (`xpp_menu_stock_counts[4]`, the section's `saves`). MENU/OK requests one, the section is written once and
  SETTINGS.JSN names the film. BACK out of the page requests no second one.
- **Stock holds PROVIA.** While the added film is in use the settings store's film byte is PROVIA's (1). The guides
  run at the mode dial's M position, whose film is the store's byte +0x2e9 (the setting 0x446 of the P, S, A and M
  positions); the AUTO position keeps a film of its own at +0x2eb, AUTO (0) on a store nobody changed, and no
  added film is in use there until PROVIA is.
- **Another dial position.** Stock keeps a film for each group of mode dial positions and a dial turn writes none
  of them (lib/films/three-film-choice/include/xs10-311/film_body_property.h): at AUTO the camera shows AUTO's own film,
  back at M the film chosen there. The added film does the same. With REALA ACE chosen at M, the dial turned to
  AUTO requests no save and writes nothing, SETTINGS.JSN still names the film and lib/films still holds its key;
  the picker there shows stock's film. A stock film chosen at AUTO (Velvia, the focus passing PROVIA on the way)
  is AUTO's own: the store's AUTO byte takes it, nothing is saved, and back at M REALA ACE is in use. Switched
  off at AUTO, the camera starts at AUTO with the film still named and held but not in use, and at M it is in
  use. At AUTO the builds take no added film (film-sims' latch reads none after a film slot computation there).
- **Power off.** The camera starts again with the files its card held (`restart_with_sd_card`: a fresh board and
  settings store, the card formatted anew from the old card's files). The film is in use again: lib/films holds its
  key, the processing latch names it, the FILM SIMULATION row shows it and the picker opens on it.
- **A stock film after it.** Velvia chosen on the same picker clears the saved film (one write); after the next
  start no added film is in use. The fresh board's store holds the catalog's film, not the Velvia stock would have
  kept in its own settings, so the guide checks the mod's state only.
- **The file gone.** A start without SETTINGS.JSN shows the stock film. A start whose SETTINGS.JSN names a film
  the camera does not know (another version's) shows the stock film too. FILM SIMULATION decodes its own names, so
  the section skips the name instead of refusing the document: no error is counted, and the name stays in the file
  until the next film chosen replaces it. The name of a card film whose file is gone is known, and
  card-films/walkthroughs/bodies/xs10_menu.py's.
- **A photograph** (the still-capture board profile). A still taken as soon as the page has closed after the choice
  is on the card, the save is complete, and its tone page holds the film's curves; so does a still taken after the
  next start. Then the shutter is pressed with the picker still open on another film: the half press closes the
  page, which keeps the film the focus applied, and the full press follows before the save has run. The still is
  on the card with that film's curves, and the section is written once, after it.
"""
import json
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

tone = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.tone')

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
PROVIA, VELVIA, NOSTALGIC, REALA, NEUTRAL, POSITIVE = 0x00, 0x03, 0x20, 0x21, 0x22, 0x23      # picker keys
FIRST_ADDED = NOSTALGIC
# lib/films/three-film-choice FILM_BODY_NAMES, the names SETTINGS.JSN keeps.
SAVED_NAMES = {NOSTALGIC: 'nostalgic_neg', REALA: 'reala_ace', NEUTRAL: 'neutral', POSITIVE: 'positive_film'}
CAPTIONS = {PROVIA: 'PROVIA', VELVIA: 'Velvia', NOSTALGIC: 'NOSTALGIC Neg.', REALA: 'REALA ACE',
            NEUTRAL: 'Neutral', POSITIVE: 'Positive Film'}
# The settings store's film byte of the P, S, A and M mode dial positions (setting 0x446; card-films' X-S10 guide
# reads the same byte) and of the AUTO position, and what stock's own FILM SIMULATION screen leaves in either (the
# record in focalized-ui/xs10/walkthroughs/menu.py STOCK_FILMS: stock boot, 2026-12-22).
STOCK_FILM_BYTE, AUTO_FILM_BYTE = 0x2e9, 0x2eb
STOCK_FILMS = {PROVIA: 1, VELVIA: 4}
MODE_DIAL = 'M'         # the still setup position (firmware/x-s10/3.11/walkthrough.json observation.still_setup)
# struct x70_settings_file: eight pointer and size words, then x70_settings_io (state, status, handle, bytes,
# save_request, loads, saves, errors, ...).
IO, IO_STATE, IO_SAVE_REQUEST, IO_LOADS, IO_SAVES, IO_ERRORS = 32, 0, 4, 5, 6, 7
CHECKPOINT_SAVES = 4            # xpp_menu_stock_counts[4]: saves a checkpoint requested
# A SETTINGS.JSN that names a film this version does not have.
MISSING_NAME = 'no_such_film'
MISSING_FILM = {SETTINGS: json.dumps({'stock_choices': {'current': {'values': [
    {'setting': 'film_simulation', 'value': MISSING_NAME}]}}}).encode('ascii')}


def _io(camera, field):
    return int.from_bytes(camera.read(camera.mod_address('x70_stock_choice_settings') + IO + 4 * field, 4),
                          'little', signed=True)


def _requests(camera):
    return camera.word(camera.mod_address('xpp_menu_stock_counts') + 4 * CHECKPOINT_SAVES)


def _saved_film(camera):
    """The film SETTINGS.JSN keeps: '' for none (no row, or a row whose value the writer left out as empty), None
    while the file is absent or cannot be read."""
    try:
        document = json.loads(camera.card_file(SETTINGS))
    except Exception:  # noqa: BLE001 - the card is busy, or the file is absent or mid-write
        return None
    values = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return next((row.get('value', '') for row in values if row.get('setting') == 'film_simulation'), '')


def _store(camera, offset):
    bank = camera.target['audit']['persistent']['settings_bank0']
    return camera.read(int(bank['address'], 16) + offset, 1)[0]


def _bank(camera):
    bank = camera.target['audit']['persistent']['settings_bank0']
    return camera.read(int(bank['address'], 16), int(bank['size'], 16))


def _held(camera):
    """(the store's film byte, lib/films' chosen key, film-sims' latched film: 1 + its index, 0 for none)."""
    return (_store(camera, STOCK_FILM_BYTE), nav.mod_int(camera, 'film_choice_key'),
            nav.mod_int(camera, 'film_sims_active'))


def _reads(key):
    if key >= FIRST_ADDED:
        return STOCK_FILMS[PROVIA], key, key - FIRST_ADDED + 1
    return STOCK_FILMS[key], 0, 0


def _started(camera):
    """After a start: the section has read the card (or found no file), and the mode dial is at M, where it was
    before the camera was switched off (a fresh board starts at its declared position, AUTO)."""
    camera.wait_until(lambda: _io(camera, IO_LOADS) >= 1 and _io(camera, IO_STATE) in (2, 3),
                      'the stock_choices section to load', seconds=30)
    assert _io(camera, IO_ERRORS) == 0, _io(camera, IO_ERRORS)
    auto = _store(camera, AUTO_FILM_BYTE)
    camera.set_mode_dial(MODE_DIAL)
    assert _store(camera, AUTO_FILM_BYTE) == auto, (auto, _store(camera, AUTO_FILM_BYTE))


def _film_picker(camera):
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    return nav.open_picker(camera, 'FILM SIMULATION')


def _focus(camera, key, direction=None):
    """Move the open picker's focus to the film with picker key `key`, one film a press, waiting for each live
    apply. The added films end the list, so they are reached upward (the list wraps), the stock films downward."""
    direction = direction or ('up' if key >= FIRST_ADDED else 'down')
    for _ in range(nav.state(camera).choices):
        before = nav.state(camera)
        if before.choice_key == key:
            return
        camera.press(direction, until=lambda: nav.state(camera).choice != before.choice, description='the next film')
        camera.wait_until(lambda: nav.state(camera).picker_current == nav.state(camera).choice
                          or nav.state(camera).apply_refused != before.apply_refused, 'the focused film to apply')
        assert nav.state(camera).apply_refused == before.apply_refused, hex(nav.state(camera).choice_key)
    raise AssertionError(f'the FILM SIMULATION picker lists no film {key:#x}')


def _caption(camera, key):
    """The focused choice's caption as the page drew it; an added film's is its name (a stock film's may be an icon
    glyph and its grade)."""
    label = nav.choice_label(camera)
    assert label and (key < FIRST_ADDED or label.upper() == CAPTIONS[key].upper()), (hex(key), label)
    return label


def _leave(camera):
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)


def _choose(camera, guide, key, saved):
    """FILM SIMULATION > the film with picker key `key` on the Focal page, with MENU/OK, and back to the shooting
    screen. `saved` is what SETTINGS.JSN must keep after it; the choice must write the section exactly once, at
    MENU/OK and not while the focus moves."""
    opened = _film_picker(camera)
    assert opened.choice_key != key, hex(key)
    requests, saves = _requests(camera), _io(camera, IO_SAVES)
    with guide.step(f'Move FILM SIMULATION to {CAPTIONS[key]}: the film applies, nothing is saved'):
        _focus(camera, key)
        label = _caption(camera, key)
        camera.wait_until(lambda: _held(camera) == _reads(key), f'the camera to hold {CAPTIONS[key]}')
        assert (_requests(camera), _io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST)) == (requests, saves, 0), (
            'a focus move saved', _requests(camera) - requests, _io(camera, IO_SAVES) - saves)
    with guide.step(f'MENU/OK chooses {CAPTIONS[key]}: SETTINGS.JSN is written once'):
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='the film chosen')
        assert _requests(camera) == requests + 1, ('MENU/OK requested no save', _requests(camera), requests)
        camera.wait_until(lambda: _io(camera, IO_SAVES) == saves + 1 and _saved_film(camera) == saved,
                          f'SETTINGS.JSN to keep {saved!r}', seconds=30)
    assert _held(camera) == _reads(key), (_held(camera), _reads(key))
    nav.wait_row_shows(camera, 'FILM SIMULATION', label)
    _leave(camera)
    # Leaving the picker and the page kept the same choice: no second write.
    assert (_requests(camera), _io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST)) == (requests + 1, saves + 1, 0), (
        _requests(camera) - requests, _io(camera, IO_SAVES) - saves)


def _restart(camera, guide, text, **options):
    with guide.step(text):
        camera.restart_with_sd_card(**options)
    _started(camera)


def _shows(camera, guide, key, text):
    """The film in use after a start: applied, shown by the FILM SIMULATION row, and the picker opens on it."""
    camera.wait_until(lambda: _held(camera)[1:] == _reads(key)[1:], f'the camera to hold {CAPTIONS[key]} again',
                      seconds=30)
    assert _held(camera) == _reads(key), (_held(camera), _reads(key))
    opened = _film_picker(camera)
    with guide.step(text):
        assert opened.choice_key == key, (hex(opened.choice_key), hex(key))
        label = _caption(camera, key)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    assert nav.focused(camera) == ('FILM SIMULATION', label), nav.focused(camera)
    assert _held(camera) == _reads(key), (_held(camera), _reads(key))
    _leave(camera)


@walkthrough('An added film chosen in the Focal menu is kept over power off on the X-S10', role='test')
def added_film_kept(camera, guide):
    _started(camera)
    assert _held(camera) == _reads(PROVIA) and _saved_film(camera) in (None, ''), (_held(camera), _saved_film(camera))
    stock = _bank(camera)
    _choose(camera, guide, REALA, SAVED_NAMES[REALA])
    with guide.step('Stock\'s settings hold PROVIA under REALA ACE'):
        # Every byte of the settings store that differs from the store with PROVIA chosen at the start (the film
        # bytes are not among them; what differs is the menu's own bookkeeping, printed for the record).
        differs = {offset: (a, b) for offset, (a, b) in enumerate(zip(stock, _bank(camera))) if a != b}
        print('ADDED FILM settings store bytes that differ from PROVIA\'s',
              {hex(offset): pair for offset, pair in differs.items()})
        assert not {STOCK_FILM_BYTE, AUTO_FILM_BYTE} & set(differs), differs
        assert REALA not in {b for _, b in differs.values()}, differs
    _restart(camera, guide, 'Switch the camera off and start it again')
    assert _saved_film(camera) == SAVED_NAMES[REALA], _saved_film(camera)
    _shows(camera, guide, REALA, 'REALA ACE is in use after the start')
    # The start itself, and opening and leaving the picker on the same film, wrote nothing.
    assert (_requests(camera), _io(camera, IO_SAVES)) == (0, 0), (_requests(camera), _io(camera, IO_SAVES))

    # A stock film chosen after it clears the saved film.
    _choose(camera, guide, VELVIA, '')
    _restart(camera, guide, 'Switch the camera off and start it again')
    assert _saved_film(camera) == '', _saved_film(camera)
    assert _held(camera)[1:] == (0, 0), _held(camera)
    opened = _film_picker(camera)
    with guide.step('No added film is in use after the start'):
        assert opened.choice_key < FIRST_ADDED, hex(opened.choice_key)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    _leave(camera)
    assert _held(camera)[1:] == (0, 0), _held(camera)

    # The saved file removed while the camera was off: the stock film, no error.
    _choose(camera, guide, NOSTALGIC, SAVED_NAMES[NOSTALGIC])
    _restart(camera, guide, 'Switch the camera off, delete SETTINGS.JSN and start it again', without=[SETTINGS])
    assert not _saved_film(camera), _saved_film(camera)
    _shows(camera, guide, PROVIA, 'PROVIA is in use after the start without SETTINGS.JSN')
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough('A saved film the camera does not know leaves the stock film on the X-S10', role='test')
@card_files(MISSING_FILM)
def saved_film_missing(camera, guide):
    # No error: a choice with its own decoder (the film's, since a card film is saved by its file number) may name a
    # value that is not there now, so lib/menu-stock-choices' stored_value_valid lets every name pass, and decode
    # skips one no film has.
    _started(camera)
    _shows(camera, guide, PROVIA, 'PROVIA is in use: the camera does not know the saved film')
    # Opening and leaving the picker wrote nothing, so the file still holds the name.
    assert (_requests(camera), _io(camera, IO_SAVES)) == (0, 0), (_requests(camera), _io(camera, IO_SAVES))
    assert _saved_film(camera) == MISSING_NAME, _saved_film(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    # A film chosen now replaces the unknown name.
    _choose(camera, guide, REALA, SAVED_NAMES[REALA])


def _still(camera, guide, text, recipe):
    """A still whose tone page holds `recipe`'s three channel curves, built by film-sims."""
    slot, curve = tone._symbols()
    shot = tone._shoot(camera, guide, text, slot, curve)
    assert shot['tone'][0] == tone.STANDARD, shot['tone'][0]
    assert shot['tone'][1] == [tuple(points) for points in recipe], (text, shot['tone'][1])
    assert shot['applied'] > 0 and shot['counts']['film_sims_chroma_applied'] > 0, (text, shot['counts'])
    assert shot['counts']['film_sims_chroma_unmatched'] == 0, (text, shot['counts'])
    return shot


@still_capture_inputs
@walkthrough('A still after power off is developed with the added film chosen before it on the X-S10', role='test')
def added_film_kept_photo(camera, guide):
    camera.prepare_still_capture()
    _started(camera)
    recipe = tone._recipe(camera, NOSTALGIC)
    _choose(camera, guide, NOSTALGIC, SAVED_NAMES[NOSTALGIC])
    saves = _io(camera, IO_SAVES)
    # The first press after the page closed: the still is on the card and the save did not repeat.
    _still(camera, guide, 'Take a still right after choosing NOSTALGIC Neg.', recipe)
    assert (_io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST)) == (saves, 0), _io(camera, IO_SAVES)
    assert _saved_film(camera) == SAVED_NAMES[NOSTALGIC], _saved_film(camera)
    _restart(camera, guide, 'Switch the camera off and start it again')
    camera.wait_until(lambda: _held(camera)[1] == NOSTALGIC, 'the camera to hold NOSTALGIC Neg. again', seconds=30)
    assert _held(camera)[0] == STOCK_FILMS[PROVIA], _held(camera)
    camera.prepare_still_capture()      # the mode dial and SHOOT WITHOUT LENS of the fresh board
    _still(camera, guide, 'Take a still after the start', recipe)
    assert _held(camera) == _reads(NOSTALGIC), (_held(camera), _reads(NOSTALGIC))
    assert (_requests(camera), _io(camera, IO_SAVES)) == (0, 0), (_requests(camera), _io(camera, IO_SAVES))

    # The shutter with the picker still open on another film. The half press closes the page, which keeps the film
    # the focus applied (the save is requested there), and the full press follows at once.
    recipe = tone._recipe(camera, REALA)
    _film_picker(camera)
    with guide.step('Move FILM SIMULATION to REALA ACE and leave the picker open'):
        _focus(camera, REALA)
        camera.wait_until(lambda: _held(camera) == _reads(REALA), 'the camera to hold REALA ACE')
        assert (_requests(camera), _io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST)) == (0, 0, 0), (
            'a focus move saved', _requests(camera), _io(camera, IO_SAVES))
    _still(camera, guide, 'Press the shutter with the picker open on REALA ACE', recipe)
    print('ADDED FILM still from the open picker: section saves', _io(camera, IO_SAVES), 'save requested',
          _io(camera, IO_SAVE_REQUEST), 'checkpoint requests', _requests(camera))
    assert not nav.page_open(camera) and _requests(camera) == 1, (nav.page_open(camera), _requests(camera))
    camera.wait_until(lambda: _io(camera, IO_SAVES) == 1 and _saved_film(camera) == SAVED_NAMES[REALA],
                      'SETTINGS.JSN to keep REALA ACE after the still', seconds=30)
    assert _held(camera) == _reads(REALA) and _io(camera, IO_SAVE_REQUEST) == 0, _held(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


def _counts(camera):
    return _requests(camera), _io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST)


def _dial(camera, position):
    record = camera.catalog.modes['record']
    camera.set_mode_dial(position)
    camera.wait_until(lambda: camera.mode() == record and camera._drawn(), f'the shooting screen at {position}',
                      seconds=10)


def _note(camera, text):
    print('ADDED FILM DIAL', text, 'requests, saves, pending', _counts(camera), 'M byte, key, latch', _held(camera),
          'AUTO byte', _store(camera, AUTO_FILM_BYTE), 'saved', _saved_film(camera), flush=True)


def _unused(camera, text):
    """The builds at this dial position take no added film: film-sims' latch, set by each film slot computation,
    reads none after one more of them."""
    calls = nav.mod_int(camera, 'film_sims_slot_calls')
    camera.wait_until(lambda: nav.mod_int(camera, 'film_sims_slot_calls') > calls and _held(camera)[2] == 0,
                      f'a build without the added film {text}', seconds=10)
    _note(camera, text)


@walkthrough('An added film is kept while the mode dial visits AUTO, and over power off there, on the X-S10',
             role='test')
def added_film_kept_dial(camera, guide):
    _started(camera)
    _choose(camera, guide, REALA, SAVED_NAMES[REALA])
    kept = _counts(camera)
    auto = _store(camera, AUTO_FILM_BYTE)
    _note(camera, 'REALA ACE chosen at M')

    with guide.step('Turn the mode dial to AUTO: nothing is saved, and the film stays chosen'):
        _dial(camera, 'AUTO')
        camera._settle(camera._execution['quiet_instructions'])
        _unused(camera, 'at AUTO')
        assert _counts(camera) == kept, ('the dial turn saved', _counts(camera), kept)
        assert _saved_film(camera) == SAVED_NAMES[REALA], _saved_film(camera)
        assert _held(camera)[:2] == (STOCK_FILMS[PROVIA], REALA), _held(camera)
        assert _store(camera, AUTO_FILM_BYTE) == auto != STOCK_FILMS[PROVIA], (auto, _store(camera, AUTO_FILM_BYTE))
    opened = _film_picker(camera)
    with guide.step('At AUTO the picker shows stock\'s own film'):
        assert opened.choice_key < FIRST_ADDED, hex(opened.choice_key)
    with guide.step('Choose Velvia at AUTO, past PROVIA: it is AUTO\'s film, and REALA ACE stays chosen and saved'):
        _focus(camera, PROVIA)
        _note(camera, 'focus on PROVIA at AUTO')
        _focus(camera, VELVIA)
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='the film chosen')
        camera.wait_until(lambda: _held(camera)[1] == REALA, 'the chosen film back after MENU/OK')
        _unused(camera, 'Velvia chosen at AUTO')
        assert _store(camera, AUTO_FILM_BYTE) == STOCK_FILMS[VELVIA], _store(camera, AUTO_FILM_BYTE)
        assert _store(camera, STOCK_FILM_BYTE) == STOCK_FILMS[PROVIA], _store(camera, STOCK_FILM_BYTE)
    _leave(camera)
    camera._settle(camera._execution['quiet_instructions'])
    assert _counts(camera) == kept, ('a stock film chosen at AUTO saved', _counts(camera), kept)
    assert _saved_film(camera) == SAVED_NAMES[REALA], _saved_film(camera)

    with guide.step('Turn the mode dial back to M'):
        _dial(camera, MODE_DIAL)
    _shows(camera, guide, REALA, 'REALA ACE is in use at M again')
    _note(camera, 'back at M')
    assert _counts(camera) == kept, ('the way back saved', _counts(camera), kept)
    assert _store(camera, AUTO_FILM_BYTE) == STOCK_FILMS[VELVIA], _store(camera, AUTO_FILM_BYTE)

    with guide.step('Turn the mode dial to AUTO again'):
        _dial(camera, 'AUTO')
        _unused(camera, 'at AUTO again')
        assert _counts(camera) == kept and _saved_film(camera) == SAVED_NAMES[REALA], (_counts(camera), kept)

    # Switched off at AUTO. The fresh board starts at AUTO (its declared position) with the card's files.
    with guide.step('Switch the camera off at AUTO'):
        camera.restart_with_sd_card()
    camera.wait_until(lambda: _io(camera, IO_LOADS) >= 1 and _io(camera, IO_STATE) in (2, 3),
                      'the stock_choices section to load', seconds=30)
    assert _io(camera, IO_ERRORS) == 0, _io(camera, IO_ERRORS)
    camera.wait_until(lambda: _held(camera)[1] == REALA, 'the camera to hold REALA ACE again', seconds=30)
    _unused(camera, 'started at AUTO')
    opened = _film_picker(camera)
    with guide.step('Started at AUTO: the film is named and held, and AUTO shows its own film'):
        assert opened.choice_key < FIRST_ADDED, hex(opened.choice_key)
        assert _saved_film(camera) == SAVED_NAMES[REALA], _saved_film(camera)
        assert _held(camera)[:2] == (STOCK_FILMS[PROVIA], REALA), _held(camera)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='BACK out of the picker')
    _leave(camera)
    with guide.step('Turn the mode dial to M'):
        _dial(camera, MODE_DIAL)
    _shows(camera, guide, REALA, 'REALA ACE is in use at M after the start at AUTO')
    _note(camera, 'at M after the start at AUTO')
    assert _counts(camera) == (0, 0, 0), ('the start or the dial saved', _counts(camera))
    assert _saved_film(camera) == SAVED_NAMES[REALA], _saved_film(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
