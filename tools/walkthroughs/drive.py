"""Burst drive through native input: select CONTINUOUS in the DRIVE menu
(Focalized UI's DRIVE picker where a build has one, else the stock DRIVE menu)
and hold the shutter until the burst is on the drained card.

The DRIVE key opens the stock drive node (UI_SETP_CONTINUOUS) on one of its
rows' children; its row keyed CONTINUOUS opens the burst child. Selecting it
sets ui_input_settings.cont_mode (eContMode: X70 +0x10, X30 +0xc) to 1.
"""

from tools.walkthroughs.card_json import card_json
from functools import cache

# Bodies whose stock continuous-drive setting is not located: no guide can select or check a burst there, and
# lib/still-passes does not know a burst frame from a single one (their target headers define no
# XPP_STILL_DRIVE_CONTINUOUS). A located setting removes the body here and defines it there.
BURST_UNLOCATED = ('xt20-211', 'xt2-441')

CONTINUOUS = 1
SINGLE_FRAME = 0x26a
GENERATED_SCENES = 'ui-scene-names.generated.json'


def burst_offered():
    """Whether guides can shoot a burst on the walkthrough target; guides that need one exist only then."""
    from tools.walkthroughs.target import firmware_id
    return firmware_id() not in BURST_UNLOCATED


@cache
def stock_scene(firmware_id, name):
    """The firmware's number for a stock scene. Bodies number their scenes
    differently: the DRIVE menu is 0xef on X70 1.10 and 0xed on X-E2 4.11."""
    from tools import firmware_registry as registry
    from tools.bringup.catalog_files import catalog_path
    path = catalog_path(registry.load(firmware_id)) / GENERATED_SCENES
    return card_json(path.read_text())['ui_scene_names'][name]


@cache
def _drive_target(firmware_id):
    from pathlib import Path
    target = Path(__file__).parents[2] / 'decomp/mods/targets' / f'{firmware_id}.json'
    return card_json(target.read_text())


def drive_menu_id(firmware_id):
    """The stock DRIVE tree's menu id, the target's drive_menu_root: X70, X-E2
    and X-E2S 0x80, X100T 0x77."""
    return int(_drive_target(firmware_id).get('drive_menu_root', '0x80'), 0)


def drive_sidebar_centred(firmware_id):
    """Whether the target's DRIVE renderer centres its sidebar rows (drive_sidebar_centred)."""
    return bool(_drive_target(firmware_id).get('drive_sidebar_centred', False))


def drive_setting_id(firmware_id):
    """Stock DRIVE's setting (UI_SETP_CONTINUOUS), the target's drive_setting:
    X70 0x268, X100T 0x248."""
    return int(_drive_target(firmware_id).get('drive_setting', '0x268'), 0)


def drive_menu_open(camera):
    """The stock DRIVE menu is on screen with its cursor active."""
    return (camera.render_probe()['current_page'] == stock_scene(camera.catalog.firmware_id, 'UILIB_SUB_SCR_DRVMENU')
            and camera.menu()['menu_id'] == drive_menu_id(camera.catalog.firmware_id)
            and camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']))


def open_drive_menu(camera, description='native DRIVE', seconds=30):
    """Press DRIVE and wait for the stock DRIVE menu."""
    camera.press('drive')
    camera.wait_until(lambda: drive_menu_open(camera), description, seconds=seconds)


def focal_drive_picker(camera):
    """Focalized UI's DRIVE picker replaces the stock DRIVE menu."""
    from tools.walkthroughs.menu_frames import gl_menu_style
    return 'Focalized_openDriveShortcut' in camera.symbols and gl_menu_style(camera)


def open_focal_drive(camera):
    """Press DRIVE and wait for Focalized UI's DRIVE picker."""
    from tools.walkthroughs.menu_frames import gl_shown
    camera.return_to_shooting()
    ui = camera.focalized_ui_menu
    camera.press('drive', navigation=True, capture=False)
    camera.wait_until(lambda: ui.popup_state(camera.board) == 'open'
                      and gl_shown(camera, title=True) == ['DRIVE'],
                      'FocalUI DRIVE picker')


def choose_focal_drive(camera, key, accepted, description):
    """Open Focalized UI's DRIVE picker, select `key` and accept it."""
    from tools.walkthroughs.navigation import select_value
    open_focal_drive(camera)
    select_value(camera, key)
    ui = camera.focalized_ui_menu
    camera.press_and_wait('menu', lambda: ui.closed(camera.board) and accepted(), description)


def _stock_drive_rows(camera, pointer):
    from emulator.viewer.stock_menu import descriptor
    return descriptor(camera.board.read_memory, pointer, camera.catalog.menu_layout,
                      root_count=camera.catalog.data['menus']['root_count'])['raw_items']


def _select_focal_burst(camera, guide, rate):
    """CONTINUOUS in Focalized UI's DRIVE picker: RIGHT and LEFT on its row
    step the burst rate through the stock burst child's rows, MENU applies."""
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.input_settings import input_setting
    from tools.walkthroughs.navigation import select_value
    from tools.walkthroughs.target import stock_setting_ids
    setting = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_CONTINUOUS_FPS']

    def current():
        return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)

    root = camera.word(camera.symbols['menu_tree_roots'] + 4 * drive_menu_id(camera.catalog.firmware_id))
    burst, = (row['child_pointer'] for row in _stock_drive_rows(camera, root) if row['value'] == CONTINUOUS)
    rates = [row['value'] for row in _stock_drive_rows(camera, burst)]
    ui = camera.focalized_ui_menu

    def label():
        page = ui.snapshot(camera.board, any_phase=True)
        return bytes(page.popup_focused_label.utf8) if page and page.popup_open else b''

    with guide.step('Select burst drive'):
        open_focal_drive(camera)
        select_value(camera, CONTINUOUS)
        if rate is not None:
            steps = rates.index(rate) - rates.index(current())
            for _ in range(abs(steps)):
                before = label()
                camera.press('right' if steps > 0 else 'left', navigation=True, capture=False)
                camera.wait_until(lambda: label() not in (b'', before), 'the burst rate changes')
        camera.press_and_wait('menu', lambda: ui.closed(camera.board)
                              and input_setting(camera, 'cont_mode') == CONTINUOUS,
                              'CONTINUOUS accepted and DRIVE closed')
        camera.return_to_shooting()
        value = current()
        assert rate is None or value == rate, (rate, value, rates)
    return dict(value=value, rates=rates, setting_id=setting)


def select_burst_drive(camera, guide, *, rate=None):
    """Native DRIVE key and menu navigation; returns the selected item, with
    `rates` (the burst child's rate values in row order) and the child's
    `setting_id`.

    The selected CONTINUOUS row lists its burst child's rates; RIGHT enters
    the child, and DRIVE opens there when the drive is already CONTINUOUS.
    With `rate`, RIGHT/LEFT move the child's cursor to that rate's row. MENU
    commits."""
    from emulator.viewer.stock_menu import descriptor
    if focal_drive_picker(camera):
        return _select_focal_burst(camera, guide, rate)
    if hasattr(camera, 'select_drive'):
        # A camera with a catalog drive route (XP5) keeps its own DRIVE key and list.
        if rate is not None:
            raise ValueError('A catalog drive route has no burst rates to choose')
        with guide.step('Select burst drive'):
            return camera.select_drive('burst_high')
    with guide.step('Select burst drive'):
        camera.press('drive', navigation=True)
        menu = camera.menu()
        drive = menu['parent_pointer'] or menu['pointer']
        rows = descriptor(camera.board.read_memory, drive, camera.catalog.menu_layout,
                          root_count=camera.catalog.data['menus']['root_count'])['raw_items']
        burst, = (row['child_pointer'] for row in rows if row['value'] == CONTINUOUS)
        rates = [row['value'] for row in descriptor(camera.board.read_memory, burst, camera.catalog.menu_layout,
                                                    root_count=camera.catalog.data['menus']['root_count'])['raw_items']]
        if menu['pointer'] != burst:
            if menu['parent_pointer']:
                camera.press('left', navigation=True)
            camera.until('down', lambda menu: menu['pointer'] == burst, 16)
            camera.press('right', navigation=True)
        if rate is not None:
            want = rates.index(rate)
            camera.until('right' if want > camera.menu()['cursor'] else 'left',
                         lambda menu: menu['pointer'] == burst and menu['cursor'] == want, len(rates))
        menu = camera.menu()
        choice = dict(menu['selected_item'], rates=rates, setting_id=menu['setting_id'])
        camera.press('menu')
        camera.return_to_shooting()
    return choice


def hold_burst(camera, guide, frames):
    """Hold the shutter until the burst starts `frames` stills, then release
    and wait for one new photo per still START on the drained card. Bodies
    burst at their own rates, and a body can commit one more frame before
    the release reaches it. The photos are saved while stock still reviews the
    burst, so this ends once the camera is back at shooting. Returns the new
    photo paths."""
    with guide.step('Hold the shutter in burst'):
        photo = camera.take_photo(expected_count=frames, hold_frames=frames)
        camera.return_to_shooting()
    return [row['path'] for row in photo['photos']]


def select_single_drive(camera, guide):
    """Return to single-frame drive through the DRIVE menu."""
    from emulator.viewer.stock_menu import descriptor
    if focal_drive_picker(camera):
        from tools.walkthroughs.input_settings import input_setting
        with guide.step('Return to single-frame shooting'):
            choose_focal_drive(camera, 0, lambda: input_setting(camera, 'cont_mode') == 0,
                               'single frame accepted and DRIVE closed')
            camera.return_to_shooting()
        return
    if hasattr(camera, 'select_drive'):
        with guide.step('Return to single-frame shooting'):
            return camera.select_drive('single')
    with guide.step('Return to single-frame shooting'):
        camera.press('drive', navigation=True)
        menu = camera.menu()
        drive = menu['parent_pointer'] or menu['pointer']
        layout = camera.catalog.menu_layout
        roots = camera.catalog.data['menus']['root_count']
        rows = descriptor(camera.board.read_memory, drive, layout, root_count=roots)['raw_items']
        children = [descriptor(camera.board.read_memory, row['child_pointer'], layout,
                               root_count=roots) for row in rows if row['child_pointer']]
        assert any(child['setting_id'] == SINGLE_FRAME for child in children), (drive, children)
        if menu['parent_pointer']:
            camera.press('left', navigation=True)
        camera.until('down', lambda current: current['setting_id'] == SINGLE_FRAME, 16)
        camera.press('menu')
        camera.return_to_shooting()
