"""The USB WEBCAM row changed with the cable in: the connection that is up stays what it is, for the computer and for
the camera's own screens, and the change applies at the next plug.

Stock's UI reads the PC connection mode all through a connection and compares it with the cable: a mode change (PLAY,
for one) with the cable in and a setting that is not a tether mode posts "USB cable in" (event 0xd), and the UI then
shows its black USB screen. Before lib/usb-function held its answer during a connection, the row OFF with the webcam
connected and then PLAY ended on that screen (X-S10 3.11 in the emulator, 2026-12-24).

The emulated camera has USB CARD READER saved. Each guide watches what the camera's own side is told: every cable
event posted to the UI and every value the settings getter answers for the connection mode.

`row_off_with_cable`: webcam connected, nothing streaming. Row OFF, PLAY and back: the same playback screen as with
the row ON, no cable event, the same USB device, which still streams. After the unplug the cable is the card reader.

`row_off_while_streaming`: the same with a stream running, which goes on through the row change.

`row_off_without_computer`: the cable in something that is no computer, a charger for one. Row OFF, PLAY, unplug: stock
sets PC shooting up only when the cable comes out, and leaves it again seconds later; the row waits for that too.

`row_on_with_debug_device`: stock's debug device connected (configuration value 0xF7 = 1). Row ON: the debug device
stays, the value too; the next plug is the webcam. Then row OFF during the webcam connection: stock is told of the
unplug, and the next plug is the debug device it was."""
from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from . import _usb as usb
from .connection import (PROPERTY, STORED_CARD_READER, STORED_TETHER_AUTO, card_reader, connection, stored, stream,
                         unchanged_flash, wanted, webcam)
from .webcam import ROW, choose_row, debug_device, frames, stopped, video_endpoint

CABLE_IN, CABLE_OUT = 0x00d, 0x80d      # stock's UI events: the USB cable as a key, pressed and released
# Stock's UI event poster: r0 points to the event's code and argument.
POSTER, POSTER_WORD = 0x012b9f2c, 0xe92d4800    # push {r11, lr}


class CameraSide:
    """What the camera's own software learns of the cable, since the last `taken`: `events`, the cable events posted to
    the UI, and `modes`, the values its settings getter answered for the PC connection mode."""

    def __init__(self, camera, points):
        from fujimod.emulator import registers
        getter = camera.symbols['setp_get']
        # push {r11, lr}; add r11, sp, #4; bl body; pop {r11, pc}
        assert camera.u32(getter) == 0xe92d4800 and camera.u32(getter + 12) == 0xe8bd8800
        assert camera.u32(POSTER) == POSTER_WORD, hex(camera.u32(POSTER))
        self.events, self.modes, pending = [], set(), set()

        def post(cpu, core, pc):
            code = camera.u32(cpu.reg_read(registers.R0))
            if code in (CABLE_IN, CABLE_OUT):
                self.events.append(code)

        def enter(cpu, core, pc):
            if cpu.reg_read(registers.R0) == PROPERTY:
                pending.add(cpu.reg_read(registers.SP) - 8)

        def leave(cpu, core, pc):
            stack = cpu.reg_read(registers.SP)
            if stack in pending:
                pending.discard(stack)
                self.modes.add(cpu.reg_read(registers.R0))
        points.add({POSTER: post, getter: enter, getter + 12: leave})

    def taken(self):
        seen = dict(events=[hex(code) for code in self.events], modes=sorted(self.modes))
        self.events[:] = []
        self.modes.clear()
        return seen


def quiet(camera):
    camera.settle(camera.catalog.data['execution']['quiet_instructions'])


def play_and_back(camera, guide, title):
    """PLAY, then PLAY again: the playback screen, and the shooting screen. Returns the playback picture."""
    record, playback = camera.catalog.modes['record'], camera.catalog.modes['play']
    camera.press('play', until=lambda: camera.mode() != record, description='the shooting screen to close')
    quiet(camera)
    with guide.step(title):
        pass
    assert camera.mode() == playback, f'PLAY ended in UI mode {camera.mode()}, not in playback'
    picture = handoff.picture(camera)
    camera.press('play', until=lambda: camera.mode() == record, description='the shooting screen')
    quiet(camera)
    assert camera.mode() == record, camera.mode()
    return picture


def same_connection(camera, host, seen):
    """The computer's device answers with the descriptors it enumerated, without a new enumeration."""
    device, configuration = bytes.fromhex(seen['device']), bytes.fromhex(seen['configuration'])
    assert camera.board.usb_running() and usb.function_mode(camera) == seen['function_mode']
    assert usb.control_in(host, 0x80, 6, 0x100, 0, len(device)) == device
    assert usb.control_in(host, 0x80, 6, 0x200, 0, len(configuration)) == configuration


def held(camera, side, mode):
    """The camera's side saw no cable event and one connection mode, the one the connection began with."""
    seen = side.taken()
    assert seen == dict(events=[], modes=[mode]), seen
    return seen


def cable_in(side):
    """The webcam's plug: stock's UI is told, by the cable handler and once more by its own comparison of the cable
    with what it shows, and every read of the connection mode was answered with the tether mode."""
    seen = side.taken()
    assert set(seen['events']) == {hex(CABLE_IN)} and seen['modes'] == [STORED_TETHER_AUTO], seen


def applied(camera):
    """The connection is over for the camera too: lib/usb-function has taken the row as it is now."""
    usb.wait(camera, lambda: usb.mod_bytes(camera, 'function.c', 'connection_answer')[0] == wanted(camera),
             'the camera to end the connection')
    quiet(camera)


def cable_out(camera, side):
    """The cable out: stock's UI is told, and reads the user's own connection mode from the end of the connection."""
    usb.unplug(camera)
    seen = side.taken()
    assert hex(CABLE_OUT) in seen['events'] and hex(CABLE_IN) not in seen['events'], seen
    return seen


def begin(camera, guide):
    report, points = usb.Evidence(camera), usb.Points(camera)
    side = CameraSide(camera, points)
    assert usb.mod_state(camera)['row'] == 0 and stored(camera) == STORED_CARD_READER
    return report, side, camera.board.nor_medium()


def webcam_with_row_on(camera, guide, side):
    choose_row(camera, guide, 'ON')
    side.taken()
    host, seen = connection(camera, guide, f'{ROW} on, plug the USB cable in: the camera is a USB video device', webcam)
    cable_in(side)
    return host, seen


def next_plug_is_the_card_reader(camera, guide, side, report, flash):
    report['unplug'] = cable_out(camera, side)
    applied(camera)
    side.taken()
    quiet(camera)
    after = side.taken()
    assert after == dict(events=[], modes=[STORED_CARD_READER]), after
    _, reader = connection(camera, guide, f'{ROW} off, plug the cable in again: the camera is the card reader',
                           card_reader)
    report['next_plug'] = reader
    usb.unplug(camera)
    assert stored(camera) == STORED_CARD_READER
    unchanged_flash(camera, flash, report)


@walkthrough('USB WEBCAM off with the cable in: the webcam connection stays until the cable comes out', role='test')
def row_off_with_cable(camera, guide):
    report, side, flash = begin(camera, guide)
    host, seen = webcam_with_row_on(camera, guide, side)
    playback = play_and_back(camera, guide, f'{ROW} on, the webcam connected: PLAY')
    report['row_on'] = held(camera, side, STORED_TETHER_AUTO)

    choose_row(camera, guide, 'OFF')
    assert wanted(camera) == 0 and usb.mod_state(camera)['row'] == 0
    assert play_and_back(camera, guide, f'{ROW} off with the cable still in: PLAY shows the same screen') == playback
    report['row_off'] = held(camera, side, STORED_TETHER_AUTO)
    same_connection(camera, host, seen)
    log = report['frames'] = []
    stream(camera, host, seen, log, 1)
    held(camera, side, STORED_TETHER_AUTO)
    next_plug_is_the_card_reader(camera, guide, side, report, flash)


@walkthrough('USB WEBCAM off while it streams: the stream goes on, and the change applies after the cable came out',
             role='test')
def row_off_while_streaming(camera, guide):
    report, side, flash = begin(camera, guide)
    host, seen = webcam_with_row_on(camera, guide, side)
    max_packet, log = video_endpoint(bytes.fromhex(seen['configuration'])), []
    usb.commit(host, 2)
    frames(camera, host, max_packet, 2, 2, log)

    choose_row(camera, guide, 'OFF')
    assert wanted(camera) == 0 and usb.mod_state(camera)['row'] == 0
    frames(camera, host, max_packet, 2, 2, log)
    report['frames'] = log                  # the report is written when it is assigned
    held(camera, side, STORED_TETHER_AUTO)
    usb.stop(host)
    stopped(camera, host)
    play_and_back(camera, guide, f'{ROW} off during the stream, the video program closed: PLAY')
    report['row_off'] = held(camera, side, STORED_TETHER_AUTO)
    same_connection(camera, host, seen)
    next_plug_is_the_card_reader(camera, guide, side, report, flash)


@walkthrough('USB WEBCAM off with the cable in a charger: the next plug is the card reader', role='test')
def row_off_without_computer(camera, guide):
    report, side, flash = begin(camera, guide)
    choose_row(camera, guide, 'ON')
    side.taken()
    with guide.step(f'{ROW} on, plug the USB cable into a charger'):
        camera.board.set_usb_cable(True)
        usb.wait(camera, camera.board.usb_running, 'the camera to start its USB controller')
        quiet(camera)
    cable_in(side)

    choose_row(camera, guide, 'OFF')
    with guide.step(f'{ROW} off with the cable still in: PLAY'):
        # Without a computer stock opens the playback screen only after the unplug.
        camera.press('play', until=lambda: True)
        quiet(camera)
    modes = side.taken()['modes']
    assert modes == [STORED_TETHER_AUTO], modes
    next_plug_is_the_card_reader(camera, guide, side, report, flash)


@walkthrough('USB WEBCAM changed with the cable in on a camera with USB debugging: both devices stay until the unplug',
             role='test')
def row_on_with_debug_device(camera, guide):
    report, side, flash = begin(camera, guide)
    usb.set_debugging(camera, guide, 1)
    host, before = connection(camera, guide, f'{ROW} off, USB debugging on, plug the cable in: the debug device',
                              lambda _, seen: debug_device(seen))
    # Stock posts no cable event for its debug device.
    held(camera, side, STORED_CARD_READER)

    choose_row(camera, guide, 'ON')
    assert wanted(camera) == 1 and camera.configuration_byte(usb.USB_DEBUGGING) == 1
    play_and_back(camera, guide, f'{ROW} on with the debug device connected: PLAY')
    report['row_on'] = held(camera, side, STORED_CARD_READER)
    same_connection(camera, host, before)
    usb.unplug(camera)
    applied(camera)
    assert side.taken()['events'] == [] and camera.configuration_byte(usb.USB_DEBUGGING) == 0
    host, video = connection(camera, guide, f'{ROW} on, plug the cable in again: a USB video device', webcam)
    cable_in(side)

    choose_row(camera, guide, 'OFF')
    assert wanted(camera) == 0 and camera.configuration_byte(usb.USB_DEBUGGING) == 0
    log = report['frames'] = []
    stream(camera, host, video, log, 1)
    report['row_off'] = held(camera, side, STORED_TETHER_AUTO)
    report['unplug'] = cable_out(camera, side)
    applied(camera)
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 1 and usb.mod_state(camera)['debug_cleared'] == 0
    _, after = connection(camera, guide, f'{ROW} off, plug the cable in again: the debug device it was',
                          lambda _, seen: debug_device(seen))
    assert after == before, (after, before)
    report['debug_device'] = after
    usb.unplug(camera)
    unchanged_flash(camera, flash, report)
