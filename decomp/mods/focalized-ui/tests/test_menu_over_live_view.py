"""MENU on the shooting display opens the menu without stock's menu.

Stock stays on live view for the whole session: its menu never opens, it
receives no touch while the menu shows, and BACK returns to live view.
Stock's touch notification (touch_panel_emit_notification, 0x0095d358) is
the call lib/touch makes only for a touch stock receives. Stock draws the
focus frame with the display's rectangle overlay, not in its OSD; the menu
covers it while open (stock's own menu turns it off as it opens). Live view
runs as under stock's menu: stock's continuous-AF control (ui_input_settings
+0xd8) takes stock's menu value 0xa6 while the menu is open and the shooting
value 0xa5 after it closes; REC then reduces live-view processing about
2.3 s after MENU.
Auto power-off runs as under stock's menu: stock restarts it on each REC
dispatch it counts as activity (ui_machine_0_action_75_helper_5); work the
menu posts to stock's UI task is not activity, and a key the menu takes is.
"""
import json
from pathlib import Path

import pytest

from decomp.mods.lib.tests import modtest

from emulator.viewer.x70_110.walkthrough import X70Camera
from tools.walkthroughs.inventory import Inventory

MOD = Path(__file__).resolve().parents[1]
TICKS_PER_SECOND = 12_000_000
# X70 1.10: stock's activity decision (ui_machine_0_action_75_helper_5) and
# the auto power-off restart it makes (ui_restart_timer3_from_settings).
ACTIVITY_DECISION = 0x0103d290
RESTART_AUTO_POWER_OFF = 0x0103cf9c
OPEN = 2
CLOSED = 0


class Calls:
    """Counts calls of one stock routine."""

    def __init__(self, camera, address):
        self.count = 0
        camera._probes.setdefault(address, [])
        camera._observation_probes.setdefault(address, []).append(self._hit)
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    def _hit(self, cpu):
        self.count += 1


class StockTouches:
    """Counts the touches stock receives."""

    def __init__(self, camera):
        self.camera = camera
        self.address = int(camera.symbols['touch_panel_emit_notification'])
        self.count = 0
        camera._probes.setdefault(self.address, [])
        camera._observation_probes.setdefault(self.address, []).append(self._hit)
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    def _hit(self, cpu):
        self.count += 1


def wait_ms(camera, ms):
    until = camera.board.virtual_ticks + ms * TICKS_PER_SECOND // 1000
    camera.wait_until(lambda: camera.board.virtual_ticks >= until, 'wait',
                      seconds=ms / 1000 + 1, until_tick=until, track_frames=False)


def tap(camera, x, y):
    from fujimod.remote import control
    remote = camera._remote().blocking
    screen = control('touchscreen')
    deadline = camera.board.virtual_ticks + 3 * TICKS_PER_SECOND
    try:
        camera._wait_remote_ready(remote, deadline)
        remote.touch_start(screen, x, y, deadline=deadline)
    finally:
        camera._deliver_instruction_event()
    wait_ms(camera, 120)
    try:
        remote.touch_end(screen, deadline=camera.board.virtual_ticks + 3 * TICKS_PER_SECOND)
    finally:
        camera._deliver_instruction_event()
    wait_ms(camera, 200)


def press(camera, name):
    control = camera._key_control(name)
    camera.set_input(control, 'pressed', edge=None)
    camera.set_input(control, 'released', edge=None)


def focus_frame_shown(camera):
    from tools.walkthroughs.display import observe_display
    return bool(json.loads(observe_display(camera, 'lcd').state).get('rectangles'))


def caf_control(camera):
    return camera.word(int(camera.symbols['ui_input_settings']) + 0xd8)


def stock_menu_open(camera):
    return bool(camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']))


def boot(tmp_path):
    """The shooting display once Focalized UI has started."""
    inventory = Inventory(modtest.shared('x70-release'))
    camera = X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog, shared_boot=False)
    camera.wait_until(lambda: not camera.word('Focalized_startup'), 'Focalized UI started',
                      seconds=3, track_frames=False)
    return camera


@pytest.mark.timeout(600)
def test_menu_over_live_view_leaves_stock_on_live_view(tmp_path):
    camera = boot(tmp_path)
    try:
        touches = StockTouches(camera)
        assert focus_frame_shown(camera), 'live view shows the focus frame'
        assert caf_control(camera) == 0xa5
        press(camera, 'menu')
        # This soon after the boot screen, the shooting display's first
        # artwork is still being prepared.
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == OPEN,
                          'Focalized UI menu open', seconds=0.5, track_frames=False)
        assert camera.focalized_ui_display.owns_display(camera.board)
        for _ in range(5):
            wait_ms(camera, 100)
            assert not stock_menu_open(camera), "stock's menu opened under the menu"
            assert not focus_frame_shown(camera), "stock's focus frame shows over the menu"

        tap(camera, 360, 240)
        assert camera.word('Focalized_sessionPhase') == OPEN
        assert touches.count == 0, 'stock received a tap on the menu'
        assert caf_control(camera) == 0xa6, "live view runs as under stock's menu"

        # BACK leaves each page the menu reopened at, then closes it.
        for _ in range(4):
            press(camera, 'back')
            wait_ms(camera, 400)
            if camera.word('Focalized_sessionPhase') == CLOSED:
                break
        assert camera.word('Focalized_sessionPhase') == CLOSED, 'BACK closes the menu'
        assert not stock_menu_open(camera)
        wait_ms(camera, 100)
        assert focus_frame_shown(camera), 'the focus frame returns with live view'
        assert caf_control(camera) == 0xa5, 'live view runs as on the shooting display'
        # The same tap reaches stock once the menu has closed.
        tap(camera, 360, 240)
        assert touches.count, 'stock takes taps again once the menu closes'
    finally:
        camera.board.close()


@pytest.mark.timeout(600)
def test_the_menus_own_work_restarts_no_auto_power_off(tmp_path):
    from emulator.testbed.guest_calls import guest_call
    camera = boot(tmp_path)
    try:
        activity = Calls(camera, ACTIVITY_DECISION)
        power_off_restarts = Calls(camera, RESTART_AUTO_POWER_OFF)
        press(camera, 'menu')
        wait_ms(camera, 600)
        assert camera.word('Focalized_sessionPhase') == OPEN
        decisions, restarts = activity.count, power_off_restarts.count
        # Work the menu hands to the UI task, as a frame step does.
        for _ in range(3):
            assert guest_call(camera.board, camera.symbols['x70_menu_post'],
                              camera.symbols['FM_FocalHost_schedule']) == 0
            wait_ms(camera, 100)
        assert activity.count > decisions, "the posts reached stock's activity decision"
        assert power_off_restarts.count == restarts, "the menu's own work restarts auto power-off"
        press(camera, 'down')
        wait_ms(camera, 300)
        assert power_off_restarts.count > restarts, 'a key on the menu restarts auto power-off'
    finally:
        camera.board.close()
