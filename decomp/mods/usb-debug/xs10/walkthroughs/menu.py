"""X-S10 3.11: SET UP > DEVTOOLS > USB DEBUGGING in the Focal menu, every value through the keypad.

The row is lib/usb-debug-menu's, on lib/menu's DEVTOOLS page, which the Focal page lists as a group of SET UP.
Applying a choice sets stock's configuration value 0xF7 in RAM through lib/camera-config's X-Processor 4 provider
(camera-config/camera: write_cfgdata_byte_ram, RAM only). The check after each apply is that byte, read where the
stock CFGDATA base pointer (facts.json cfgdata_location, 0x01843554) points: ON is 1, OFF 0. walk_picker applies the
starting value last. USB enumeration with the cable plugged in is not walked here."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

CONFIG = 0xf7
CHOICES = {'OFF': 0, 'ON': 1}


@walkthrough('Choose USB DEBUGGING on the X-S10: the stock configuration value 0xF7 follows', role='test')
def usb_debugging(camera, guide):
    original = camera.configuration_byte(CONFIG)
    assert original in CHOICES.values(), original
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'DEVTOOLS')
    choices = nav.walk_picker(camera, guide, 'USB DEBUGGING', lambda: camera.configuration_byte(CONFIG), CHOICES)
    assert sorted(choices) == sorted(CHOICES), choices
    assert camera.configuration_byte(CONFIG) == original
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
