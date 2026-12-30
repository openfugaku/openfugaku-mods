"""Rows of the Focal page that stock's own menu runs, with the webcam cable in.

MENU/OK on such a row types keys into stock's menu (focalized-ui/xt3_stock_handoff.c), through lib/menu, which holds a
typed key back while one of the camera's keys is down. Stock sends the USB cable as a key that is down while the cable
is in (code 13, `USB` in stock's own key names): the row showed the loading ring for the hand-over's 12 s and the page
came back (X-S10 3.11, 2026-12-24). The target names the code now (`XPP_MENU_USB_CABLE_KEY`).

`custom_white_balance` opens WHITE BALANCE, which is stock's own list, and from it with stock's keys CUSTOM 1, whose
measuring screen stock draws, with the computer connected and nothing streaming. The webcam connection works
afterwards."""
from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import stock_handoff as rows

from . import _usb as usb
from .connection import webcam
from .webcam import choose_row, frames, stopped, video_endpoint

ROW, STILL_FRAME = 'CUSTOM 1', 2


@walkthrough("WHITE BALANCE and its CUSTOM 1 open with the webcam cable in", role='test')
def custom_white_balance(camera, guide):
    report = usb.Evidence(camera)
    camera.set_mode_dial('A')
    choose_row(camera, guide, 'ON')
    with guide.step('USB WEBCAM on, plug the USB cable in: the camera is a USB video device'):
        host = usb.plug(camera)
        seen = usb.identity(camera, host)
    webcam(camera, seen)

    took, _ = rows.to_white_balance_list(camera)
    with guide.step(f"The cable in: MENU/OK on WHITE BALANCE opens stock's list ({took:.1f} s)"):
        pass
    rows.open_custom_row(camera, ROW)
    with guide.step(f"MENU/OK on {ROW} in that list: stock's measuring screen"):
        pass
    rows.leave_custom_row(camera, ROW)
    rows.leave_stock(camera)
    assert camera.mode() == camera.catalog.modes['record'], camera.state()
    report['cable_in'] = dict(seconds=took)

    # The connection is what it was: the computer still gets its frames.
    log = []
    usb.commit(host, STILL_FRAME)
    frames(camera, host, video_endpoint(bytes.fromhex(seen['configuration'])), STILL_FRAME, 2, log)
    report['frames'] = log                  # the report is written when it is assigned
    usb.stop(host)
    stopped(camera, host)
    usb.unplug(camera)
