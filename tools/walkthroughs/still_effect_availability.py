"""Assert still-effect row availability on the menu currently shown."""

from fujimod.walkthroughs import ref
from tools.walkthroughs.drive import select_burst_drive
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.target import stock_setting_row


def quality_row(camera):
    """The SHOOTING MENU's IMAGE QUALITY row: its key is per body (X-E2S 0x3d, X100T 0x41)."""
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY', firmware=camera.catalog.firmware_id)


def choose_capture_quality(camera, guide, label, key, raw_mode):
    quality = quality_row(camera)
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step(f'Choose {label}'):
        select_choice(camera, key)
    camera.press('menu')
    assert input_setting(camera, 'ccd_raw') == raw_mode


def assert_capture_modes(camera, guide, labels, *, image_effects=False, page=None,
                         raw_jpeg_enabled=True, raw_only_enabled=False):
    """`page` names the lib/menu page a stock-owned menu lists the rows on
    (Focalized UI lists them inline); image_effects is the effects page. Burst
    frames get every effect a single frame gets, so continuous drive leaves the rows enabled."""
    page = 'film_effects_item' if image_effects else page
    expected = (
        ('FINE+RAW', 2, 2, raw_jpeg_enabled),
        ('RAW', 4, 1, raw_only_enabled),
    )
    for label, key, raw_mode, enabled in expected:
        choose_capture_quality(camera, guide, label, key, raw_mode)
        with guide.step(f'View {", ".join(labels)} with {label} selected'):
            _show_rows(camera, labels, page=page, disabled=not enabled)
        camera.return_to_shooting()

    choose_capture_quality(camera, guide, 'FINE', 0, 0)
    # DRIVE opens the drive menu from shooting, not from an open menu.
    camera.return_to_shooting()
    select_burst_drive(camera, guide)
    assert input_setting(camera, 'cont_mode') == 1
    with guide.step(f'View {", ".join(labels)} in continuous drive'):
        _show_rows(camera, labels, page=page, disabled=False)
    camera.return_to_shooting()


def _show_rows(camera, labels, *, page, disabled):
    camera.shooting_menu()
    if page and camera.menu()['owner'] != 'focalized-ui':
        effects_page = ref(menu=page)
        key = camera.inventory.items[camera.symbols[page]]['key']
        try:
            camera.select_menu_item(effects_page)
        except ValueError:
            # Selection refuses a disabled row; it has reached the page that lists it.
            pass
        menu = camera.menu()
        statuses = [status for row, status in zip(menu['raw_items'], menu['item_statuses'])
                    if row['value'] == key]
        if len(statuses) != 1:
            raise AssertionError(('The page row is not listed once', page, statuses))
        status, = statuses
        if status == 2:
            # A stock-owned menu disables the whole page when none of its
            # effects applies (RAW only): its rows are unavailable with it.
            assert disabled, 'The effects page is disabled where its effects apply'
            return
        camera.open_menu_item(effects_page)
    if disabled:
        assert_rows_disabled(camera, labels)
    else:
        assert_rows_enabled(camera, labels)


def assert_rows_disabled(camera, labels):
    _assert_rows(camera, labels, disabled=True)


def assert_rows_enabled(camera, labels):
    _assert_rows(camera, labels, disabled=False)


def _assert_rows(camera, labels, *, disabled):
    expected = tuple(labels)
    if not expected or len(set(expected)) != len(expected):
        raise ValueError('Still-effect labels must be a nonempty unique sequence')

    menu = camera.menu()
    items = menu['raw_items']
    statuses = menu['item_statuses']
    if len(items) != len(statuses):
        raise AssertionError(('Menu rows and statuses differ in length', len(items), len(statuses)))

    found = {}
    for index, status in enumerate(statuses):
        if status == 3:
            continue
        try:
            row = menu_row(camera, index)
        except ValueError as error:
            # A stock-owned menu (no Focalized UI) names only the rows lib/menu
            # adds; its own rows are not still effects.
            if menu['owner'] == 'focalized-ui' or 'lib/menu item' not in str(error):
                raise
            continue
        label = row.get('label')
        if label in expected:
            if label in found:
                raise AssertionError(('Still-effect row appears more than once', label))
            found[label] = status == 2

    missing = set(expected) - found.keys()
    if missing:
        raise AssertionError(('Still-effect rows are missing from the current menu', sorted(missing)))

    wrong = {label: found[label] for label in expected if found[label] is not disabled}
    if wrong:
        state = 'disabled' if disabled else 'enabled'
        raise AssertionError((f'Still-effect rows are not {state}', wrong))
