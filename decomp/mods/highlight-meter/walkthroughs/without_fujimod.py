"""What HIGHLIGHT leaves in the camera's own PHOTOMETRY for a start without FujiMod."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_labels import open_value
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.stock_start import CUSTOM_SETTINGS, Left, left_for_stock, settings_bank
from tools.walkthroughs.target import firmware_id

from .photometry import PHOTOMETRY, selected_photometry

if firmware_id() in CUSTOM_SETTINGS:
    @walkthrough('HIGHLIGHT is MULTI in a start without FujiMod', role='test', feature='highlight_metering')
    def without_fujimod(camera, guide):
        camera.set_focus_mode('mf')  # FACE DETECTION, on by default, needs AF and turns PHOTOMETRY off
        control = settings_bank(camera)
        open_value(camera, PHOTOMETRY)
        with guide.step('Choose HIGHLIGHT'):
            select_value(camera, 3)
        camera.press('menu')
        camera.return_to_shooting()
        assert selected_photometry(camera) == 3
        left = left_for_stock(camera, guide, control)
        with guide.step('HIGHLIGHT after the restart; stock firmware has MULTI'):
            assert left == {'UI_SETP_PHOTOMETRYMODE': Left(control=0, stored=3, stock=0, listed=False)}, left
            assert selected_photometry(camera) == 3
