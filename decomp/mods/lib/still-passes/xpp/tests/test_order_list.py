"""A still pass whose look the X-Processor Pro and 4 chains have no place for stops the build.

The chain keeps one place per listed look (FM_XPP_STILL_LOOKS, fm_xpp_still_looks.h). A pass at another order
would compile and then never run, with a menu row and a saved setting but no effect in the photograph."""
from pathlib import Path
import re
import subprocess

import pytest

STILL = Path(__file__).resolve().parents[2]
LIB = STILL.parent
PASS = '''
#include <stddef.h>
#include "fm_still_feature.h"
#include "fm_look_order.h"
static const FM_StillPass pass;
static const void *latch(const FM_StillShot *shot) { (void)shot; return 0; }
FM_STILL_PASS(probe, 1, %s, .pass = &pass, .latch = latch);
'''


def compiled(tmp_path, order):
    source = tmp_path / "pass.c"
    source.write_text(PASS % order)
    return subprocess.run(
        ["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-c", str(source), "-o", str(tmp_path / "pass.o"),
         *(f"-I{path}" for path in (STILL / "xpp/include", STILL / "include", LIB / "look-order/include",
                                    LIB / "event/include"))],
        capture_output=True, text=True)


def listed():
    header = (STILL / "xpp/include/fm_xpp_still_looks.h").read_text()
    return re.findall(r"X\((FM_LOOK_\w+)\)", header)


def test_every_listed_look_compiles(tmp_path):
    assert len(set(listed())) == len(listed()) > 0
    for look in listed():
        result = compiled(tmp_path, look)
        assert result.returncode == 0, (look, result.stderr)


@pytest.mark.parametrize("order", ("FM_LOOK_COLOR_SPACE", "960u"))
def test_an_order_without_a_place_stops_the_build(tmp_path, order):
    result = compiled(tmp_path, order)
    assert result.returncode != 0 and "FM_XPP_STILL_LOOKS" in result.stderr, result.stderr
