"""LIGHT LEAKS on the X-T3: I.Q. > FILM EFFECTS > LIGHT LEAKS > LEAKS > STRONG sets light_leaks_level.

Part of the combined X-T3 film-effects round: the boot (fujimod, the four film-effect mods, focalized-ui) is shared with
the other three menu tests (xt3_film_effects_boot). Focal is driven by native input only; the mod's own state variable
is read back after the apply.

    .venv/bin/python -m pytest decomp/mods/light-leaks/xp4/tests/test_xt3_light_leaks_menu.py -v
"""
from pathlib import Path
import sys

import pytest

from decomp.mods.lib.xpp_still.xp4.tests.xt3_film_effects_boot import CPU_SECONDS, choose_row_value, film_effects_camera, mod_int  # noqa: E402

pytestmark = [pytest.mark.slow, pytest.mark.timeout(CPU_SECONDS)]


@pytest.fixture(scope='module')
def camera():
    return film_effects_camera()


def test_light_leaks_menu_applies_through_focal(camera):
    assert mod_int(camera, 'light_leaks_level') == 0
    choose_row_value(camera, ('FILM EFFECTS', 'LIGHT LEAKS'), 'LEAKS', 'STRONG', 'light_leaks')
    assert mod_int(camera, 'light_leaks_level') == 2     # STRONG is index 2 of OFF, SUBTLE, STRONG
