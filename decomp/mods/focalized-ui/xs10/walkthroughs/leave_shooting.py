"""X-S10 3.11: the camera leaves shooting without a key, with Fujimod's menu or Q open or asked for.

A computer is connected while a page is open (CONNECTION MODE: USB CARD READER, USB DEBUGGING off). Fujimod's menu used
to stay open: the LCD kept its picture where stock's USB screen belongs for as long as the cable was in, and no key did
anything, since stock sends none to Fujimod in that mode. With the cable out again the menu was still there. The page
closes now in stock's own mode change (xt3_root.c `xt3_mode_change`).

The cable goes in and comes out with each kind of page open: the menu, Q and a list two levels deep (`usb_cable`),
the text keyboard and stock's row on its way, under the loading ring (`usb_cable_keyboard`). The LCD must then show
the picture it shows when the cable goes in at the shooting screen: that is stock's own screen, taken first in the
same run, with nothing of Fujimod's open. DOWN and MENU/OK must change nothing in the camera's settings. After the
unplug the camera shoots and its menu opens.

`switching_off`: AUTO POWER OFF runs out at the shooting screen. Stock then shows SENSOR CLEANING for up to 20 s, still
in its shooting mode, with the next mode already set, and takes no key. MENU/OK used to open Fujimod's menu over it.
Now neither MENU/OK nor Q opens anything there (xt3_root.c `xt3_stays_in_rec`)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import text_keyboard as keyboard

usb = import_module('decomp.mods.usb-webcam.walkthroughs.focal._usb')
links = import_module('decomp.mods.usb-webcam.walkthroughs.focal.connection')

USB_MODE = 8            # stock's UI mode with a computer on the cable in USB CARD READER
NEVER, NEVER_LABEL = 5, 'OFF'     # AUTO POWER OFF's last choice
SHORTEST, SHORTEST_LABEL = 4, 'SEC'    # its shortest time, 15 SEC
SWITCHING_OFF, SHOOTING = 0x0e, 3    # the next mode (the high byte of ui_word) and the mode (the low byte)
PAGE_Q = 2              # xt3_root.c XT3_PAGE_Q
AFTER_KEY = 0.5         # seconds


def _page(camera):
    """Fujimod's page: 0 none, 1 the menu, 2 Q."""
    return camera.word(nav.local_symbol(camera, 'xt3_open'))


def _bank(camera):
    return camera.read(*links.bank(camera))


def _nothing_open(camera, what):
    seen = dict(page=_page(camera), menu=camera.menu_open(), keyboard=keyboard._opened(camera),
                ring=handoff.active(camera))
    assert not any(seen.values()), (what, seen)


# What is open when the cable goes in

def _menu(camera):
    nav.open_page(camera)


def _q(camera):
    camera.press('quick', until=lambda: _page(camera) == PAGE_Q, description='Q to open')


def _second_level(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'POWER MANAGEMENT')
    nav.open_picker(camera, 'AUTO POWER OFF')


def _keyboard(camera):
    keyboard._save_data(camera)
    nav.enter_group(camera, 'EDIT FILE NAME')
    keyboard._open(camera, nav.focused(camera)[0])


def _stock_row(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    nav.goto_row(camera, 'CONNECTION MODE')


def _ring(camera):
    """MENU/OK on a row stock runs: Fujimod's menu is closed, stock's opens under the loading ring."""
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    handoff.until(camera, lambda: handoff.active(camera), 2, 'the way to the row to begin')
    handoff.let_go(camera)


def _plug(camera, guide, title, just_before=None):
    """The cable goes into a computer, which finds the card reader. The picture on the LCD then. `just_before` acts in
    the same step: a step's own pictures take longer than stock's row is on its way."""
    with guide.step(title):
        if just_before:
            just_before(camera)
        host = usb.plug(camera)
        seen = usb.identity(camera, host)
    links.card_reader(camera, seen)
    assert camera.mode() == USB_MODE, camera.state()
    handoff.run(camera, 1)
    return handoff.picture(camera)


def _shoots(camera, what):
    """Live view delivers pictures, MENU/OK opens Fujimod's menu and DISP/BACK closes it."""
    first = camera.frame_sequence()
    handoff.until(camera, lambda: camera.frame_sequence() - first >= 5, 4, f'five pictures of live view after {what}')
    nav.open_page(camera)
    nav.close_page(camera)
    _nothing_open(camera, what)


def _auto_power_off(camera, choice, label):
    _second_level(camera)
    nav.move_choice(camera, choice)
    assert nav.choice_label(camera) == label, nav.choice_label(camera)
    nav.apply_choice(camera, choice)


def _tap(camera, control):
    """One key without the harness's wait for a quiet screen, which takes longer than the camera stays on."""
    settle = camera._settle
    camera._settle = lambda *_, **__: None
    try:
        camera.press(control, until=False)
    finally:
        camera._settle = settle


def _cable(camera, guide, screens):
    """The cable in and out at the shooting screen, then with each of the screens open."""
    camera.set_mode_dial('M')
    with guide.step('Choose AUTO POWER OFF > OFF: this guide takes longer than the camera stays on'):
        _auto_power_off(camera, NEVER, NEVER_LABEL)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.configuration_byte(usb.USB_DEBUGGING) == 0 and links.stored(camera) == links.STORED_CARD_READER
    stock = _plug(camera, guide, 'Plug the USB cable in at the shooting screen: the USB screen')
    usb.unplug(camera)
    _shoots(camera, 'the cable at the shooting screen')
    for name, opens, *just_before in screens:
        settings = _bank(camera)    # before the screen: stock keeps a byte (0x8dab) at 1 while its WHITE BALANCE list is open
        with guide.step(f'Open {name}'):
            opens(camera)
        shown = _plug(camera, guide, f'Plug the USB cable in with {name} open: the USB screen', *just_before)
        _nothing_open(camera, f'the cable in with {name} open')
        assert shown == stock, f"the cable in with {name} open: the LCD does not show stock's USB screen"
        for control in ('down', 'menu_ok'):
            camera.press(control, until=False)
            handoff.run(camera, AFTER_KEY)
        assert handoff.picture(camera) == stock and _bank(camera) == settings, name
        with guide.step('Pull the cable out: the camera shoots'):
            usb.unplug(camera)
            _nothing_open(camera, f'the cable out after {name}')
            _shoots(camera, f'the cable with {name} open')


@fitted_lens    # live view needs one
@walkthrough("The USB cable goes in while Fujimod's menu or Q is open on the X-S10", role='test')
def usb_cable(camera, guide):
    _cable(camera, guide, (('the menu', _menu), ('the Q screen', _q), ('a list two levels deep', _second_level)))


@fitted_lens
@walkthrough("The USB cable goes in while the text keyboard is open or stock's menu is on its way on the X-S10",
             role='test')
def usb_cable_keyboard(camera, guide):
    _cable(camera, guide, (('the text keyboard', _keyboard), ("stock's row on its way", _stock_row, _ring)))


@fitted_lens
@walkthrough("No menu opens while the X-S10 switches itself off", role='test')
def switching_off(camera, guide):
    camera.set_mode_dial('M')
    with guide.step('Choose AUTO POWER OFF > 15 SEC'):
        _auto_power_off(camera, SHORTEST, SHORTEST_LABEL)
    # One step to the end: a step's own pictures take longer than the camera stays on without a key.
    with guide.step('Close the menu and leave the camera alone, then press MENU/OK and Q: nothing opens'):
        for _ in range(3):      # the group, the menu
            if _page(camera):
                _tap(camera, 'back')
                handoff.run(camera, AFTER_KEY)
        _nothing_open(camera, 'the menu closed')
        handoff.until(camera, lambda: camera.ui_word() >> 24 == SWITCHING_OFF, 40, 'the camera to switch itself off')
        for control in ('menu_ok', 'quick'):
            assert camera.ui_word() & 0xff == SHOOTING, (control, camera.state())
            _tap(camera, control)
            handoff.run(camera, 0.3)
            _nothing_open(camera, f'{control} while the camera switches itself off')
