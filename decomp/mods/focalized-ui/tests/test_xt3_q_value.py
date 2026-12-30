"""Host check of the X-T3's Q tile values in MENU STYLE X100VI (xt3_q_value_check.c)."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
MODS = MOD.parent
ROOT = MODS.parents[1]

INCLUDES = (
    MOD,
    HostHeader("focal_components.h", '#include "focal_list_page.h"'),
    MODS / "lib/focal/components/include",
    MODS / "lib/focal-host/include",
    MODS / "lib/focal/xpp-menu-model/include",
    MODS / "lib/focal/ui/include",
    MODS / "lib/focal/motion/include",
    MODS / "lib/clay/include",
    MODS / "lib/memory/include",
    MODS / "lib/gpu/include",
    MODS / "lib/screen/include",
    MODS / "lib/rect/include",
    MODS / "lib/vectors/include",
    MODS / "lib/icons/include",
)
# Only the tile reading is linked: the page's other entry points are dropped with their callees.
FLAGS = ("-std=gnu11", "-Wall", "-ffunction-sections", "-fdata-sections", "-include", str(MODS / "targets/xt3-511.h"))


def test_a_half_step_tile_draws_its_value_beside_the_badge():
    objects = tuple(HostObject(source, FLAGS, INCLUDES, optional_warnings=False)
                    for source in (MOD / "xt3_q_content.c", MOD / "tests/xt3_q_value_check.c"))
    executable = HostBuilder(ROOT, cc="cc").build_check(
        HostLink("focalized-ui-xt3-q-value", objects, libraries=("-Wl,-dead_strip",)))
    subprocess.run([executable], check=True, timeout=10)
