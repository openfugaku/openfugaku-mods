"""X-S10 3.11: photographs in continuous drive keep DATE STAMP and no other still effect.

The still chain leaves out every pass but the date stamp while the camera's drive byte (`input_cont_mode`) holds one of
the target's XPP_STILL_BURST_DRIVES. The guide reads that byte after stock's own drive popup set CONTINUOUS HIGH,
CONTINUOUS LOW and STILL IMAGE. The emulated sensor has no continuous read-out, so no burst is taken: the guide puts
each value in the byte after the shutter of a single photograph and before its JPEG is made."""
from contextlib import contextmanager

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt4_212.stock_menu import StockMenu
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, saved

STILL_IMAGE = 0x01500770    # the drive popup's first row (DRV_TBL 0x015011d8), as in bug-report's guide
DRIVES = ('STILL IMAGE', 'CONTINUOUS HIGH', 'CONTINUOUS LOW')       # the popup's first three rows
EFFECTS = ('borders', 'stamp', 'matte')


def drive_byte(camera):
    return camera.read(int(camera.target['symbols']['input_cont_mode'], 0), 1)[0]


def choose_drive(camera, menu, name):
    """The row `name` of stock's drive popup, counted from its first row; the drive byte stock then holds."""
    camera.set_input('drive_delete_button', 'pressed', edge=True)
    camera.set_input('drive_delete_button', 'released', edge=False)
    camera.wait_until(lambda: camera.menu_open() == 1, 'the drive popup to open', seconds=3)

    def step(control):
        here = menu.node()
        camera.press(control, until=lambda: menu.node() != here, description='the next drive')
    for _ in DRIVES:
        if menu.node() != STILL_IMAGE:
            step('up')
    assert menu.node() == STILL_IMAGE, hex(menu.node())
    for _ in range(DRIVES.index(name)):
        step('down')
    camera.press('menu_ok', until=lambda: camera.menu_open() == 0, description='the drive to apply')
    camera.settle(camera._execution['page_quiet_instructions'])
    return drive_byte(camera)


@contextmanager
def finished_with(camera, value):
    """The drive byte holds `value` from the release of the shutter on."""
    address, release = int(camera.target['symbols']['input_cont_mode'], 0), camera._release

    def released(control, pad):
        release(control, pad)
        if control == 'shutter_full':
            camera.board.write_memory(address, bytes([value]))
    before, camera._release = drive_byte(camera), released
    try:
        yield
        assert drive_byte(camera) == value, 'stock wrote the drive byte again'
    finally:
        camera._release = release
        camera.board.write_memory(address, bytes([before]))


@still_capture_inputs
@card_files(saved({'matte': {'value': 'white-thin'}, 'film-borders': {'borders': 'on'}, 'date-stamp': {'on': 'on'}}))
@walkthrough('Only DATE STAMP is left on photographs in continuous drive on the X-S10', role='test')
def effects_in_continuous_drive(camera, guide):
    guide.report['fixtures'].append(dict(
        description='The drive byte written after the shutter of a single photograph',
        limits='The emulated sensor has no continuous read-out; no burst is taken.'))
    bursts = [int(value, 0) for value in camera.target['defines']['XPP_STILL_BURST_DRIVES']]
    menu = StockMenu(camera)
    held = {}
    for name in (*DRIVES[1:], DRIVES[0]):
        with guide.step(f'Choose {name} with the DRIVE button'):
            held[name] = choose_drive(camera, menu, name)
    print('DRIVE BYTES', held, 'burst values', bursts, flush=True)
    assert all((held[name] in bursts) == (name != 'STILL IMAGE') for name in DRIVES), (held, bursts)

    photographs = Photographs(camera, guide, nav)
    photographs.start(*EFFECTS)
    for value in bursts:
        with finished_with(camera, value):
            photographs.take(f'drive byte {value}', 'stamp')
            assert nav.mod_int(camera, 'xpp_still_burst') == 1
    photographs.take('single again', *EFFECTS)
    assert nav.mod_int(camera, 'xpp_still_burst') == 0
