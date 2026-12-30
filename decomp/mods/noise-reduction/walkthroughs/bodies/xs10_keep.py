"""X-S10 3.11: a HIGH ISO NR step noise-reduction adds, chosen on the Focal page, is kept over power off.

A step a mod adds to a stock setting (LUMA NR OFF and COLOR NR LOW beside stock's -4 to +4) is a choice over a
stock value: stock's setting holds -4 and FUJIMOD/SETTINGS.JSN keeps the step by its name, in the `stock_choices`
section (lib/menu-stock-choices). Stock's menu saves that section at its own checkpoint (a list opened, MENU/OK).
The Focal page runs without stock's menu, so it names the moments itself (`Focalized_xppMenuKept`): the page
opened, MENU/OK or BACK closed a picker, the page closed. A focus move is none of them.

The guide checks, on the camera's own SD card and RAM:

- **One write a choice.** Moving the focus to LUMA NR OFF requests no save (`xpp_menu_stock_counts[4]`, the
  section's `saves`). MENU/OK requests one, the section is written once and SETTINGS.JSN names `luma_off`.
  Leaving the page requests no second one.
- **Power off.** The camera starts again with the files its card held (`restart_with_sd_card`: a fresh board and
  settings store, the card formatted anew from the old card's files). The mod holds the step chosen last again
  (`nr_xp4_enabled`, `nr_xp4_value`), and the start wrote nothing. The fresh board's store holds the catalog's
  HIGH ISO NR, not the -4 stock would have kept in its own settings, so the guide checks the mod's state.
- **A stock value after it.** A stock step chosen on the same picker clears the saved name with one write, and
  the step chosen after that is saved again.

The dial is turned to M first: the X-S10 boots at AUTO, where stock disables HIGH ISO NR.
"""
import json

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
ROW = 'HIGH ISO NR'
STOCK_CHOICES = 9
LUMA_OFF, COLOR_LOW = 10, 11    # the mod's extra keys, their captions and the names SETTINGS.JSN keeps
CAPTIONS = {LUMA_OFF: 'LUMA NR OFF', COLOR_LOW: 'COLOR NR LOW'}
SAVED = {LUMA_OFF: 'luma_off', COLOR_LOW: 'color_low'}
STOCK_STEP = 4                  # a stock row of the picker (the stock -4 to +4 values are its first nine)
MODE_DIAL = 'M'
# struct x70_settings_file: eight pointer and size words, then x70_settings_io (state, status, handle, bytes,
# save_request, loads, saves, errors, ...).
IO, IO_STATE, IO_SAVE_REQUEST, IO_LOADS, IO_SAVES, IO_ERRORS = 32, 0, 4, 5, 6, 7
CHECKPOINT_SAVES = 4            # xpp_menu_stock_counts[4]: saves a checkpoint requested


def _io(camera, field):
    return int.from_bytes(camera.read(camera.mod_address('x70_stock_choice_settings') + IO + 4 * field, 4),
                          'little', signed=True)


def _counts(camera):
    """(saves the library's checkpoints requested, section writes, a write still waiting)."""
    return (camera.word(camera.mod_address('xpp_menu_stock_counts') + 4 * CHECKPOINT_SAVES),
            _io(camera, IO_SAVES), _io(camera, IO_SAVE_REQUEST))


def _saved(camera):
    """The step SETTINGS.JSN keeps: '' for none, None while the file is absent or cannot be read."""
    try:
        document = json.loads(camera.card_file(SETTINGS))
    except Exception:  # noqa: BLE001 - the card is busy, or the file is absent or mid-write
        return None
    values = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return next((row.get('value', '') for row in values if row.get('setting') == 'noise_reduction'), '')


def _extra(camera):
    return nav.mod_int(camera, 'nr_xp4_value') if nav.mod_int(camera, 'nr_xp4_enabled') else 0


def _dial(camera, position):
    record = camera.catalog.modes['record']
    camera.set_mode_dial(position)
    camera.wait_until(lambda: camera.mode() == record and camera._drawn(), f'the shooting screen at {position}',
                      seconds=10)


def _started(camera):
    camera.wait_until(lambda: _io(camera, IO_LOADS) >= 1 and _io(camera, IO_STATE) in (2, 3),
                      'the stock_choices section to load', seconds=30)
    assert _io(camera, IO_ERRORS) == 0, _io(camera, IO_ERRORS)
    _dial(camera, MODE_DIAL)


def _leave(camera):
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)


def _choose(camera, guide, index, caption, saved, extra):
    """HIGH ISO NR > choice `index` on the Focal page with MENU/OK, and back to the shooting screen: one save
    request at MENU/OK and one write of the section, none while the focus moves and none on the way out."""
    nav.open_page(camera)
    opened = nav.open_picker(camera, ROW)
    assert opened.choice != index, index
    requests, saves, _ = _counts(camera)
    nav.move_choice(camera, index)
    caption = caption or nav.choice_label(camera)
    with guide.step(f'Move HIGH ISO NR to {caption}: nothing is saved'):
        assert nav.choice_label(camera) == caption, nav.choice_label(camera)
        assert _counts(camera) == (requests, saves, 0), ('a focus move saved', _counts(camera), requests, saves)
    with guide.step(f'MENU/OK chooses {caption}: SETTINGS.JSN is written once'):
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='the step chosen')
        camera.wait_until(lambda: _extra(camera) == extra, f'the mod to hold {caption}')
        assert _counts(camera)[0] == requests + 1, ('MENU/OK requested no save', _counts(camera), requests)
        camera.wait_until(lambda: _counts(camera)[1] == saves + 1 and _saved(camera) == saved,
                          f'SETTINGS.JSN to keep {saved!r}', seconds=30)
    _leave(camera)
    assert _counts(camera) == (requests + 1, saves + 1, 0), ('leaving the page saved again', _counts(camera))


@walkthrough('A HIGH ISO NR step chosen in the Focal menu is kept over power off on the X-S10', role='test')
def noise_reduction_kept(camera, guide):
    _started(camera)
    assert _extra(camera) == 0 and _saved(camera) in (None, ''), (_extra(camera), _saved(camera))
    _choose(camera, guide, STOCK_CHOICES, CAPTIONS[LUMA_OFF], SAVED[LUMA_OFF], LUMA_OFF)
    # A stock step chosen after it clears the saved name.
    _choose(camera, guide, STOCK_STEP, None, '', 0)
    _choose(camera, guide, STOCK_CHOICES + 1, CAPTIONS[COLOR_LOW], SAVED[COLOR_LOW], COLOR_LOW)
    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    with guide.step('COLOR NR LOW is held after the start, and the start wrote nothing'):
        camera.wait_until(lambda: _extra(camera) == COLOR_LOW, 'the mod to hold COLOR NR LOW again', seconds=30)
        assert _saved(camera) == SAVED[COLOR_LOW], _saved(camera)
        assert _counts(camera) == (0, 0, 0), _counts(camera)
    # What a visit of the mode dial to AUTO (where stock disables HIGH ISO NR) does to the step is printed, not
    # asserted: the step is one setting for every dial position, unlike a film.
    for position in ('AUTO', MODE_DIAL):
        _dial(camera, position)
        camera._settle(camera._execution['quiet_instructions'])
        print('NR STEP DIAL', position, 'requests, saves, pending', _counts(camera), 'held', _extra(camera),
              'saved', _saved(camera), flush=True)
    assert camera.focal_health().error == 0, camera.focal_health()
