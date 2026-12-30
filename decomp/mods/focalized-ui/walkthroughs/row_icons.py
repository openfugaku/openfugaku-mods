"""Every top-level SHOOTING MENU and SET-UP row draws an icon, as stock's do,
in every drive mode and film that shows a conditional row. The greyed
exposure row that names the mode (PROGRAM AE, ...) keeps SCENE POSITION's
glyph. RAW CONVERSION's and SCREEN SET-UP's rows draw none, as stock's."""
from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.model import MenuActionKind
from tools.walkthroughs.applicability import needs, needs_linked
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.per_theme import in_stock_style

from .hero import _page_text, _page_title, _screen_rows, _wait_focalized_ui_page
from .menu_walk import SHOOTING_TABS, _select_tab
from .hero import SECTIONED_MENU

# Every guide here walks the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)

ADV = 15                    # DRIVE row value of ADV
MULTIPLE_EXPOSURE = 1       # its MULTIPLE EXPOSURE child
ACROS = 20                  # native film value
FILM_ICONS = ref(menu='film_icons_item')
ALL_FILMS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})


def _view(camera, guide, items):
    """Focus each row, so the evidence shows its icon."""
    from tools.walkthroughs.menu_labels import select_reference
    # INTERVAL PRIORITY MODE and EXPOSURE SMOOTHING exist on the X-E2S only.
    for item in (item for item in items if item in camera.symbols):
        with guide.step(f'View {item}'):
            select_reference(camera, ref(menu=item))
        camera.return_to_shooting()


def _iconless(camera, guide, target, shown):
    """Labels of the menu's rows that draw no icon; `shown` collects every
    row label. One tab's list holds every tab of its menu."""
    if target is not None:
        page, title = _select_tab(camera, guide, target)
    else:   # the menu reopens on its last row; its list holds every tab
        with guide.step('Open SHOOTING MENU'):
            camera.press('menu', navigation=True, capture=False)
            page = _wait_focalized_ui_page(camera, 'the SHOOTING MENU', lambda current:
                _page_title(current) == 'SHOOTING MENU' and current.item_count > 0)
        title = 'SHOOTING MENU'
    rows = _screen_rows(camera, page)
    camera.return_to_shooting()
    labels = []
    shown.update(_page_text(row.label.utf8) for row in rows)
    for row in rows:
        if row.action_kind == MenuActionKind.HEADING or row.icon_role or row.icon_glyph or row.icon_vector:
            continue
        labels.append(_page_text(row.label.utf8))
    return title, labels


def _check(camera, guide, targets, state, shown):
    missing = {}
    for target in targets:
        title, labels = _iconless(camera, guide, target, shown)
        if labels:
            missing[title] = labels
    guide.report.setdefault('iconless_rows', {})[state] = missing
    return missing


@walkthrough('Show an icon on every SHOOTING MENU and SET-UP row', role='test', feature='focalized_ui')
def every_row(camera, guide):
    missing = _check(camera, guide, (0, SHOOTING_TABS), 'default', set())
    _view(camera, guide, ('matte_item', 'interval_priority_item', 'interval_smoothing_item',
                          'smooth_skin_item', 'hdmi_rec_behavior_item'))
    assert not missing, missing


def _stock_drive_modes(camera):
    """Each mode of stock's DRIVE menu: its name here and what selects it."""
    from emulator.viewer.stock_menu import descriptor
    camera.press('drive', navigation=True)
    menu = camera.menu()
    drive = menu['parent_pointer'] or menu['pointer']
    rows = descriptor(camera.board.read_memory, drive, camera.catalog.menu_layout,
                      root_count=camera.catalog.data['menus']['root_count'])['raw_items']
    camera.return_to_shooting()
    modes = {}
    for row in rows:
        if row['child_pointer']:
            for child in ((None, MULTIPLE_EXPOSURE) if row['value'] == ADV else (None,)):
                modes[f"DRIVE {row['value']}" + ('' if child is None else f'/{child}')] = (row['child_pointer'], child)
    return modes


def _select_stock_drive(camera, guide, name, choice):
    pointer, child = choice
    with guide.step(f'Select {name}'):
        camera.press('drive', navigation=True)
        if camera.menu()['parent_pointer']:
            camera.press('left', navigation=True)
        camera.until('down', lambda menu: menu['pointer'] == pointer, 16)
        if child is not None:
            camera.press('right', navigation=True)
            camera.until('up' if camera.menu()['cursor'] > child else 'down',
                         lambda menu: menu['cursor'] == child, 8)
        camera.press('menu')
        camera.return_to_shooting()


def _close_drive(camera, key):
    from .menu_walk import _press_camera_contact
    _press_camera_contact(camera, key)
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                      'the DRIVE picker closes', seconds=6, track_frames=False)


def _picker_modes(keys):
    """One picker key for each DRIVE mode, and ADV's MULTIPLE EXPOSURE. A mode
    with choices of its own (ADV's filters, SOFTWARE ND) lists one key per
    choice, with the mode in the upper half."""
    modes = {}
    for key in keys:
        modes.setdefault(f'DRIVE {key >> 16 or key}', key)
    exposure = ADV << 16 | MULTIPLE_EXPOSURE
    assert exposure in keys, ('MULTIPLE EXPOSURE is not listed', keys)
    modes[f'DRIVE {ADV}/{MULTIPLE_EXPOSURE}'] = exposure
    return modes


def _focal_drive_modes(camera):
    """The same for Focalized UI's DRIVE picker, which has no stock menu behind it."""
    from .shooting_menu import _open_drive
    camera.return_to_shooting()
    _open_drive(camera)
    seen = camera.focalized_ui_menu.observed(camera.board)
    keys = list(seen.option_keys[:seen.options_listed])
    _close_drive(camera, 'back')
    return _picker_modes(keys)


def _software_nd_settled(camera):
    """SOFTWARE ND takes and returns the capture settings after DRIVE closes, and resumes after BACK."""
    control = camera.symbols.get('software_nd_control')
    if control:
        camera.wait_until(lambda: camera.word(control + 8) == 0 and camera.word('software_nd_context') == 0,
                          'SOFTWARE ND holds or has returned the capture settings', seconds=20, track_frames=False)


def _check_software_nd(camera, name, key):
    """The menu check that follows runs with SOFTWARE ND on in its own mode, and off in every other."""
    if 'software_nd_drive_mode' in camera.symbols:
        from emulator.testbed.guest_calls import guest_call
        mode = guest_call(camera.board, camera.symbols['x70_drive_virtual_key'],
                          camera.symbols['software_nd_drive_mode'])
        selected = camera.word(camera.symbols['software_nd_control'])
        assert selected == (key >> 16 == mode), (name, 'SOFTWARE ND selected', selected)


def _select_focal_drive(camera, guide, name, key):
    from .shooting_menu import _focus_popup_option, _open_drive
    with guide.step(f'Select {name}'):
        _open_drive(camera)
        _focus_popup_option(camera, key)
        _close_drive(camera, 'ok')
        _software_nd_settled(camera)
        _open_drive(camera)
        current = camera.focalized_ui_menu.observed(camera.board).picker_current
        assert current == key, (name, key, current)
        _close_drive(camera, 'back')
        _software_nd_settled(camera)
        camera.return_to_shooting()
        _check_software_nd(camera, name, key)


@walkthrough('Show an icon on every SHOOTING MENU row in each DRIVE mode', role='test', feature='focalized_ui')
def drive_rows(camera, guide):
    from tools.walkthroughs.drive import focal_drive_picker
    modes, select = ((_focal_drive_modes, _select_focal_drive) if focal_drive_picker(camera)
                     else (_stock_drive_modes, _select_stock_drive))
    if 'software_nd_drive_mode' in camera.symbols:
        from importlib import import_module
        # With the shutter dial at A, SOFTWARE ND ends once DRIVE closes.
        import_module('decomp.mods.software-nd.walkthroughs.controls').select_one_second(camera)
    missing, shown = {}, set()
    for state, choice in modes(camera).items():
        select(camera, guide, state, choice)
        found = _check(camera, guide, (0,), state, shown)
        if found:
            missing[state] = found
    conditional = {'AE BKT SETTING', 'FILM SIMULATION BKT'}
    assert conditional <= shown, ('rows the DRIVE modes did not show', conditional - shown)
    assert not missing, missing


@ALL_FILMS
@walkthrough('Show an icon on every SHOOTING MENU row with ACROS', role='test', feature='focalized_ui')
def acros_rows(camera, guide):
    from tools.walkthroughs.films.catalog import catalog
    from .live_picker import move_to
    from .submenu_types import FILM_SIMULATION, _press_picker_key

    film = next(film for film in catalog(camera).films if film.value == ACROS)
    camera.open_menu_item(FILM_SIMULATION)
    with guide.step('Choose ACROS'):
        move_to(camera, [row['value'] for row in camera.menu()['raw_items']].index(film.key))
    _press_picker_key(camera, 'ok', 'the menu after FILM SIMULATION', lambda page: not page.popup_open)
    from tools.walkthroughs.films.selection import selected_film
    assert selected_film(camera) == ACROS, selected_film(camera)
    camera.return_to_shooting()
    shown = set()
    missing = _check(camera, guide, (None,), 'ACROS', shown)
    assert 'MONOCHROMATIC COLOR' in shown, sorted(shown)
    assert not missing, missing


@needs(FILM_ICONS)
@walkthrough('Draw no icon on any SCREEN SET-UP row, as stock draws none', role='test', feature='focalized_ui')
def screen_setup_rows(camera, guide):
    from tools.walkthroughs.menu_labels import select_reference
    with guide.step('View FILM ICONS'):
        select_reference(camera, FILM_ICONS)
    page = _wait_focalized_ui_page(camera, 'SCREEN SET-UP', lambda current:
        _page_title(current) == 'SCREEN SET-UP' and current.item_count > 0)
    rows = _screen_rows(camera, page)
    labels = [_page_text(row.label.utf8) for row in rows]
    guide.report['screen_setup_rows'] = labels
    assert 'FILM ICONS' in labels, labels
    with_icons = [label for label, row in zip(labels, rows)
                  if row.icon_role or row.icon_glyph or row.icon_vector]
    assert not with_icons, with_icons


# Where the body's stock RAW scene is not recorded, the menu opens stock's page.
@needs_linked('Focalized_rawMenuRow')
@still_capture_inputs
@walkthrough('Draw no icon on any RAW CONVERSION row, as stock draws none',
             role='test', feature='focalized_ui')
def raw_conversion_rows(camera, guide):
    from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
    from .pc_save import _press_camera_contact, _select_row

    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.enter_playback(camera.take_photo())
    with guide.step('Open PLAYBACK MENU > RAW CONVERSION'):
        _press_camera_contact(camera, 'menu')
        root = _wait_focalized_ui_page(camera, 'the PLAYBACK MENU', lambda page: page.depth == 1)
        _select_row(camera, root, 'RAW CONVERSION')
        page = _wait_focalized_ui_page(camera, 'RAW CONVERSION', lambda current:
            _page_title(current) == 'RAW CONVERSION' and current.item_count > 0, settle=True)
    rows = _screen_rows(camera, page)
    labels = [_page_text(row.label.utf8) for row in rows]
    guide.report['raw_conversion_rows'] = labels
    # FujiMod's rows, wherever this build links their mods.
    added = {label for symbol, label in (('film_grain_raw_item', 'GRAIN EFFECT'),
                                         ('clarity_raw_item', 'CLARITY'),
                                         ('smooth_skin_raw_item', 'SMOOTH SKIN EFFECT'))
             if symbol in camera.symbols}
    assert added <= set(labels), ('added rows missing', added - set(labels), labels)
    # Focus each row through the last added one; it moves past greyed rows (DYNAMIC RANGE).
    last = max((labels.index(label) for label in added), default=0)
    while page.focused < last:
        previous = page.focused
        _press_camera_contact(camera, 'down')
        page = _wait_focalized_ui_page(camera, 'the next RAW CONVERSION row', lambda current:
            current.focused > previous)
        with guide.step(f'View {labels[page.focused]}'):
            pass
    with_icons = [label for label, row in zip(labels, rows)
                  if row.icon_role or row.icon_glyph or row.icon_vector]
    assert not with_icons, with_icons


TEXT_RESOURCE_MAGIC = 0x58545852     # lib/resources x70_text_resource "RXTX"
TEXT_ROW_PLAIN = 3                   # X70_TEXT_ROW_PLAIN: a list without an icon column


@in_stock_style
@still_capture_inputs
@walkthrough('Draw no icon over the labels of the stock-drawn RAW CONVERSION rows',
             role='test', feature='focalized_ui')
def stock_raw_conversion_rows(camera, guide):
    from struct import unpack
    from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality

    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.enter_playback(camera.take_photo())
    node = camera.symbols['ui_raw_conversion_node']
    camera.press('menu', navigation=True)
    with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
        camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == node, 20)
    camera.press('right', navigation=True)
    menu = camera.menu()
    assert menu['pointer'] == node, hex(menu['pointer'])
    words = camera.catalog.menu_layout.caption_words
    added = {}
    for row in menu['raw_items']:
        resource = camera.word(menu['handlers_pointer'] + row['index'] * words * 4)
        magic, _, _, icon, _, row_label = unpack('<4I2h', camera.board.read_memory(resource, 20, 0))
        if magic == TEXT_RESOURCE_MAGIC:
            added[row['value']] = (icon, row_label)
    for _ in range(len(menu['raw_items'])):
        with guide.step(f"View row {camera.menu()['cursor'] + 1}"):
            pass
        cursor = camera.menu()['cursor']
        camera.press('down', navigation=True)
        if camera.menu()['cursor'] < cursor:
            break
    guide.report['stock_raw_conversion_rows'] = {hex(key): value for key, value in added.items()}
    assert len(added) >= sum(symbol in camera.symbols for symbol in
                             ('film_grain_raw_item', 'clarity_raw_item', 'smooth_skin_raw_item')), added
    assert all(icon == 0 and label == TEXT_ROW_PLAIN for icon, label in added.values()), added
