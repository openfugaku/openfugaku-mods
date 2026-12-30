"""Every SHOOTING MENU HIGH ISO NR choice, applied natively and, for the new rows, checked in a photograph."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.applicability import has_capability, needs_built
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.menu_frames import gl_shown, gl_menu_style
from tools.walkthroughs.target import stock_setting_row
from ._engine import (LEVELS, OFF, ROWS, ROW_VALUES, SETTING, nr_field, assert_lines, assert_mod_level,
                      assert_popup_title, assert_row_value, assert_still_engine)

NOISE_REDUCTION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR')
# These guides inspect the stock renderer's actual text objects and geometry.
STOCK_MENU = {'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"}}'}


def choose(camera, guide, key, label):
    camera.select_menu_item(NOISE_REDUCTION)
    camera.open_menu_item(NOISE_REDUCTION)
    camera.capture()
    guide.report.setdefault('popup_titles', {})[label] = assert_popup_title(camera, label)
    with guide.step(t'Choose {NOISE_REDUCTION}'):
        select_choice(camera, key)
        try:
            camera.wait_until(lambda: lines_ready(camera, key, label), f'{label} stage lines', seconds=5)
        finally:
            assert_lines(camera, key, label)
    camera.press('menu')


def lines_ready(camera, key, label):
    try:
        assert_lines(camera, key, label)
    except AssertionError:
        return False
    return True


def stock_check(key, label, *, hold=1.5, stay_in_menu=False):
    def verify(camera, guide):
        if stay_in_menu:
            with guide.step(f'View HIGH ISO NR showing {label}', hold=hold):
                pass
            shown = gl_shown(camera)
            guide.report.setdefault('fujimod_rows', {})[label] = shown
            assert 'HIGH ISO NR' in shown, shown
            if key in ROW_VALUES:
                assert ROW_VALUES[key] in shown, ('NR row value', label, shown)
        else:
            camera.return_to_shooting()
            with guide.step(f'Keep {label} as the stock HIGH ISO NR choice', hold=hold):
                assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == key, (label, key)
                assert camera.word(camera.symbols['noise_reduction_enabled']) == 0, label
        assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == key, (label, key)
        assert camera.word(camera.symbols['noise_reduction_enabled']) == 0, label
    return verify


def level_check(key, label, *, hold=1.5):
    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step(f'{label} is applied in REC', hold=hold):
            assert_mod_level(camera, key, label)
        photo = camera.take_photo()
        with guide.step(f'Save the {label} photograph', hold=hold):
            assert_still_engine(camera, key, label)
        guide.report.setdefault('still_engine', {})[label] = {'photo': photo['path']}
        camera.enter_playback(photo)
        with guide.step(f'View the {label} photograph', hold=hold):
            assert camera.session.state['ui']['mode'] == 4, label
        camera.half_press_shutter()
        camera.return_to_shooting()
    return verify


def view_row(camera, guide, key, label):
    camera.select_menu_item(NOISE_REDUCTION)
    # Illustrations can show the frame before the last input: end on two
    # moves that keep the row on screen, back on HIGH ISO NR.
    focal = gl_menu_style(camera)
    if not focal:
        camera.press('down')
        camera.press('up')
    with guide.step(f'View HIGH ISO NR showing {label}'):
        camera.capture()
        shown = assert_row_value(camera, key, label)
        # The stock NR icon stays beside the new name (one native text run).
        if not focal:
            assert 0xf000 <= ord(shown['label']['text'][0]) <= 0xfaff, ('NR row icon', shown['label'])
        guide.report.setdefault('row_values', {})[label] = shown


def declare_lens(camera):
    """A body with an interchangeable lens drops the shutter without one, so a
    guide that photographs declares the lensless fixture first."""
    if has_capability(camera, 'interchangeable_lens'):
        camera.prepare_still_capture()


def lens_for_photographs(camera, rows):
    if any(key in LEVELS for key, _, _ in rows):
        declare_lens(camera)


def run(camera, guide, rows):
    camera.set_focus_mode('mf')
    lens_for_photographs(camera, rows)
    for key, option, label in rows:
        choose(camera, guide, key, label)
        view_row(camera, guide, key, label)
        verify = level_check(key, label) if key in LEVELS else stock_check(key, label)
        camera.verify_option(SETTING, option, verify)


def row(key):
    return tuple(item for item in ROWS if item[0] == key)


@card_files(STOCK_MENU)
@walkthrough('Select every stock HIGH ISO NR choice in the shooting menu')
def stock_choices(camera, guide):
    run(camera, guide, tuple(item for item in ROWS if item[0] not in LEVELS))


@card_files(STOCK_MENU)
@walkthrough('Take a LUMA NR OFF photograph')
def luma_off(camera, guide):
    run(camera, guide, row(6))


@card_files(STOCK_MENU)
@walkthrough('Take a COLOR NR LOW photograph')
def color_low(camera, guide):
    run(camera, guide, row(7))


@card_files(STOCK_MENU)
@walkthrough('Take a SPECKLE NR ONLY photograph')
def speckle(camera, guide):
    run(camera, guide, row(8))


@card_files(STOCK_MENU)
@walkthrough('Take an NR OFF photograph')
def nr_off(camera, guide):
    run(camera, guide, row(9))


for_each_theme(stock_choices)


# FUJIMOD (Focalized UI) draws the row and its choice list itself, so the
# stock resource-object reads above see nothing there. These guides read what
# Focalized UI draws and change every one of the nine settings.
def fujimod_choose(camera, guide, key, label, *, hold=1.5, show_route=True):
    camera.select_menu_item(NOISE_REDUCTION)
    if show_route:
        with guide.step('Choose SHOOTING MENU > HIGH ISO NR', hold=hold):
            pass
    assert gl_menu_style(camera), 'Focalized UI must own the menu'
    assert 'HIGH ISO NR' in gl_shown(camera), gl_shown(camera)
    camera.open_menu_item(NOISE_REDUCTION)
    with guide.step(f'Choose {label}', hold=hold):
        select_choice(camera, key)
        assert camera.menu()['selected_item']['value'] == key
    names = gl_shown(camera)
    guide.report.setdefault('fujimod_choices', {})[label] = names
    assert any(name and name != 'HIGH ISO NR' for name in names), names
    camera.press('menu')
    menu = getattr(camera, 'focalized_ui_menu', None)
    if menu is not None and menu.open(camera.board):
        camera.wait_until(lambda: menu.popup_state(camera.board) is not None
                          and not menu.popup_open(camera.board)
                          and not menu.popup_leaving(camera.board),
                          'the HIGH ISO NR choice list gone after apply',
                          seconds=15, track_frames=False)


def fujimod_view_row(camera, guide, key, label, *, hold=1.5):
    native = camera.inventory.items[camera.symbols[SETTING]]['native']
    selected = camera.menu()['selected_item']
    assert selected and selected['value'] == native['key'], (native['key'], selected)
    with guide.step(f'View HIGH ISO NR showing {label}', hold=hold):
        pass
    shown = gl_shown(camera)
    guide.report.setdefault('fujimod_rows', {})[label] = shown
    assert 'HIGH ISO NR' in shown, shown
    if key in ROW_VALUES:
        assert ROW_VALUES[key] in shown, ('NR row value', label, shown)


def run_fujimod(camera, guide, rows, *, hold=1.5, stay_in_menu=False):
    camera.set_focus_mode('mf')
    lens_for_photographs(camera, rows)
    for key, option, label in rows:
        fujimod_choose(camera, guide, key, label, hold=hold)
        fujimod_view_row(camera, guide, key, label, hold=hold)
        verify = (level_check(key, label, hold=hold) if key in LEVELS else
                  stock_check(key, label, hold=hold, stay_in_menu=stay_in_menu))
        camera.verify_option(SETTING, option, verify)


def run_fujimod_hero(camera, guide):
    """Commit every row and check the NR OFF still against the stock dither flags."""
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    for index, (key, option, label) in enumerate(ROWS):
        fujimod_choose(camera, guide, key, label, hold=0.4, show_route=not index)
        if key == OFF:
            def verify(camera, guide, key=key, label=label):
                camera.return_to_shooting()
                with guide.step(f'{label} is applied in REC', hold=0.4):
                    assert_mod_level(camera, key, label)
                photo = camera.take_photo()
                with guide.step('Save the NR OFF photograph', hold=0.4):
                    assert_still_engine(camera, key, label)  # NR OFF must preserve both stock enable bits
                guide.report.setdefault('still_engine', {})[label] = {'photo': photo['path']}
        elif key in LEVELS:
            def verify(camera, guide, key=key, label=label):
                fujimod_view_row(camera, guide, key, label, hold=0.4)
                assert_mod_level(camera, key, label)
        else:
            verify = stock_check(key, label, hold=0.4, stay_in_menu=True)
        camera.verify_option(SETTING, option, verify)


# Focalized UI draws the FUJIMOD menu these guides read; a build without it
# (x100t-111) offers no Focalized UI-rendered menu, so the guides are gated out
# rather than asserting 'Focalized UI must own the menu'.
@needs_built('focalized-ui')
@walkthrough('Select every stock HIGH ISO NR choice in the FUJIMOD menu')
def stock_choices_fujimod(camera, guide):
    # The four extra levels have their own photographic guides below, which
    # keeps each guide under the 60 CPU-second limit.
    run_fujimod(camera, guide, tuple(item for item in ROWS if item[0] not in LEVELS))


@needs_built('focalized-ui')
@walkthrough('Take a LUMA NR OFF photograph in the FUJIMOD menu')
def luma_off_fujimod(camera, guide):
    run_fujimod(camera, guide, row(6))


@needs_built('focalized-ui')
@walkthrough('Take a COLOR NR LOW photograph in the FUJIMOD menu')
def color_low_fujimod(camera, guide):
    run_fujimod(camera, guide, row(7))


@needs_built('focalized-ui')
@walkthrough('Take a SPECKLE NR ONLY photograph in the FUJIMOD menu')
def speckle_fujimod(camera, guide):
    run_fujimod(camera, guide, row(8))


@needs_built('focalized-ui')
@walkthrough('Take an NR OFF photograph in the FUJIMOD menu')
def nr_off_fujimod(camera, guide):
    run_fujimod(camera, guide, row(9))
