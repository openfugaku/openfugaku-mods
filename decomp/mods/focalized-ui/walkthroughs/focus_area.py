"""Exercise the native focus controller through the FocalUI grid."""
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.waits import wait_focalized_ui_started

from .confirmations import _observe
from .live_sliders import _value
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .setting_writes import _final

FOCUS_AREA = ref(menu=0x31, key=0)
GRID_PAGES = range(0xcd, 0xd5)


def _focus_page(camera):
    if not camera.focalized_ui_display.owns_display(camera.board):
        return False
    page = camera.focalized_ui_menu.snapshot(camera.board, any_phase=True)
    return page is not None and page.text(page.title) == 'FOCUS AREA'


def _grid_drawn(camera):
    """The grid's page, drawn: its key hints show only with the grid and
    focus box (the drawn page once kept only its title)."""
    texts = drawn_texts(camera.board, camera.symbols)
    return _focus_page(camera) and {'FOCUS AREA', 'CENTER', 'SET'} <= set(texts)


def _focus_position(camera):
    settings = camera.symbols['ui_input_settings']
    return struct.unpack('bb', camera.board.read_memory(settings + 0xce, 2, 0))


@needs_linked('Focalized_focusAreaDraw')
@walkthrough('Move the focus area in FocalUI', role='test')
def opens_grid(camera, guide):
    board = camera.board
    wait_focalized_ui_started(camera)
    scene = lambda: camera.render_probe()['current_page']
    starts = [_observe(camera, 'ui_request_execution_89'), _observe(camera, 'ui_request_execution_8e')]
    writes = _observe(camera, 'ui_profile_setting_write')
    target = camera.catalog.entry['id']

    def position():
        return _focus_position(camera)

    def shown():
        return scene() in GRID_PAGES and _grid_drawn(camera)

    def key(name):
        _press_camera_contact(camera, name)

    with (_require_stock_cursor_inactive(camera),
          CallTrace(camera, {'FocalUI display release': camera.symbols['FM_GLDisplay_close']}) as display):
        with guide.step('Open Focus Area from Autofocus Setting'):
            with camera._focalized_ui_navigation(capture=False):
                camera.select_menu_item(FOCUS_AREA)
            key('ok')
            camera.wait_until(shown, 'FocalUI focus grid', seconds=10, track_frames=False)
            assert sum(len(items) for items in starts) == 1, starts

        with guide.step('Move the focus point and center it'):
            first = position()
            key('right')
            camera.wait_until(lambda: shown() and position()[0] != first[0],
                              'native focus point moves right', track_frames=False)
            key('back')
            camera.wait_until(lambda: shown() and position() == (0, 0),
                              'native focus point is centered', track_frames=False)
            assert not display.calls, display.report()

        with guide.step('Save the focus point and return to shooting'):
            key('right')
            camera.wait_until(lambda: shown() and position() == (1, 0),
                              'focus point moves from center', track_frames=False)
            key('ok')
            camera.wait_until(lambda: camera.shooting_display() and camera.focalized_ui_menu.closed(board),
                              'shooting after focus-area selection', seconds=10, track_frames=False)
            assert position() == (1, 0)
            assert not camera.menu_is_open()
            # Fuji persists the coordinate pair for the selected AF mode.
            area_base = {'x70-110': 0x29c, 'xe2-411': 0x299}[target]
            final = _final(writes)
            area = {setting: value for setting, value in final.items()
                    if area_base <= setting <= area_base + 17}
            assert area and all(_value(camera, setting) == value for setting, value in area.items()), area


@needs_linked('Focalized_focusAreaDraw')
@walkthrough('Open Focus Area with the shooting shortcut', role='test')
def shortcut(camera, guide):
    from fujimod.emulator import registers

    launches = []
    closes = {'FocalUI display release': camera.symbols['FM_GLDisplay_close']}

    class LaunchTrace(CallTrace):
        def _hit(self, cpu, address):
            request = cpu.reg_read(registers.R0)
            if request in (0x89, 0x8e):
                launches.append((request, _focus_page(camera)))

    def showing_grid():
        return camera.render_probe()['current_page'] in GRID_PAGES and _grid_drawn(camera)

    def returned_to_shooting():
        return camera.shooting_display() and camera.focalized_ui_menu.closed(camera.board)

    wait_focalized_ui_started(camera)
    with (_require_stock_cursor_inactive(camera),
          LaunchTrace(camera, {'focus execution': camera.symbols['ui_set_execution']})):
        for mode, expected in (('afs', 0x89), ('mf', 0x8e)):
            camera.set_focus_mode(mode)
            before = len(launches)
            with CallTrace(camera, closes) as display:
                with guide.step(f'Open Focus Area from live view in {mode.upper()}'):
                    assert returned_to_shooting()
                    _press_camera_contact(camera, 'down')
                    camera.wait_until(showing_grid, 'FocalUI focus grid after Selector Down',
                                      seconds=10, track_frames=False)
                    assert launches[before:] == [(expected, True)], launches
                with guide.step('Move and center the focus point'):
                    first = _focus_position(camera)
                    _press_camera_contact(camera, 'right')
                    camera.wait_until(lambda: showing_grid() and _focus_position(camera)[0] != first[0],
                                      'native focus point moves right', track_frames=False)
                    _press_camera_contact(camera, 'back')
                    camera.wait_until(lambda: showing_grid() and _focus_position(camera) == (0, 0),
                                      'native focus point is centered', track_frames=False)
                    assert not display.calls, display.report()
            with guide.step('Confirm and return to live view'):
                _press_camera_contact(camera, 'ok')
                camera.wait_until(returned_to_shooting, 'shooting after shortcut Focus Area',
                                  seconds=10, track_frames=False)

