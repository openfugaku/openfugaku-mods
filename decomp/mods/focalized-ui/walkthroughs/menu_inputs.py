"""Native global keys while GL owns a menu or editor."""
from tools.walkthroughs.card_json import card_json
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs, needs_capability, needs_firmware_path

from .confirmations import _observe, two_photos
from .hero import _page_text, _published_snapshot
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.menu_style import ITEM, SETTINGS
from tools.focalized_ui.host_status import host_word


@walkthrough('Playback leaves GL menus and accepts DATE/TIME', role='test')
def playback(camera, guide):
    calendars = _observe(camera, 'avout_write_calendar')
    for target, label in ((None, 'SHOOTING MENU'),
                          (ref(menu=0x4d), 'DATE/TIME'),
                          (ref(menu=0x32), 'INTERVAL TIMER')):
        if target is None:
            camera.press('menu', navigation=True)
        else:
            camera.open_menu_item(target)
        if label == 'DATE/TIME':
            camera.press('up', navigation=True)
        before = len(calendars)
        camera.press('play', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and camera.render_probe()['ui_mode'] == camera.catalog.modes['play'],
                          'stock playback after leaving ' + label, seconds=8)
        with guide.step('Playback leaves ' + label):
            assert not camera.menu_is_open()
            assert len(calendars) == before + (label == 'DATE/TIME')
        camera.half_press_shutter()
        camera.return_to_shooting()


@needs_firmware_path('menu_parity')
@walkthrough('Command rocker steps the focused editor field', role='test')
def editor_rocker(camera, guide):
    import json
    from emulator.viewer.x70_110.menu_parity import X70MenuParity
    from tools.firmware_registry import path

    facts = card_json(path(camera.inventory.camera_catalog.entry, 'menu_parity').read_text())
    observer = X70MenuParity(camera, facts)
    for node, field, title in ((0xa96b18, 'year', 'DATE/TIME'),
                               (0xa9543c, 'seconds', 'INTERVAL TIMER')):
        camera.open_menu_item(ref(menu=0x4d if field == 'year' else 0x32))
        screen = {'node': node}
        observer.focus_editor_field(screen, field)
        original = observer.read_editor(screen)[field]
        if field == 'seconds':
            for _ in range(original):
                camera.press('down', navigation=True)
            original = 0
        for direction, expected in ((-1, original + 1), (1, original),
                                     (1, 59 if field == 'seconds' else original - 1)):
            camera.dial(direction)
            with guide.step(title + ' rocker ' + ('decrease' if direction < 0 else 'increase')):
                assert observer.read_editor(screen)[field] == expected
                assert observer.editor_values(screen)[1] == observer.editor_values(screen)[2]
        camera.press('back', navigation=True)
        camera.return_to_shooting()


@needs_firmware_path('menu_parity')
@walkthrough('DATE FORMAT reorders the date and is saved at once, as stock does', role='test')
def date_format(camera, guide):
    import json
    from emulator.viewer.x70_110.menu_parity import X70MenuParity
    from tools.firmware_registry import path
    from .live_sliders import _value

    facts = card_json(path(camera.inventory.camera_catalog.entry, 'menu_parity').read_text())
    observer = X70MenuParity(camera, facts)
    camera.open_menu_item(ref(menu=0x4d))
    screen = {'node': 0xa96b18}
    observer.focus_editor_field(screen, 'year')
    year = observer.read_editor(screen)['year']
    before = _value(camera, 0x41)
    assert before == 0, before  # YYYY.MM.DD: AM/PM, then DATE FORMAT, lie left of the year
    camera.press('left', navigation=True)
    camera.press('left', navigation=True)
    camera.press('up', navigation=True)
    with guide.step('Change DATE FORMAT'):
        assert _value(camera, 0x41) != before
        assert observer.read_editor(screen)['year'] == year
    changed = _value(camera, 0x41)
    camera.press('back', navigation=True)
    with guide.step('BACK keeps the new DATE FORMAT'):
        assert _value(camera, 0x41) == changed
    camera.return_to_shooting()


@walkthrough('GL menu presses request native operation sound', role='test')
def operation_sound(camera, guide):
    beeps = _observe(camera, 'ui_request_system_beep')

    def press(key):
        before = len(beeps)
        camera.press(key, navigation=True)
        assert any(call[0] in (9, 10) for call in beeps[before:]), key

    camera.open_menu_item(ref(menu=0x4d))
    with guide.step('DATE/TIME selector and rocker feedback'):
        for key in ('up', 'down', 'right', 'left'):
            press(key)
        for direction in (-1, 1):
            before = len(beeps)
            camera.dial(direction)
            assert any(call[0] in (9, 10) for call in beeps[before:]), direction
    with guide.step('DATE/TIME confirmation feedback'):
        press('ok')
    camera.open_menu_item(ref(menu=0x4d))
    with guide.step('DATE/TIME cancellation feedback'):
        press('back')
    camera.return_to_shooting()


@walkthrough('Editor acceptance writes only changed stock settings', role='test')
def editor_writes(camera, guide):
    from .hero import TIME_DIFFERENCE_EDITOR

    # A SET-UP write is followed by stock's record-settings refresh, which
    # writes settings of its own.
    sequence = []
    _observe(camera, 'ui_profile_setting_write', sequence)
    _observe(camera, 'ui_apply_record_mode_settings', sequence)
    calendars = _observe(camera, 'avout_write_calendar')
    for target, moves, setting, title, setup in (
            (ref(menu=0x4d), 0, 'DATETIME_SET', 'DATE/TIME', True),
            (ref(menu=0x32), 2, 'INTERVAL_SECOND', 'INTERVAL TIMER', False),
            (TIME_DIFFERENCE_EDITOR, 1, 'WORLDHOUR', 'TIME DIFFERENCE', True)):
        setting = camera.setting_name('UI_SETP_' + setting)
        try:
            camera.open_menu_item(target)
        except RuntimeError:
            from emulator.viewer.x70_110.state import Reader, task_state
            guide.report['editor_open_failure'] = camera.render_wait_probe()
            _, tasks = task_state(Reader(camera.board))
            guide.report['editor_open_failure_tasks'] = [
                task for task in tasks if task.get('label') in ('main UI', 'UILIB')]
            raise
        for _ in range(moves):
            camera.press('right', navigation=True)
        before = len(sequence)
        calendar_before = len(calendars)
        camera.press('up', navigation=True)
        camera.press('ok', navigation=True)
        with guide.step('Accept ' + title):
            calls = sequence[before:]
            names = [name for name, _ in calls]
            refresh = names.index('ui_apply_record_mode_settings') \
                if 'ui_apply_record_mode_settings' in names else len(calls)
            own = {call[0] for name, call in calls[:refresh] if name == 'ui_profile_setting_write'}
            assert own == {setting}, calls
            # The X70 refreshes record settings after each SET-UP accept; the
            # X-E2S does not (DATE/TIME, TIME DIFFERENCE: one write, no refresh).
            assert names.count('ui_apply_record_mode_settings') <= setup, calls
            assert len(calendars) == calendar_before + (title == 'DATE/TIME')
        camera.return_to_shooting()


@walkthrough('Reopening SHOOTING MENU remembers the selected item', role='test')
def shooting_memory(camera, guide):
    from .hero import IMAGE_QUALITY

    for key in (0x3d, 0x8e):
        camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=key))
        camera.return_to_shooting()
        camera.press('menu', navigation=True)
        with guide.step('Reopen on ' + ('IMAGE QUALITY' if key == 0x3d else 'INTERVAL TIMER')):
            assert camera.menu()['selected_item']['value'] == key
        camera.return_to_shooting()

    for value in (0, 4):
        camera.open_menu_item(IMAGE_QUALITY)
        camera.select_menu_item(ref(menu=1, key=value, via=IMAGE_QUALITY))
        camera.return_to_shooting()
        camera.press('menu', navigation=True)
        with guide.step('Reopen after IMAGE QUALITY choice ' + str(value)):
            assert camera.menu()['selected_item']['value'] == 0x3d
        camera.return_to_shooting()


@walkthrough('Half-press out of SET-UP, then MENU reopens without a jump', role='test')
def half_press_reopen(camera, guide):
    from .hero import _app_snapshot, _page_title, _selected_row

    cursor = camera.symbols['menu_cursor']

    def saved_row(root):
        return camera.word(cursor + 0xfd0 + 4 * camera.word(camera.symbols[root]))

    def page():
        snapshot = _app_snapshot(camera)
        return snapshot and (_page_title(snapshot), snapshot.tab, snapshot.depth,
                             _selected_row(snapshot))

    camera.select_menu_item(ref(menu='ui_setup_menu_node', key=0x7a))
    camera.half_press_shutter()
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                      and saved_row('ui_setup_menu_node') == 0x7a
                      and camera.render_probe()['ui_mode'] == camera.catalog.modes['record'],
                      'the closed menu, with POWER MANAGEMENT selected for stock',
                      seconds=8, track_frames=False)
    with guide.step('The half-press leaves POWER MANAGEMENT selected for stock'):
        assert saved_row('ui_setup_menu_node') == 0x7a
    # MENU mounts the app at the press, on the SHOOTING MENU, as stock
    # reopens after SET-UP.
    shown = []

    def settled():
        if camera.focalized_ui_display.owns_display(camera.board):
            current = page()
            if current and (not shown or shown[-1] != current):
                shown.append(current)
        return (camera.focalized_ui_menu.open(camera.board)
                and host_word(camera, 'requested') == host_word(camera, 'presented'))
    camera.press('menu', capture=False)
    camera.wait_until(settled, 'the reopened GL menu', seconds=8, track_frames=False)
    guide.report['half_press_reopen'] = dict(shown=shown)
    with guide.step('MENU shows the reopened SHOOTING MENU from its first frame'):
        assert len(shown) == 1 and shown[0][0] == 'SHOOTING MENU', shown
    camera.return_to_shooting()


def _activity(camera, guide, style):
    """Menu keys restart stock's AUTO POWER OFF timer (timer 3,
    ui_restart_timer3_from_settings, 0x0103cf9c) as stock's own menu does.
    Returns the restarts observed, with the menu left open."""
    restarts = _observe(camera, 'ui_restart_timer3_from_settings')
    camera.press('menu', navigation=True)
    assert camera.word('x70_menu_style_selected') == style
    for key in ('down', 'down', 'up'):
        before = len(restarts)
        camera.press(key, navigation=True)
        with guide.step(key.upper() + ' postpones AUTO POWER OFF'):
            assert len(restarts) > before, (key, before, len(restarts))
    return restarts


@needs(ITEM, 'STOCK')
@card_files({SETTINGS: b'{"menu":{"style":"stock","theme":"x100vi"}}'})
@walkthrough('Stock menu keys postpone AUTO POWER OFF', role='test')
def activity_stock(camera, guide):
    settings_loaded(camera, 'x70_menu_settings')
    _activity(camera, guide, 0)
    camera.return_to_shooting()


@walkthrough('Menu keys and touches postpone AUTO POWER OFF', role='test')
@needs_capability('touchscreen')
def activity(camera, guide):
    from tools.walkthroughs.touch import touch_drag, touch_up, touch_wait
    restarts = _activity(camera, guide, 5)
    # Stock's name for the routine that restarts the screen's dimming timer.
    dimming = _observe(camera, 'ui_cancel_timer31')
    before = len(restarts)
    touch_drag(camera, (360, 380), [(360, 340), (360, 300), (360, 260)], interval=1 / 60)
    touch_up(camera, (360, 260))
    with guide.step('A touch drag postpones AUTO POWER OFF'):
        assert len(restarts) > before, (before, len(restarts))
        assert dimming, 'a touch over live view keeps the screen from dimming'
    touch_wait(camera, 0.1)  # the lift is read; the list still scrolls
    before = len(restarts)
    touch_wait(camera, 1.0)
    with guide.step('The menu drawing by itself does not postpone AUTO POWER OFF'):
        assert len(restarts) == before, (before, len(restarts))
    camera.return_to_shooting()


# Focalized UI's feature hidden (as a profile hides it) leaves FUJIMOD style's
# menus working: only its overlays follow the feature.
@card_files({**two_photos(), SETTINGS: b'{"menu":{"style":"fujimod"},"mods":{"hidden":[110]}}'})
@walkthrough('MENU in playback opens the FUJIMOD PLAYBACK MENU with the feature hidden', role='test')
def playback_menu_hidden_feature(camera, guide):
    from tools.walkthroughs.photos import saved_photos
    photos = saved_photos(camera.board, strict=True)
    camera.enter_playback(photos[sorted(photos)[-1]])
    camera.press('menu', navigation=True, capture=False)
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board), 'FUJIMOD menu', seconds=10,
                      track_frames=False)
    with guide.step('FUJIMOD PLAYBACK MENU'):
        assert _page_text(_published_snapshot(camera).title) == 'PLAYBACK MENU'


# Hidden from SETTINGS.JSN, Focalized UI releases stock's OSD capture it took at
# REC entry: stock pickers draw in stock's own OSD, not as opaque gray cells.
@card_files({SETTINGS: b'{"mods":{"hidden":[110]}}'})
@walkthrough('Stock DRIVE screen draws in stock OSD with the feature hidden', role='test')
def drive_hidden_feature(camera, guide):
    camera.press('drive', capture=False)
    camera.wait_until(lambda: not camera.word('FM_osdCaptureClient'), 'OSD capture released',
                      seconds=5, track_frames=False)
    osd = camera.osd_memory
    # Each frame stock clears the saved window mask before it sets it again.
    camera.wait_until(lambda: osd.read_buffer(osd.lcd_instance()) is not None, 'stock OSD window',
                      seconds=5, track_frames=False)
    with guide.step('Stock DRIVE screen'):
        assert osd.read_buffer(osd.lcd_instance()).channel == 0
    camera.return_to_shooting()
