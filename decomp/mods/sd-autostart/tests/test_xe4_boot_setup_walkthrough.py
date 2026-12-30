"""The X-E4 BOOT SETUP guide sees the busy page even when the installer starts and finishes inside the key hold.

The guide's camera is the real shared run loop (`XT3Camera._run`, `wait_until`, `probing`) over a scripted board:
each executed slice advances one guest event, and the press runs every event of the apply before it returns, as the
idle X-E4 does. Navigation is a stand-in that reads the same scripted state."""
from contextlib import contextmanager
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from fujimod.walkthroughs import discover

from emulator.viewer.xt3_511.focalized_ui_menu import PAGE_BUSY
from emulator.viewer.xt3_511.walkthrough import XT3Camera

SOURCE = Path(__file__).resolve().parents[1] / 'xe4/walkthroughs/menu.py'
PATCHED, UNINSTALLED = 2, 3
TEXT = {'AUTOMATIC': 'INSTALLING AUTOSTART', 'MANUAL': 'REMOVING AUTOSTART'}


class Guest:
    """The page and installer state, one event per executed slice once MENU/OK is down."""

    def __init__(self, *, show_busy=True, text=None):
        self.page = SimpleNamespace(apply_count=0, apply_refused=0, picker=0, busy=0, busy_frames=0,
                                    busy_text=[b'', b''], choice=0)
        self.mod = dict(SdAutostart_runs=0, SdAutostart_busy=0, SdAutostart_after=PATCHED, SdAutostart_phase=0,
                        SdAutostart_result=0, SdAutostart_installedState=1)
        self.value, self.events, self.show_busy, self.text = 'AUTOMATIC', [], show_busy, text

    def ok(self):
        target = 'AUTOMATIC' if self.page.choice else 'MANUAL'
        install = target == 'AUTOMATIC'
        page, mod = self.page, self.mod

        def apply():
            page.apply_count += 1
            page.picker = 0
            mod.update(SdAutostart_busy=1, SdAutostart_phase=1)
            if self.show_busy:
                page.busy, page.busy_frames = 1 + install, 0
                page.busy_text = [(self.text or TEXT[target]).encode(), b'DO NOT TURN OFF THE CAMERA']

        def drawn():
            page.busy_frames += self.show_busy

        def written():
            mod.update(SdAutostart_busy=0, SdAutostart_after=PATCHED if install else UNINSTALLED,
                       SdAutostart_installedState=int(install), SdAutostart_runs=mod['SdAutostart_runs'] + 1)

        def cleared():
            page.busy = 0
            mod['SdAutostart_phase'] = 0
            self.value = target

        self.events += [apply, drawn, drawn, written, cleared]

    def step(self):
        if self.events:
            self.events.pop(0)()


class Board:
    failure = None

    def __init__(self, guest):
        self.guest, self.instructions = guest, 0

    def run_instructions(self, count):
        self.instructions += count
        self.guest.step()

    def scanout_frames(self):
        return []


def camera_for(guest):
    camera = object.__new__(XT3Camera)
    camera.board, camera._frame, camera.guide, camera._closed = Board(guest), None, None, False
    camera._execution = dict(max_render_instructions=1_000, step_instructions=5)

    def press(control, until=None, **kwargs):
        # The X-E4 press path: hold until the scanner samples the key, release, settle; the apply runs meanwhile.
        assert control == 'menu_ok'
        guest.ok()
        for _ in range(8):
            camera._run(5)
        assert until()

    camera.press, camera.state = press, dict
    camera.page_kind = lambda: PAGE_BUSY if guest.page.busy else ('picker' if guest.page.picker else 'rows')
    return camera


def nav_for(guest):
    def open_picker(camera, label):
        guest.page.picker = 1

    def move_choice(camera, index):
        guest.page.choice = index

    return SimpleNamespace(
        state=lambda camera: guest.page, mod_int=lambda camera, name: guest.mod[name],
        _text=lambda buffer: bytes(buffer).decode(), open_picker=open_picker,
        picker_choices=lambda camera: ['MANUAL', 'AUTOMATIC'], move_choice=move_choice,
        focused=lambda camera: ('BOOT SETUP', guest.value))


def choose(guest, target):
    function = next(item.function for item in discover(SOURCE) if item.name == 'boot_setup')
    module = function.__globals__
    steps = []

    @contextmanager
    def step(title, text=''):
        steps.append(title)
        yield

    with patch.dict(module, {'nav': nav_for(guest), 'INSTRUCTIONS': 200}):
        module['_choose'](camera_for(guest), SimpleNamespace(step=step), target)
    return steps


def test_the_busy_page_shown_only_inside_the_key_hold_is_seen_and_the_work_checked():
    guest = Guest()
    assert choose(guest, 'MANUAL') == ['Choose BOOT SETUP > MANUAL']
    assert guest.mod['SdAutostart_after'] == UNINSTALLED and guest.value == 'MANUAL'
    assert choose(guest, 'AUTOMATIC') == ['Choose BOOT SETUP > AUTOMATIC']
    assert guest.mod['SdAutostart_runs'] == 2


def test_an_apply_without_a_busy_page_fails():
    with pytest.raises(TimeoutError, match='the MANUAL message'):
        choose(Guest(show_busy=False), 'MANUAL')


def test_a_busy_page_with_the_wrong_message_fails():
    with pytest.raises(AssertionError, match='INSTALLING'):
        choose(Guest(text='INSTALLING AUTOSTART'), 'MANUAL')

