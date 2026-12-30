"""What a feature sees of the phase limits and a request's points, and what its answers change. Stock is C twins."""
import shutil
import subprocess
from pathlib import Path

import pytest

PROVIDER = Path(__file__).resolve().parents[1] / "phase.c"
MAIN = r'''
#include <assert.h>
#include <string.h>
#include "phase.c"

#define SITE(name) const char name[1];
SITE(af_light_single_call) SITE(af_light_zone_call) SITE(af_light_half_call) SITE(af_zone_result_call)
SITE(af_reading_limit_call) SITE(af_last_window_call) SITE(af_last_window_other_call)
SITE(af_lens_limit_c7_call) SITE(af_lens_limit_c9_call) SITE(af_lens_limit_cb_call) SITE(af_lens_limit_cd_call)
SITE(af_lens_limit_cf_call) SITE(af_lens_limit_d1_call) SITE(af_lens_limit_d3_call)
SITE(af_stop_limit_c7_call) SITE(af_stop_limit_c9_call) SITE(af_stop_limit_cb_call) SITE(af_stop_limit_cd_call)
SITE(af_stop_limit_cf_call) SITE(af_stop_limit_d1_call) SITE(af_stop_limit_d3_call)
unsigned char *request_copy(void);
unsigned char *phase_control(void);
#define copy (request_copy())
#define control (phase_control())

static _Alignas(4) unsigned char owner[0x40], results[RECORDS + MAX_POINTS * RECORD];
static int asked, zone_calls, answer;
static enum FM_FocusPhaseLimit last;
static struct FM_FocusPhasePoints seen;
static short seen_positions[MAX_POINTS];

unsigned int cfgstore_get8_wrapper(unsigned int key) { return key & 255; }
int af_config_signed_byte(unsigned int key) { return -(int)(key & 15); }
int af_defocus_to_position(int position, unsigned int lens, int amount) { return position + (int)lens * amount; }
/* Stock stores its own choice over record 0. */
void af_zone_result(void *const *arguments) { ++zone_calls; store(arguments[1], 1111); }

static int limit(enum FM_FocusPhaseLimit which, int stock)
{
    ++asked;
    last = which;
    return which == FM_FOCUS_PHASE_CONTINUOUS_LIGHT || which == FM_FOCUS_PHASE_HALF_PRESS_LIGHT ? stock - 1 : stock + 1;
}
static bool choose(const struct FM_FocusPhasePoints *points, int *position)
{
    seen = *points;
    memcpy(seen_positions, points->positions, (size_t)points->count * sizeof(short));
    assert(FM_Focus_phaseDefocus(70) == 500 + 3 * 70);
    *position = 2222;
    return answer;
}
static int position(void) { return *(short *)(results + RECORDS + RECORD_POSITION); }
static void request(int type, int points, int areas, int class)
{
    void *arguments[2] = {owner + 12, results};
    int i;
    memset(owner, 0, sizeof owner);
    memset(results, 0, sizeof results);
    memset(&seen, 0, sizeof seen);
    owner[2] = (unsigned char)areas;
    owner[12] = (unsigned char)type;
    owner[13] = (unsigned char)points;
    copy[COPY_CLASS] = (unsigned char)class;
    *(short *)(copy + COPY_LENS_POSITION) = 500;
    copy[COPY_LENS] = 3;
    for (i = 0; i < points && i < MAX_POINTS; ++i) {    /* every third point failed */
        *(unsigned int *)(results + RECORDS + i * RECORD + RECORD_STATUS) = i % 3 == 2 ? 2 : (unsigned int)(i % 3);
        *(short *)(results + RECORDS + i * RECORD + RECORD_POSITION) = (short)(10 * i - 40);
    }
    zone_calls = 0;
    zoneResult(arguments);
    assert(zone_calls == 1);
}

int main(void)
{
    static const struct FM_FocusPhase both = {limit, choose}, none = {0, 0};
    assert(aperture(0x100c7) == 0xc7 && light(0x100c1) == -1);
    request(4, 9, 0, 3);                                /* nobody registered: stock */
    assert(position() == 1111);
    FM_Focus_setPhase(&none);
    assert(aperture(0x100c7) == 0xc7 && light(0x100c1) == -1);
    assert(halfPressLight(0x100c3) == -3 && readings(0x1007b) == 0x7b && lastWindow(0x10086) == 0x86);
    request(4, 9, 0, 3);
    assert(position() == 1111);

    FM_Focus_setPhase(&both);
    assert(aperture(0x100c7) == 0xc8 && light(0x100c1) == -2 && asked == 2);
    assert(halfPressLight(0x100c3) == -4 && last == FM_FOCUS_PHASE_HALF_PRESS_LIGHT);
    assert(readings(0x1007b) == 0x7c && last == FM_FOCUS_PHASE_READINGS);
    assert(lastWindow(0x10086) == 0x87 && last == FM_FOCUS_PHASE_LAST_WINDOW);
    control[CONTROL_TYPE] = 2;                          /* a movie keeps stock's window */
    assert(lastWindow(0x10086) == 0x86 && asked == 5);
    answer = 0;
    request(4, 9, 0, 3);
    assert(position() == 1111 && seen.count == 6 && seen.points == 9 && !seen.single_area);
    assert(seen_positions[0] == -40 && seen_positions[1] == -30 && seen_positions[2] == -10); /* before stock's store */
    answer = 1;
    request(4, 9, 0, 3);
    assert(position() == 2222 && *(short *)(results + 4) == 2222 && *(unsigned int *)results == 0);
    request(4, 9, 1, 1);
    assert(seen.single_area);
    request(4, 9, 1, 3);
    assert(!seen.single_area && seen.count == 6);
    request(4, MAX_POINTS, 0, 3);
    assert(position() == 2222 && seen.points == MAX_POINTS);
    request(4, MAX_POINTS + 1, 0, 3);                   /* more than a request holds: stock */
    assert(position() == 1111 && !seen.count);
    request(4, 0, 0, 3);
    assert(position() == 1111 && !seen.count);
    request(1, 9, 0, 0);                                /* another type of request */
    assert(position() == 1111 && !seen.count);
    return 0;
}
'''


def test_phase(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    source, program = tmp_path / "main.c", tmp_path / "main"
    stock = tmp_path / "stock.c"
    stock.write_text("""
_Alignas(4) unsigned char af_request[0xac], af_phase_control[0x80];
unsigned char *request_copy(void) { return af_request; }
unsigned char *phase_control(void) { return af_phase_control; }
""")
    source.write_text(MAIN)
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", f"-I{PROVIDER.parent / 'tests/stubs'}",
                    f"-I{PROVIDER.parent}", "-o", program, source, stock], check=True)
    subprocess.run([program], check=True)
