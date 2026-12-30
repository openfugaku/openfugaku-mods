"""X-S10 3.11: USB DEBUGGING changed with the USB cable in applies when the cable comes out.

Stock asks for the value (configuration value 0xF7) each time the cable goes in or comes out, and handles the unplug
of a connection by the value it reads then (usb_cable_state_change 0x022f8a08): 1 stops the debug device and tells
the UI nothing, 0 tells the UI "cable out". Before lib/camera-config/camera/usb-cable waited for the unplug, the row changed
the value at once, so the connection that was up ended as if it had been the other kind.

`off_with_debug_device`: the debug device connected, row OFF. The value and the device stay; the row says OFF. The
unplug ends a debug connection (no cable event), and the next plug is the card reader, the emulated camera's saved
connection mode, with stock's "cable in" event.

`on_with_tether`: a USB tether connection, row ON. (With the card reader connected stock shows its USB screen and no
menu opens. The connection mode reads USB TETHER SHOOTING AUTO through the webcam guides' fixture.) The value and
the connection stay; the unplug tells the UI that its cable is out, and the next plug is the debug device. Its unplug
again tells the UI nothing.

The second and third plug are what a leftover of a badly ended connection would change."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

usb = import_module('decomp.mods.usb-webcam.walkthroughs.focal._usb')
links = import_module('decomp.mods.usb-webcam.walkthroughs.focal.connection')
change = import_module('decomp.mods.usb-webcam.walkthroughs.focal.row_change')
webcam = import_module('decomp.mods.usb-webcam.walkthroughs.focal.webcam')

ROW, CHOICES = 'USB DEBUGGING', ('OFF', 'ON')
CONFIG = usb.USB_DEBUGGING
CABLE_IN, CABLE_OUT = hex(change.CABLE_IN), hex(change.CABLE_OUT)


def choose(camera, guide, choice, title):
    """SET UP > DEVTOOLS > USB DEBUGGING > `choice` with the keypad; the row shows it, also on a page opened again."""
    index = CHOICES.index(choice)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'DEVTOOLS')
    with guide.step(title):
        nav.open_picker(camera, ROW)
        nav.move_choice(camera, index)
    nav.apply_choice(camera, index)
    nav.wait_row_shows(camera, ROW, choice)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def plug(camera, guide, side, title, check, events):
    host, seen = links.connection(camera, guide, title, check)
    told = side.taken()['events']
    assert set(told) == events, (title, told)
    return host, seen


def unplug(camera, side, events):
    usb.unplug(camera)
    change.quiet(camera)
    told = side.taken()['events']
    assert set(told) == events, ('the UI is told of the unplug', told, events)


def debug(_, seen):
    webcam.debug_device(seen)


def tether(_, seen):
    webcam.stock_tether(seen)


def value(camera):
    return camera.configuration_byte(CONFIG)


def begin(camera):
    points = usb.Points(camera)
    side = change.CameraSide(camera, points)
    assert links.stored(camera) == links.STORED_CARD_READER and value(camera) == 0
    return usb.Evidence(camera), points, side


@walkthrough('USB DEBUGGING off with the debug device connected: it stays until the cable comes out', role='test')
def off_with_debug_device(camera, guide):
    report, _, side = begin(camera)
    choose(camera, guide, 'ON', f'Choose {ROW} > ON with no cable in')
    assert value(camera) == 1
    host, seen = plug(camera, guide, side, f'{ROW} on, plug the USB cable in: the debug device', debug, set())
    choose(camera, guide, 'OFF', f'Choose {ROW} > OFF with the cable in')
    assert value(camera) == 1, 'the value changed under the connection'
    change.same_connection(camera, host, seen)
    unplug(camera, side, set())
    assert value(camera) == 0
    _, reader = plug(camera, guide, side, f'{ROW} off, plug the cable in again: the card reader', links.card_reader,
                     {CABLE_IN})
    unplug(camera, side, {CABLE_OUT})
    report['debug_device'], report['next_plug'] = seen, reader


@walkthrough('USB DEBUGGING on with a tether connection up: it stays until the cable comes out', role='test')
def on_with_tether(camera, guide):
    report, points, side = begin(camera)
    usb.connection_mode(camera, guide, points, camera.symbols['setp_get'])
    host, seen = plug(camera, guide, side, f'{ROW} off, plug the USB cable in: stock\'s tether device', tether,
                      {CABLE_IN})
    choose(camera, guide, 'ON', f'Choose {ROW} > ON with the cable in')
    assert value(camera) == 0, 'the value changed under the connection'
    change.same_connection(camera, host, seen)
    unplug(camera, side, {CABLE_OUT})
    assert value(camera) == 1
    _, device = plug(camera, guide, side, f'{ROW} on, plug the cable in again: the debug device', debug, set())
    unplug(camera, side, set())
    report['tether'], report['next_plug'] = seen, device
