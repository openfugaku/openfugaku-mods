"""A shutter half-press from stock menus and recipe cards shows REC and stays there.

shutter.py covers each mod menu item. This adds the stock lists, popups and
SET-UP submenus that mod rows sit beside, and the recipe pages, which open
over the SHOOTING MENU. On the camera, a half-press on such a card left stock's
SOUND SET-UP drawn over live view: the menu closed, but stock redrew the card's
borrowed scene. Each case checks the menu, the UI mode and the displayed scene
right after the release and again after a settle period.
"""
from fujimod.walkthroughs import walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.target import compiled_menu_items, stock_setting_opener, stock_setting_row
from decomp.mods.recipes.walkthroughs._fixtures import LIBRARY_CARD, WRITABLE_CARD
from decomp.mods.recipes.walkthroughs._helpers import action, choose_row, open_library, open_root, wait_card

# Stock rows by the setting they open; keys and submenu codes differ per body.
NOISE_REDUCTION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR')
IMAGE_QUALITY = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY')
FILM_SIMULATION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_FILM_SIM')
SOUND_FLASH = stock_setting_row('ui_setup_menu_node', 'UI_SETP_MANNER_MODE')
SOUND_SETUP = stock_setting_row('ui_setup_menu_node', 'UI_SETP_SOUND')
SCREEN_SETUP = stock_setting_row('ui_setup_menu_node', 'UI_SETP_REC_SHOW')
DISP_CUSTOM = stock_setting_opener('UI_SETP_LCD_CUSTOM')
SETTLE_SECONDS = 1.0
HOLD_SECONDS = 1.5


def _open(item):
    def setup(camera, guide):
        with guide.step(t'Choose {item.path()}'):
            camera.select_menu_item(item)
        camera.open_menu_item(item)
    return setup


def _select(item):
    def setup(camera, guide):
        with guide.step(t'Choose {item.path()}'):
            camera.select_menu_item(item)
    return setup


def _recipe_list(camera, guide):
    wait_card(camera, count=7)
    open_root(camera, guide)


def _recipe_actions(camera, guide):
    wait_card(camera, count=10)
    open_root(camera, guide)
    open_library(camera, guide, 0)


def _save_current(camera, guide):
    wait_card(camera, count=7)
    open_root(camera, guide)
    action(camera, guide, 'recipes_root_save_new')
    with guide.step('Choose C1'):
        choose_row(camera, 1)
        camera.press('menu')


def _wait(camera, seconds, description):
    until = camera.board.virtual_ticks + int(seconds*TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= until, description,
                      seconds=seconds + 1, until_tick=until)


def _held_half_press(camera):
    # S1 held while the photographer waits for focus, then released.
    stage = camera._shutter_stages()
    with camera.guide.action(), camera._input():
        stage('half_press')
        try:
            _wait(camera, HOLD_SECONDS, 'held half-press')
        finally:
            stage('released')


def _assert_shooting(camera, name, when):
    record = camera.catalog.modes['record']
    mode = camera.session.sample(False)['ui']['mode']
    page = camera.render_probe()['current_page']
    assert not camera.menu_is_open(), f'{name}: a menu is open {when} the half-press'
    assert mode == record, f'{name}: UI mode {mode} {when} the half-press; expected REC {record}'
    assert camera.shooting_display(), f'{name}: scene {page:#x} is displayed {when} the half-press'


def _case(name, setup, files=None, held=False):
    @walkthrough(f'Half-press the shutter in {name}', role='test')
    def half_press(camera, guide):
        setup(camera, guide)
        with guide.step('Hold the shutter halfway, then release' if held else 'Half-press the shutter'):
            _held_half_press(camera) if held else camera.half_press_shutter()
            # Stock closes its menu scene (0x8b) onto the shooting page up to
            # ~0.3 s after the release. half_press_shutter() settles on the
            # located screen, which reports REC before that scene switch, so
            # give the switch its window before reading what the release left
            # displayed.
            camera.wait_until(camera.shooting_display, 'shooting page after the half-press', seconds=1)
        _assert_shooting(camera, name, 'right after')
        with guide.step(f'{SETTLE_SECONDS:g} s later'):
            _wait(camera, SETTLE_SECONDS, 'settle after the half-press')
        _assert_shooting(camera, name, f'{SETTLE_SECONDS:g} s after')
    half_press.walkthrough_factory = True
    return card_files(files)(half_press) if files is not None else half_press


shooting_list = _case('the SHOOTING MENU list', _select(NOISE_REDUCTION))
noise_reduction_popup = _case('the NOISE REDUCTION popup', _open(NOISE_REDUCTION))
image_quality_popup = _case('the IMAGE QUALITY popup', _open(IMAGE_QUALITY))
film_simulation_picker = _case('the FILM SIMULATION picker', _open(FILM_SIMULATION))
sound_flash_popup = _case('the SOUND & FLASH popup', _open(SOUND_FLASH))
sound_setup_submenu = _case('the SOUND SET-UP submenu', _open(SOUND_SETUP))
screen_setup_submenu = _case('the SCREEN SET-UP submenu', _open(SCREEN_SETUP))
disp_custom_submenu = _case('the DISP. CUSTOM SETTING submenu', _open(DISP_CUSTOM))
_compiled = compiled_menu_items()
if _compiled is None or 'recipes_edit_save' in _compiled:
    recipes_list = _case('the RECIPES list', _recipe_list, WRITABLE_CARD)
    recipe_actions = _case('a RECIPE page', _recipe_actions, LIBRARY_CARD)
    recipe_actions_held = _case('a RECIPE page, held', _recipe_actions, LIBRARY_CARD, held=True)
    save_current_confirmation = _case('the SAVE CURRENT SETTINGS confirmation', _save_current, WRITABLE_CARD)
