"""Host C checks for button-remap (AE-L -> Movie REC)."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[4]
MOD = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")


class ButtonRemapHostTests(unittest.TestCase):
    def test_filter_rewrite_suppression_and_restore(self):
        # Not under MOD: a scratch check.c in the source tree is a stray mod input.
        output = ROOT / "out"
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="button-remap-", dir=output) as temporary:
            directory = Path(temporary)
            source = directory / "check.c"
            source.write_text(r'''
#include <assert.h>
#include "fm_button_remap.h"

#define X70_MENU_KEY_PRESS 0u
#define X70_MENU_KEY_REPEAT 0x40u
#define X70_MENU_KEY_RELEASE 0x80u
#define X70_MENU_KEY_TO_STOCK(code) (-0x100 - (int)(code))

static int settings_saves;
void FM_ButtonRemap_settingsChanged(void) { ++settings_saves; }

int main(void)
{
    /* Default: AE-L passes through untouched. */
    assert(FM_ButtonRemap_aeLock() == FM_BUTTON_REMAP_DEFAULT);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 0, 0) == 0);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_RELEASE, 3, 0, 0, 0) == 0);
    assert(FM_buttonRemapProbe.passthrough_ael == 2u);
    assert(FM_buttonRemapProbe.press_rewrites == 0u);

    /* Enable AE-L -> Movie REC remap. */
    FM_ButtonRemap_setAeLock(FM_BUTTON_REMAP_MOVIE_REC);
    assert(FM_ButtonRemap_aeLock() == FM_BUTTON_REMAP_MOVIE_REC);
    assert(settings_saves == 1);

    /* In live view (REC, no menu, no Focal UI, not hidden): press rewrites to MOVIE_REC (44);
     * lib/input sends its repeats and release on as that key. */
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 0, 0) ==
           X70_MENU_KEY_TO_STOCK(FM_KEY_MOVIE_REC));
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_REPEAT, 3, 0, 0, 0) == 0);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_RELEASE, 3, 0, 0, 0) == 0);
    assert(FM_buttonRemapProbe.press_rewrites == 1u);

    /* Second press also rewrites to MOVIE_REC (44) to stop recording. */
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 0, 0) ==
           X70_MENU_KEY_TO_STOCK(FM_KEY_MOVIE_REC));
    assert(FM_buttonRemapProbe.press_rewrites == 2u);

    /* Other buttons always pass through untouched. */
    assert(FM_ButtonRemap_filterEvent(1u, X70_MENU_KEY_PRESS, 3, 0, 0, 0) == 0);    /* MENU/OK */
    assert(FM_ButtonRemap_filterEvent(42u, X70_MENU_KEY_PRESS, 3, 0, 0, 0) == 0);   /* Q */
    assert(FM_ButtonRemap_filterEvent(8227u, X70_MENU_KEY_PRESS, 3, 0, 0, 0) == 0); /* AF-L */

    /* Suppressed in playback, stock menu, Focal UI, or hidden feature. */
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 4, 0, 0, 0) == 0);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 1, 0, 0) == 0);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 1, 0) == 0);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 0, 1) == 0);

    /* Restore default -> AE-L passes through again. */
    FM_ButtonRemap_restoreDefaults();
    assert(FM_ButtonRemap_aeLock() == FM_BUTTON_REMAP_DEFAULT);
    assert(settings_saves == 2);
    assert(FM_ButtonRemap_filterEvent(FM_KEY_AE_LOCK, X70_MENU_KEY_PRESS, 3, 0, 0, 0) == 0);
    return 0;
}
''')
            mod_inc = (MOD / "include").relative_to(ROOT)
            objects = (
                HostObject(source.relative_to(ROOT), FLAGS, (mod_inc,),
                           optional_warnings=False),
                HostObject((MOD / "button_remap_core.c").relative_to(ROOT), FLAGS,
                           (mod_inc,), optional_warnings=False),
            )
            executable = HostBuilder(ROOT, cc="cc").build_check(
                HostLink("button-remap-host", objects))
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
