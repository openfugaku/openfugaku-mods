"""When entering RAW CONVERSION's list starts a conversion."""
import shutil
import subprocess
from pathlib import Path

import pytest

PROVIDER = Path(__file__).resolve().parents[1]
MAIN = r'''
#include <assert.h>
#include "list.c"

const char raw_conversion_init_call[1];
static volatile unsigned char keep;
extern const volatile unsigned char raw_conversion_keep_settings __attribute__((alias("keep")));
static const char *path = "A:\\DCIM\\105_FUJI\\DSCF0001.RAF";
static int mode = FM_CAMERA_STATE_PLAYBACK, answer, calls, initialized;

int FM_CameraState_mode(void) { return mode; }
const char *FM_RawConversionSamples_selectedPath(void) { return path; }
void raw_conversion_init(unsigned int force) { (void)force; ++initialized; assert(!current || calls); }
static void handler(int opened) { answer = opened; ++calls; }
static int enter(unsigned int force)
{
    const int before = initialized;
    answer = -1;
    calls = 0;
    initialize(force);
    assert(initialized == before + 1);
    return answer;
}

int main(void)
{
    assert(enter(0) == -1);
    FM_RawConversionSamples_setListHandler(handler);
    assert(enter(0) == 1);      /* a conversion starts */
    keep = 1;
    assert(enter(0) == 0);      /* back from the preview */
    assert(enter(1) == 1);      /* stock sets its rows again */
    assert(enter(0) == 0);
    path = "A:\\DCIM\\105_FUJI\\DSCF0002.RAF";
    assert(enter(0) == 1);      /* another picture */
    assert(enter(0) == 0);
    keep = 0;
    assert(enter(0) == 1);
    return 0;
}
'''


def test_opened(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    source, program = tmp_path / "main.c", tmp_path / "main"
    source.write_text(MAIN)
    subprocess.run([compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror", f"-I{PROVIDER / 'tests/stubs'}",
                    f"-I{PROVIDER}", "-o", program, source], check=True)
    subprocess.run([program], check=True)
