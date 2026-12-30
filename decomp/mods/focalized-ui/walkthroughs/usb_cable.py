"""A cable from a computer while a Focal screen is open.

Stock asks for its USB mode as the cable goes in, and leaves live view only
once the display there is released. The open app held it: on main 07d71027cb29
the X-E2S stayed in the menu with the USB mode pending for as long as the cable
was in, and a computer found no camera. A page over SET-UP's mode left it.

The guides end with the camera connected: in the emulator stock stays in USB
mode after the cable is out, with no menu opened as well (X70, 2026-12-25)."""
from types import SimpleNamespace

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from decomp.mods.recipes.walkthroughs._helpers import action, open_favorite, open_root, wait_card
from decomp.mods.usb_debug.walkthroughs import debugging as usb
from emulator.boards.usb_bus import NativeUSBEndpoint, USBHostBus
from emulator.usb_endpoint import USBEndpointContract
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files, usb_transport
from tools.walkthroughs.menu_labels import open_row
from tools.walkthroughs.text_entry import published_keyboard, type_text

CLOSED, OPEN = 0, 2
USB_MODE = 8          # UI_MODE_DPS
# Stock without a menu is in USB mode 0.6 s after the cable goes in.
USB_SECONDS = 5


def _phase(camera):
    return camera.word(camera.symbols['Focalized_sessionPhase'])


def _mode(camera):
    return camera.session.sample(False)['ui']['mode']


def _enumerate(camera):
    """A computer finds the camera's own USB device, not the debug one."""
    endpoint = NativeUSBEndpoint(camera.board, USBEndpointContract())
    usb._wait(camera, lambda: endpoint.refresh() is not None and endpoint.connected,
              'the camera did not connect to the computer')
    controller = SimpleNamespace(power=usb._power(camera), _endpoint=endpoint)
    host = USBHostBus(camera.board, controller, ticks_per_ms=12_000,
                      instructions_per_ms=12_000 * camera.options['instructions_per_tick'], quantum=250_000)
    for _ in host.claim_interface(0):
        pass
    assert host.enumeration['vid'] == 0x04cb and host.enumeration['pid'] != 0xff80, host.enumeration
    host.release_interface(0)


def _keyboard_open(camera):
    return 'FM_TextEntry_state' in camera.symbols and bool(published_keyboard(camera)['opened'])


def _case(name, title, open_screen, *, keyboard=False):
    def run(camera, guide):
        assert camera.configuration_byte(0xf7) == 0, 'USB debugging must be OFF'
        camera.set_focus_mode('mf')
        camera.return_to_shooting()
        open_screen(camera, guide)
        assert _phase(camera) == OPEN and _keyboard_open(camera) == keyboard
        with guide.step('Connect the USB cable to a computer'):
            with camera._input():
                camera.input_index = guide.input('usb', True, camera._seconds())
                usb._cable(camera, True)
        with guide.step('The menu closes and the camera connects'):
            camera.wait_until(lambda: _mode(camera) == USB_MODE and _phase(camera) == CLOSED,
                              'USB mode with the menu closed', seconds=USB_SECONDS)
            assert not _keyboard_open(camera)
            # This input waits for stock's recording requests, and fails if
            # the closing screen left one that stock never answers.
            with camera._input():
                _enumerate(camera)
    run.__name__ = run.__qualname__ = name
    run.__module__ = __name__
    globals()[name] = needs_linked('Focalized_sessionStockReturnOwnScreen')(
        usb_transport(card_files(WRITABLE_CARD)(walkthrough(title)(run))))


def _menu(camera, guide):
    camera.press('menu', navigation=True)


def _q(camera, guide):
    camera.press('q', navigation=True)


def _picker(camera, guide):
    open_row(camera, 'SHOOTING MENU', 'ISO')


def _mod_page(camera, guide):
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)


def _keyboard(camera, guide):
    _mod_page(camera, guide)
    action(camera, guide, 'recipes_setting_rename')
    type_text(camera, 'X')


_case('from_menu', 'A USB cable connects the camera from the menu', _menu)
_case('from_q_menu', 'A USB cable connects the camera from the Q menu', _q)
_case('from_picker', 'A USB cable connects the camera from a setting list', _picker)
_case('from_setup_picker', 'A USB cable connects the camera from a SET-UP list',
      lambda camera, guide: open_row(camera, *usb.USB_DEBUG_ROUTE))
_case('from_mod_page', 'A USB cable connects the camera from a mod page', _mod_page)
_case('from_keyboard', 'A USB cable connects the camera from the keyboard', _keyboard, keyboard=True)
