"""A bug report while the still effects hold their spare memory: GRAIN EFFECT
STRONG with SIZE LARGE, COLOR CHROME EFFECT STRONG and COLOR CHROME FX BLUE
STRONG, one photograph, then the report's QR, then MENU and Q still draw."""
from io import BytesIO

from PIL import Image
import zxingcpp

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from .report import complete_report_captures, dismiss, long_press, shortcut_name, wait

# lib/memory/exr2/provider.c: SPARE_RESERVATIONS {start, end} words.
RESERVATIONS = 16


def _reservations(camera):
    """The EXR II ledger's held spans: what spare memory held when the report
    asked for its own."""
    if 'spare' not in camera.symbols:
        return None
    raw = bytes(camera.board.read_memory(camera.symbols['spare'], RESERVATIONS * 8, 0))
    words = [int.from_bytes(raw[i:i + 4], 'little') for i in range(0, len(raw), 4)]
    return [dict(start=hex(start), bytes=end - start)
            for start, end in zip(words[::2], words[1::2]) if end]


@needs_built('film-grain', 'color-chrome')
@still_capture_inputs
@walkthrough('Take a bug report with grain LARGE and Color Chrome STRONG')
def with_still_effects(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_size_item', 1, 'LARGE')
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'color_chrome_blue_item', 2, 'STRONG')
    camera.return_to_shooting()
    with guide.step('Press the shutter to take a photo'):
        camera.take_photo()
    guide.report['spare_before_report'] = _reservations(camera)
    with complete_report_captures(camera):
        with guide.step(f'Hold the {shortcut_name(camera)}', hold=2):
            with guide.action():
                long_press(camera)
                wait(camera, lambda: camera.word('report_phase') in (4, 5), 30)
                guide.report['spare_at_report'] = _reservations(camera)
                assert camera.word('report_phase') == 4, hex(camera.word('report_error') & 0xffffffff)
                wait(camera, lambda: camera.word('report_visible') == 1, 30)
            barcode = zxingcpp.read_barcode(Image.open(BytesIO(camera.capture().png())))
            assert barcode is not None and barcode.text, 'the report shows its QR'
        with guide.step('Press DISP/BACK'):
            with guide.action():
                dismiss(camera)
    with guide.step('Press MENU'):
        camera.press('menu')
        camera.wait_until(camera.menu_active, 'the menu draws after the report', seconds=15)
        assert camera.focalized_ui_menu.open(camera.board)
    camera.return_to_shooting()
    camera.press('q', navigation=True)
    with guide.step('Press Q'):
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 2
                          and camera.focalized_ui_display.owns_display(camera.board),
                          'the Q menu draws after the report', seconds=15)
    camera.half_press_shutter()
