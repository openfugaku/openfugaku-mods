"""X-Processor 4 Focal menu: SET UP > CONNECTION SETTING > USB WEBCAM, both values through the keypad.

The row is the usb-webcam feature's (row.c), which lib/menu adds to stock's CONNECTION SETTING list after CONNECTION
MODE, and the Focal page lists that as a group of SET UP. It is not a saved setting: the camera starts with OFF. Applying a choice sets the feature's row variable
(webcam.c `usb_webcam_row`), which decides whether the next tether USB connection is presented as a webcam, and
keeps stock's USB debugging configuration value 0xF7 out of the way: ON clears a value that was not 0 in the running
camera, OFF puts back what ON cleared. Both are read after each apply: the variable from the mods' link, the
configuration value through the camera's own reader (`camera.configuration_byte`). walk_picker applies the starting
value (OFF) last, so the guide ends with the row OFF and 0xF7 as it found it.

The guide uses the published-state navigation the X-Processor 4 Focal bodies share
(`emulator.viewer.xt3_511.focal_nav`) and finds the SET UP tab by its title, which is at a different place on each
body. USB enumeration with the cable plugged in is not walked here."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

ROW = 'USB WEBCAM'
USB_DEBUGGING = 0xf7


@walkthrough('Choose USB WEBCAM in the Focal menu: the row follows, and USB debugging returns as it was', role='test')
def usb_webcam(camera, guide):
    debugging = camera.configuration_byte(USB_DEBUGGING)

    def read():
        return nav.local_int(camera, 'usb_webcam_row'), camera.configuration_byte(USB_DEBUGGING)

    assert read() == (0, debugging), read()
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert titles.count('SET UP') == 1, titles
    nav.rail_to(camera, titles.index('SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    choices = nav.walk_picker(camera, guide, ROW, read, {'OFF': (0, debugging), 'ON': (1, 0)})
    assert choices == ['OFF', 'ON'], choices
    assert read() == (0, debugging), read()
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
