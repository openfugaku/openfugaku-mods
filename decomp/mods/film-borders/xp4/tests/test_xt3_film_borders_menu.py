"""FILM BORDERS on the X-T3: I.Q. > FILM EFFECTS > FILM BORDERS > BORDERS > ON sets borders_enabled.

Part of the combined X-T3 film-effects round: the boot (fujimod, the four film-effect mods, focalized-ui) is shared with
the other three menu tests (xt3_film_effects_boot). Focal is driven by native input only; the mod's own state variable
is read back after the apply.

    .venv/bin/python -m pytest decomp/mods/film-borders/xp4/tests/test_xt3_film_borders_menu.py -v
"""
from pathlib import Path
import sys

import pytest

from decomp.mods.lib.xpp_still.xp4.tests.xt3_film_effects_boot import CPU_SECONDS, choose_row_value, film_effects_camera, mod_int  # noqa: E402

pytestmark = [pytest.mark.slow, pytest.mark.timeout(CPU_SECONDS)]


@pytest.fixture(scope='module')
def camera():
    return film_effects_camera()


def test_film_borders_menu_applies_through_focal(camera):
    assert mod_int(camera, 'borders_enabled') == 0
    choose_row_value(camera, ('FILM EFFECTS', 'FILM BORDERS'), 'BORDERS', 'ON', 'film_borders')
    assert mod_int(camera, 'borders_enabled') == 1     # ON is index 1 of OFF, ON
