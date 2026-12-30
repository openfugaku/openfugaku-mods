"""Native priority choices, stock availability, row locks and retained-card boot."""
from tools.walkthroughs.card_json import card_json
import importlib.util
from pathlib import Path

from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.per_theme import for_each_theme
from tools.emulator.prepare.card import CardBusy, CardFiles, InvalidFile
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import fixed_iso_exposure
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.stock_settings import shooting_row, value

PRIORITY = ref(menu='d_range_priority_item')
# FM_D_RANGE_PRIORITY_DR_PAGE: SHOOTING MENU's DYNAMIC RANGE row is a page
# holding stock DYNAMIC RANGE (key 1) and D RANGE PRIORITY (key 2).
PAGE = 'dynamic_range_page_item'


# The body's DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE settings and their
# ui_input_settings fields (X70 rows 0x18/0x1d/0x1e; other bodies differ).
SETTINGS = ('UI_SETP_DRANGE', 'UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW')
FIELDS = ('drange', 'rec_hight_light', 'rec_shadow')


def rows(camera):
    """The body's DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE row keys."""
    return tuple(shooting_row(camera, name).key for name in SETTINGS)


def dynamic_range(camera):
    return ref(menu='dynamic_range_page__dynamic_range_stock_item') if PAGE in camera.symbols else shooting_row(camera, 'UI_SETP_DRANGE')


def strong_table(camera):
    """The STRONG gain table the build generated for a PROVIA pass on this body (generate.py)."""
    spec = importlib.util.spec_from_file_location('d_range_priority_generate',
                                                  Path(__file__).resolve().parents[2]/'lib/development/exr2/strong-tone/generate.py')
    generate = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generate)
    strong = generate.strong_tables(camera.catalog.firmware_id)[0]
    return strong['tables'][strong['looks'][0]]


def still_gain_table(guide):
    """The 22 H/S gain controls of the last still, FFF44108..130, low half first."""
    words = guide.report['capture_still_registers'][-1][0]
    return [v for i in range(11) for v in (words.get(hex(0xfff44108 + 4*i), 0) & 0x1fff,
                                            words.get(hex(0xfff44108 + 4*i), 0) >> 16 & 0x1fff)]


def stock_curve(camera):
    """PROVIA's stock film curve points at DR400 on this body (the curve is the same at every DR)."""
    import sys
    root = Path(__file__).resolve().parents[4]
    from tools.film_sim_recipes import curve, recipe
    spec = importlib.util.spec_from_file_location('d_range_priority_generate',
                                                  Path(__file__).resolve().parents[2]/'lib/development/exr2/strong-tone/generate.py')
    generate = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generate)
    films = generate.films()
    firmware, cfg = films.stock_film_sources(camera.catalog.firmware_id)
    return list(curve(firmware, recipe(firmware, cfg, 0, 0)['tone_curve_selectors'][0]
                      ['curve_a_by_dr_slot'][3])['points'])


def still_curve(guide):
    """The 28 film-curve points of the last still, FFF44324..358, 14 bits, low half first."""
    words = guide.report['capture_still_registers'][-1][0]
    return [v for i in range(14) for v in (words.get(hex(0xfff44324 + 4*i), 0) & 0x3fff,
                                            words.get(hex(0xfff44324 + 4*i), 0) >> 16 & 0x3fff)]


def statuses_of(camera):
    menu = camera.menu()
    return row_statuses(menu)
NAMES = ('OFF', 'AUTO', 'WEAK', 'STRONG')


def stock(camera):
    if getattr(camera, 'menu_graph', None) is not None:
        # Read the current values as stock reports them on entry to each
        # native popup. The body's locked values are never inferred from the
        # legacy X70 input-settings structure.
        values = []
        camera.return_to_shooting()
        for name in SETTINGS:
            camera.open_menu_item(shooting_row(camera, name))
            values.append(camera.menu()['selected_item']['value'])
            camera.return_to_shooting()
        return tuple(values)
    return tuple(value(camera, name) for name in FIELDS)


def settings_ready(camera):
    """The settings document reached READY (2) or WRITING (3), after a load."""
    # x70_settings_file.io.state follows eight pointer/size words; loads is io word 5.
    base = camera.symbols['d_range_priority_settings'] + 32
    if camera.word(base) < 2 or camera.word(base + 5 * 4) == 0:
        return False
    # The recipes boot catalog refreshes SETTINGS.JSN after its first load,
    # returning the document to READING; wait for that refresh to finish too.
    if 'recipes_status' in camera.symbols:
        status = camera.symbols['recipes_status']
        if camera.word(status) != 0 or camera.word(status + 4) != 1:
            return False
    return True


def wait_priority_ready(camera):
    # Settings I/O requires REC idle. Waiting inside SHOOTING MENU leaves
    # every choice disabled, so stock immediately ascends from the popup.
    # d_range_priority_ready is set in the applied callback, which runs before
    # the document reaches READY; x70_settings_loaded() stays false until then,
    # so wait for the document state too.
    camera.return_to_shooting()
    assert camera.word('d_range_priority_status') == 0, camera.word('d_range_priority_status')
    camera.wait_until(lambda: camera.word('d_range_priority_ready') == 1 and settings_ready(camera),
                      'D RANGE PRIORITY settings loaded in REC', seconds=30)


def open_priority(camera):
    wait_priority_ready(camera)
    open_value(camera, PRIORITY)


def choose(camera, guide, index):
    open_priority(camera)
    choose_current(camera, guide, index)


def choose_current(camera, guide, index):
    """Select a choice on the D RANGE PRIORITY row the menu already shows."""
    with guide.step('D RANGE PRIORITY: ' + NAMES[index]):
        select_value(camera, index)
    camera.press('menu')


def choose_open(camera, guide, index):
    """Select a choice while the shooting menu already shows the row."""
    open_value(camera, PRIORITY)
    choose_current(camera, guide, index)


def saved(camera):
    media = CardFiles.for_board(camera.board)
    tree = media.tree()
    return card_json(media.read('FUJIMOD/SETTINGS.JSN', revision=tree['revision']))


def persisted(camera, mode):
    try:
        return saved(camera).get('d_range_priority', {}).get('mode') == mode
    # A save the menu posted can still be writing the SD card when this polls.
    except (KeyError, FileNotFoundError, CardBusy, InvalidFile):
        return False


def locks(camera, guide, active, *, opened=False):
    """Read the row locks in the open shooting menu, or open it first."""
    if getattr(camera, 'menu_graph', None) is not None:
        from emulator.viewer.xpp.mod_menu import MenuRowUnavailable

        with guide.step('DYNAMIC RANGE and tone rows locked' if active else 'User controls restored'):
            for name in SETTINGS:
                try:
                    camera.select_menu_item(shooting_row(camera, name))
                except MenuRowUnavailable:
                    selectable = False
                else:
                    selectable = True
                assert selectable != active, (name, selectable, active)
        return
    page = PAGE in camera.symbols
    if page:
        select_reference(camera, PRIORITY)
        page_rows = statuses_of(camera)
        with guide.step('DYNAMIC RANGE page: DYNAMIC RANGE locked' if active else 'DYNAMIC RANGE page: DYNAMIC RANGE restored'):
            assert (list(page_rows) == [1, 2] and page_rows[1] == (2 if active else 0)
                    and page_rows[2] == 0), page_rows
        if active:
            camera.press('down', navigation=True)
            assert camera.menu()['selected_item']['value'] == 2, camera.menu()['selected_item']
        select_reference(camera, ref(menu=PAGE))
    elif not opened or not camera.menu_is_open():
        select_reference(camera, PRIORITY)
    statuses = statuses_of(camera)
    dr, highlight, shadow = rows(camera)
    with guide.step('DYNAMIC RANGE and tone rows locked' if active else 'User controls restored'):
        # The DYNAMIC RANGE page row stays open: D RANGE PRIORITY is on it.
        assert statuses[dr] == (0 if page else 2 if active else 0), statuses
        assert statuses[highlight] == (2 if active else 0), statuses
        if 'tone_curve_item' in camera.symbols:
            # The replaced SHADOW TONE row stays hidden in its place, status
            # 3, in stock's list and in the rows Focalized UI publishes.
            assert statuses[shadow] == 3, statuses
        else:
            assert statuses[shadow] == (2 if active else 0), statuses
    # Native traversal skips disabled rows, including the replacement TONE CURVE.
    if active:
        camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] not in (highlight, shadow) + (() if page else (dr,))


def baseline(camera, guide):
    open_value(camera, dynamic_range(camera))
    select_value(camera, 1)  # DR100
    camera.press('menu')
    if 'tone_curve_item' in camera.symbols:
        open_value(camera, ref(menu='tone_curve_item'))
        base = camera.symbols['tone_curve']
        camera.wait_until(lambda: camera.word(base) == 1, 'TONE CURVE editor')
        # With tone-steps built the editor holds signed half units and each
        # press moves 0.5, so +1 is 2 units and takes two presses.
        unit = 2 if 'tone_steps_live_keys' in camera.symbols else 1
        for item, target in ((0, unit), (1, -unit)):
            camera.press('left' if item == 0 else 'right', navigation=True)
            address = base + 8 + item * 4
            for _ in range(4 * unit + 1):
                current = camera.word(address)
                current = current if current < 0x80000000 else current - 0x100000000
                if current == target:
                    break
                camera.press('up' if current < target else 'down')
            else:
                raise AssertionError('Native tone editor did not reach the baseline')
        camera.press('menu')
        camera.wait_until(lambda: camera.word(base) == 0, 'TONE CURVE closed')
    else:
        for name, choice in (('UI_SETP_HIGHLIGHT', 1), ('UI_SETP_SHADOW', 3)):
            open_value(camera, shooting_row(camera, name))
            select_value(camera, choice)
            camera.press('menu')
    camera.return_to_shooting()
    assert stock(camera) == (1, 1, 3), stock(camera)
    with guide.step('User settings: DR100, H +1, S -1'):
        assert stock(camera) == (1, 1, 3)


@still_capture_inputs
@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough('Prepare user settings for D RANGE PRIORITY')
def prepared(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    fixed_iso_exposure(camera, guide, 800)
    baseline(camera, guide)


def verify_value(camera, guide, index):
    original = stock(camera)
    if index == 0:
        # OFF must restore a real snapshot, rather than reapply the default.
        choose(camera, guide, 3)
        camera.return_to_shooting()
        assert stock(camera) == (3, 4, 4), stock(camera)
        assert camera.word('d_range_priority') == 3
    choose(camera, guide, index)

    def verify(camera, guide):
        camera.return_to_shooting()
        expected = original if index == 0 else ((0, 2, 3)[index - 1], 4, 4)
        with guide.step('Applied ' + NAMES[index]):
            assert stock(camera) == expected, (index, stock(camera), expected)
            assert camera.word('d_range_priority') == index
        locks(camera, guide, bool(index))
        camera.return_to_shooting()
        photo = camera.take_photo()
        with guide.step('H/S gain table of the ' + NAMES[index] + ' photograph'):
            table = still_gain_table(guide)
            if index == 3:
                assert table == strong_table(camera), table
            else:
                assert table != strong_table(camera), table
        with guide.step('Film curve of the ' + NAMES[index] + ' photograph'):
            points, curve = still_curve(guide), stock_curve(camera)
            if index == 3:
                # STRONG lifts the segments below x = 1024 (points 0..15); the rest stay stock.
                assert points[15:] == curve[15:] and points[3] > curve[3], (points, curve)
            elif index == 2:
                assert points == curve, (points, curve)
        camera.enter_playback(photo)
        with guide.step('View the ' + NAMES[index] + ' photograph'):
            assert camera.session.sample(False)['ui']['mode'] == 4
        camera.half_press_shutter()
        camera.return_to_shooting()
    camera.verify_option('d_range_priority_item', index, verify)


@still_capture_inputs
@walkthrough('Apply OFF and photograph the restored user settings', start_from=prepared)
def off(camera, guide):
    verify_value(camera, guide, 0)


@still_capture_inputs
@walkthrough('Apply AUTO and photograph its result', start_from=prepared)
def auto(camera, guide):
    verify_value(camera, guide, 1)


@still_capture_inputs
@walkthrough('Apply WEAK and photograph its result', start_from=prepared)
def weak(camera, guide):
    verify_value(camera, guide, 2)


# STRONG's X100VI gain table reaches a photograph through lib/films; a body
# without it (the X100T) keeps the stock DR400 STRONG.
@needs_built('lib-films/picker')
@still_capture_inputs
@walkthrough('Apply STRONG and photograph its result', start_from=prepared)
def strong(camera, guide):
    verify_value(camera, guide, 3)


@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough('D RANGE PRIORITY follows stock DR availability at ISO 200, 400 and 800')
def availability(camera, guide):
    camera.set_focus_mode('mf')
    wait_priority_ready(camera)
    if getattr(camera, 'select_menu_option_if_available', None):
        return _native_availability(camera, guide)
    for iso in (200, 400, 800):
        fixed_iso_exposure(camera, guide, iso)
        open_value(camera, dynamic_range(camera))
        menu = camera.menu()
        stock_status = row_statuses(menu)
        camera.press('back', navigation=True)
        if PAGE in camera.symbols:
            # The page and its stock value row share the DYNAMIC RANGE label.
            camera.open_menu_item('d_range_priority_item')
        else:
            open_value(camera, PRIORITY)
        menu = camera.menu()
        priority_status = row_statuses(menu)
        with guide.step(f'Priority availability at ISO {iso}'):
            assert priority_status[0] == 0
            for priority, dr in ((1, 0), (2, 2), (3, 3)):
                assert (priority_status[priority] < 2) == (stock_status[dr] == 0), (iso, stock_status, priority_status)
            assert (priority_status[2] == 0) == (iso >= 400), (iso, priority_status)
            assert (priority_status[3] == 0) == (iso >= 800), (iso, priority_status)
        camera.return_to_shooting()


def _native_availability(camera, guide):
    from emulator.viewer.xpp.mod_menu import MenuRowUnavailable

    for iso in (200, 400, 800):
        fixed_iso_exposure(camera, guide, iso)
        with guide.step(f'Priority availability at ISO {iso}'):
            open_value(camera, PRIORITY)
            assert camera.select_menu_option_if_available(0), ('OFF must remain selectable', iso)
            camera.return_to_shooting()
            for priority, dr in ((1, 0), (2, 2), (3, 3)):
                try:
                    open_value(camera, dynamic_range(camera))
                except MenuRowUnavailable:
                    stock = False
                else:
                    stock = camera.select_menu_option_if_available(dr)
                camera.return_to_shooting()
                open_value(camera, PRIORITY)
                offered = camera.select_menu_option_if_available(priority)
                assert offered == stock, (iso, NAMES[priority], offered, stock)
                if priority >= 2:
                    assert offered == (iso >= (400 if priority == 2 else 800)), (iso, NAMES[priority], offered)
                camera.return_to_shooting()


@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough('Restore priority and the original user values across a power cycle')
def persistence(camera, guide):
    camera.set_focus_mode('mf')
    fixed_iso_exposure(camera, guide, 800)
    baseline(camera, guide)
    original = stock(camera)
    choose(camera, guide, 3)
    camera.return_to_shooting()
    camera.wait_until(lambda: persisted(camera, 3), 'saved priority and user snapshot', seconds=30)
    snapshot = saved(camera)['d_range_priority']
    with guide.fixture('POWER off and cold boot with retained card and NAND'):
        camera.power_cycle()
    native = getattr(camera, 'menu_graph', None) is not None
    camera.wait_until(lambda: camera.word('d_range_priority') == 3 and (native or stock(camera) == (3, 4, 4)),
                      'priority reapplied after boot', seconds=30)
    with guide.step('STRONG restored after power on'):
        assert saved(camera)['d_range_priority'] == snapshot
        assert stock(camera) == (3, 4, 4)
    locks(camera, guide, True)
    choose(camera, guide, 0)
    camera.return_to_shooting()
    with guide.step('OFF restores the pre-priority settings after restarting'):
        assert stock(camera) == original
    camera.wait_until(lambda: persisted(camera, 0), 'saved OFF', seconds=30)
    with guide.fixture('POWER off and cold boot again'):
        camera.power_cycle()
    camera.wait_until(lambda: stock(camera) == original, 'user values retained after OFF')
    with guide.step('User settings retained with priority OFF'):
        assert camera.word('d_range_priority') == 0
        assert stock(camera) == original
    locks(camera, guide, False)


for_each_theme(availability)


def still_start_gain_table(guide):
    """The 22 H/S gain controls of the last still at its START, FFF44108..130, low half first."""
    words = guide.report['capture_still_starts'][-1][0]
    return [v for i in range(11) for v in (words.get(hex(0xfff44108 + 4*i), 0) & 0x1fff,
                                            words.get(hex(0xfff44108 + 4*i), 0) >> 16 & 0x1fff)]


def _usb_mod(camera, guide, label, value):
    """tools/camera_settings_usb.py's mod value request (usb-set-setting), then the AF-L press that runs it."""
    from tools import camera_settings_usb as usb
    alias = 0x40000000
    result = camera.symbols['FM_UsbSet_result'] & ~alias
    sequence = usb.result(camera.board.read_memory(result, usb.RESULT.size, 0))['sequence'] + 1
    with guide.fixture(f'Debug USB writes the request {label}={value}'):
        camera.board.write_memory(camera.symbols['FM_UsbSet_request'] & ~alias, usb.request(sequence, label, value), 0)
    camera.press('af_lock_button')
    outcome = usb.result(camera.board.read_memory(result, usb.RESULT.size, 0))
    assert (outcome['sequence'], outcome['status'], outcome['value']) == (sequence, 0, value), outcome
    return outcome


@needs_built('lib-films/picker')
@needs_linked('FM_UsbSet_request', 'FM_UsbSet_result')
@still_capture_inputs
@walkthrough('STRONG set by name over debug USB reaches the photograph', start_from=prepared)
def strong_over_usb(camera, guide):
    """X-E2S camera run 2026-11-17 (DSCF0762/0764): STRONG set by name over usb-set-setting from REC read back
    DR400 -2/-2 and the photographs still developed DR100 0/0, the same as their OFF shots."""
    camera.return_to_shooting()
    camera.take_photo()
    off = still_start_gain_table(guide)
    _usb_mod(camera, guide, 'D RANGE PRIORITY', 'STRONG')
    with guide.step('STRONG over USB: DR400, H -2, S -2 in the record input block'):
        assert stock(camera) == (3, 4, 4), stock(camera)
    camera.take_photo()
    with guide.step('The STRONG photograph is not developed with the OFF gain table'):
        strong = still_start_gain_table(guide)
        assert strong != off, strong
    _usb_mod(camera, guide, 'D RANGE PRIORITY', 'OFF')
