"""X-T3 5.11 emulator coverage of the I.Q. tab mod rows of Focalized UI's menu (T11a, part 1): aspect-ratio,
framing-guideline (SURROUND VIEW, FRAMING GUIDELINE), color-chrome and clarity. Each row is opened with the
keypad, its next value applied and checked against the mod's own state, then the first value restored.
"""
import pytest

from decomp.mods.focalized_ui.tests.test_xt3_root_native import open_page, root_probe
from decomp.mods.focalized_ui.tests.xt3_mod_rows_support import (CPU_SECONDS, camera, change_and_restore, local_symbol, signed)

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(CPU_SECONDS),
              pytest.mark.timeout(CPU_SECONDS)]


def test_xt3_mod_rows_image_quality(camera):
    assert root_probe(camera)['registered'] == 1 and root_probe(camera)['error'] == 0
    open_page(camera)

    # I.Q. tab: the rows the mods add to the stock list. State is the mod's own variable.
    aspect = camera.mod_address('shape_aspect_ratio')
    surround = camera.mod_address('shape_surround_view')
    guide = camera.mod_address('shape_guide')
    blue = camera.mod_address('color_chrome_blue')
    clarity = local_symbol(camera, 'clarity_value')

    for label, read_state in (('ASPECT RATIO', signed(camera, aspect)),
                              ('SURROUND VIEW', signed(camera, surround)),
                              ('FRAMING GUIDELINE', signed(camera, guide)),
                              ('COLOR CHROME FX BLUE', signed(camera, blue)),
                              ('CLARITY', signed(camera, clarity))):
        change_and_restore(camera, label, read_state)
