"""MATTE is unavailable where its still JPEG adapter would not run."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.drive import select_burst_drive, select_single_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.still_effect_availability import assert_rows_disabled, assert_rows_enabled
from tools.walkthroughs.stock_settings import value

QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
MATTE = 'MATTE'


def _quality(camera, guide, label, key, raw_mode):
    with guide.step(t'Choose {QUALITY.path()}'):
        camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    with guide.step(f'Choose {label}'):
        select_choice(camera, key)
    camera.press('menu')
    camera.return_to_shooting()
    assert value(camera, 'ccd_raw') == raw_mode


def _view(camera, guide, disabled):
    camera.shooting_menu()
    # Stock disables IMAGE SIZE when only RAW is recorded, so reach the IMAGE
    # QUALITY tab through its namesake row, which every quality leaves enabled.
    camera.select_menu_item(QUALITY)
    if disabled:
        assert_rows_disabled(camera, (MATTE,))
    else:
        assert_rows_enabled(camera, (MATTE,))
    camera.press('back')
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Show MATTE grayed in RAW, RAW+JPEG and continuous drive')
def matte_availability(camera, guide):
    _quality(camera, guide, 'FINE', 0, 0)
    with guide.step('View MATTE with FINE selected'):
        _view(camera, guide, disabled=False)

    _quality(camera, guide, 'FINE+RAW', 2, 2)
    with guide.step('View MATTE with FINE+RAW selected'):
        _view(camera, guide, disabled=True)

    _quality(camera, guide, 'RAW', 4, 1)
    with guide.step('View MATTE with RAW selected'):
        _view(camera, guide, disabled=True)

    _quality(camera, guide, 'FINE', 0, 0)
    select_burst_drive(camera, guide)
    assert value(camera, 'cont_mode') == 1
    with guide.step('View MATTE in continuous drive'):
        _view(camera, guide, disabled=True)
    select_single_drive(camera, guide)
    assert value(camera, 'cont_mode') == 0
