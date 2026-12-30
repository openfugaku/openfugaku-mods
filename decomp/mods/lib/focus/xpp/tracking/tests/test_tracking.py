"""Which value each reader of the AF-C custom set asks a feature about, and how long
the tracker keeps the subject. Stock is C twins."""
import shutil
import subprocess
from pathlib import Path

import pytest

PROVIDER = Path(__file__).resolve().parents[1] / "tracking.c"
STOCK = r'''
unsigned char ui_mode = 3, movie_drive = 0x21;
unsigned char input_focus_mode, ui_capture_state, menu_open;
void set_input(int m, int s, int visible) { input_focus_mode = m; ui_capture_state = s; menu_open = visible; }
unsigned int seen_context;
int FM_FocusTrackingXpp_sensitivity_stock(unsigned int context) { seen_context = context; return 2; }
int FM_FocusTrackingXpp_speed_stock(unsigned int context) { seen_context = context; return 1; }
int FM_FocusTrackingXpp_zone_stock(unsigned int context) { seen_context = context; return 0; }
void camera(int mode, int drive) { ui_mode = (unsigned char)mode; movie_drive = (unsigned char)drive; }

/* What stock's tracker does with a distance that jumped, and no more: 100 records, the time
 * from the sensitivity at the first one, and no jump taken at its first measurement but with 0. */
_Alignas(4) unsigned char af_tracker_state[0x10], records[100][0x15a0];
unsigned int af_tracker_hold;
unsigned char *af_tracker_followed;
unsigned int longest;                                   /* the longest time a call was given */
static int jumped, back;
unsigned char *af_tracker_record(int index) { return records[index % 100]; }
void af_tracker(void)
{
    unsigned char *const r = af_tracker_record(*(unsigned short *)(af_tracker_state + 6));
    const unsigned int n = af_tracker_state[0xb], now = *(unsigned int *)(r + 0x1580);
    if (!r[0xc]) {
        af_tracker_hold = 107 * n * n / 10 + 332 * n + 1;
        jumped = back = 0;
    }
    if (af_tracker_hold > longest) longest = af_tracker_hold;
    const int place = r[0xc] ? *(short *)(af_tracker_followed + 0x1572) : 0;
    const int position = *(short *)(r + 0x1578), jump = position > place ? position - place : place - position;
    *(short *)(r + 0x1572) = (short)place;
    r[0x153a] = 1;
    if (r[0xc] && r[0x1577] < 2 && jump > 100) {
        const int waits = !jumped || now - *(unsigned int *)(af_tracker_followed + 0x1580) < af_tracker_hold;
        ++jumped;
        if (n && waits) return;
        r[0x153a] = 3;
    } else if (r[0xc] && r[0x1577] >= 2) return;
    else if (jumped > 8) {                              /* back after a while: seen twice before it counts */
        jumped = 0;
        back = 1;
        return;
    } else r[0x153a] = back && now - *(unsigned int *)(af_tracker_followed + 0x1580) >= af_tracker_hold ? 3 : 0;
    jumped = back = 0;
    *(short *)(r + 0x1572) = (short)position;
    af_tracker_followed = r;
}
'''
MAIN = r'''
#include <assert.h>
#include "tracking.c"

extern unsigned int seen_context;
void camera(int mode, int drive);
void set_input(int, int, int);
static int asked, last_stock, zone_held;
static enum FM_FocusTrackingValue last;

static int feature(enum FM_FocusTrackingValue value, int stock, int held)
{
    zone_held = held;
    ++asked;
    last = value;
    last_stock = stock;
    return 40 + (int)value;
}
static int call(int (*hook)(unsigned int *))
{
    unsigned int args[4] = {123, 7, 8, 9};
    seen_context = 0;
    assert(hook(args) == 1 && seen_context == 123 && args[1] == 7 && args[2] == 8 && args[3] == 9);
    return (int)args[0];
}
static int stock(void)
{
    return call(hook_af_tracking_sensitivity) == 2 && call(hook_af_tracking_speed) == 1 && call(hook_af_tracking_zone) == 0;
}

/* One measurement every 60 ms, as the camera calls the tracker. NONE: nothing was measured. */
enum { NONE = 0x7fff };
extern unsigned int longest;
extern void *const hook_af_tracker_call;
static unsigned int clock, number;
static int wait_for, moving_for = -1;                   /* -1: stock's time */

static int waiting(enum FM_FocusTrackingValue value, int stock, int held)
{
    (void)held;
    if (value == FM_FOCUS_TRACKING_MOVING) return moving_for < 0 ? stock : moving_for;
    assert(value == FM_FOCUS_TRACKING_FARTHER);
    return stock < wait_for ? wait_for : stock;
}
static void start(int sensitivity, int milliseconds)
{
    number = 0;
    wait_for = milliseconds;
    af_tracker_state[STATE_SENSITIVITY] = (unsigned char)sensitivity;
}
static int measure(int position)
{
    unsigned char *const record = af_tracker_record((int)number);
    const unsigned char sensitivity = af_tracker_state[STATE_SENSITIVITY];
    *(volatile unsigned short *)(af_tracker_state + STATE_INDEX) = (unsigned short)number;
    record[RECORD_NUMBER] = number > 200 ? 200 : (unsigned char)number;
    *(unsigned short *)(record + RECORD_DEPTH) = 10;
    record[RECORD_STATUS] = position == NONE ? 2 : 0;
    *(short *)(record + RECORD_POSITION) = (short)(position == NONE ? 0 : position);
    *(unsigned int *)(record + RECORD_TIME) = clock += 60;
    ++number;
    ((void (*)(void))hook_af_tracker_call)();
    assert(af_tracker_hold == 107u * sensitivity * sensitivity / 10 + 332u * sensitivity + 1);
    assert(af_tracker_state[STATE_SENSITIVITY] == sensitivity);         /* both are stock's again */
    return *(const short *)(record + RECORD_TARGET);
}
/* Milliseconds until the target leaves the place it has, 0 when it stays for count measurements. */
static int leaves(int position, int count)
{
    const int place = followed.place;
    int at = 0;
    for (int i = 1; i <= count; ++i)
        if (measure(position) != place && !at) at = i * 60;
    return at;
}
static void subject(void)
{
    for (int i = 0; i < 10; ++i) assert(measure(1000) == 1000);
}
/* The longest time without a measurement taken, for a subject that goes `step` further at each of them. */
static int longestWait(int step, int count)
{
    int untaken = 0, most = 0;
    for (int i = 1; i <= count; ++i) {
        const int position = 1000 + step * i;
        untaken = measure(position) == position ? 0 : untaken + 1;
        if (untaken > most) most = untaken;
    }
    return most * 60;
}
static void moving_test(void)
{
    FM_Focus_setTracking(waiting);
    set_input(6, 1, 0);
    for (int way = -1; way <= 1; way += 2)                              /* each step is a jump for stock */
        for (int n = 0; n <= 4; ++n) {
            static const int stock[] = {0, 300, 660, 1080, 1440};
            moving_for = -1;
            start(n, 0);
            subject();
            assert(longestWait(150 * way, 60) == stock[n]);
            moving_for = 0;
            start(n, 2400);
            subject();
            FM_FocusTrackingXpp_moved = 0;
            /* Closer and with a sensitivity of 0, stock's own time ends sooner. */
            const bool sooner = !n && way > 0;
            assert(longestWait(150 * way, 60) == (sooner ? 60 : 240) && FM_FocusTrackingXpp_moved == (sooner ? 0 : 12));
        }
    moving_for = 0;
    /* The background: one measurement on the edge of the subject, then noise. */
    start(2, 1500);
    subject();
    assert(measure(550) == 1000);
    for (int i = 0; i < 22; ++i) assert(measure(100 - i % 3 * 9) == 1000);
    assert(measure(1000) == 1000 && measure(1000) == 1000);
    /* It goes on, but by less than the depth of focus. */
    start(2, 1500);
    subject();
    for (int i = 0; i < 6; ++i) assert(measure(880 - 4 * i) == 1000);
    assert(!followed.moving);
    /* A subject lost while it walks, and standing when it is seen again. */
    start(2, 2400);
    subject();
    for (int i = 1; i <= 10; ++i) assert(measure(1000 - 60 * i) == 1000 - 60 * i);
    assert(measure(NONE) == 400 && measure(NONE) == 400);
    assert(measure(220) == 400 && measure(220) == 400 && measure(220) == 220);
    /* What it could not have reached is the background. */
    for (int i = 1; i <= 10; ++i) assert(measure(220 - 60 * i) == 220 - 60 * i);
    assert(leaves(-2000, 60) == 2400);
    /* A long gap after movement must not waive the wait on the first background reading. */
    start(2, 2400);
    subject();
    for (int i = 1; i <= 4; ++i) assert(measure(1000 - 150 * i) == 1000);
    assert(followed.moving);
    for (int i = 0; i < 8; ++i) assert(measure(NONE) == 1000);
    assert(measure(-2000) == 1000);
    /* Movies and single AF keep stock's time. */
    for (int still = 0; still < 2; ++still) {
        camera(3, still ? 0x21 : 0x2c);
        set_input(still ? 2 : 6, 1, 0);
        start(2, 2400);
        subject();
        assert(longestWait(-150, 40) == 660);
    }
    set_input(6, 1, 0);
    moving_for = -1;
}
static void tracker_test(void)
{
    enum { AWAY = 100, CLOSER = 1900 };
    static const int stock[] = {60, 360, 720, 1140, 1500};
    static const struct { int wait, away; } waits[] = {{0, 0}, {1500, 1500}, {2400, 2400}};
    FM_Focus_setTracking(waiting);
    set_input(6, 1, 0);
    for (int n = 0; n <= 4; ++n)
        for (unsigned int w = 0; w < 3; ++w) {
            const int away = waits[w].away > stock[n] ? waits[w].away : stock[n];
            start(n, waits[w].wait);
            subject();
            assert(leaves(AWAY, 60) == away);                           /* the background, for good */
            assert(leaves(1000, 60) == stock[n] + (w && !n ? 60 : 0));  /* back to the subject: closer, stock's time */
            assert(leaves(CLOSER, 60) == stock[n] + (w && !n ? 60 : 0));
            assert(leaves(1000, 60) == stock[n] + (w && !n ? 60 : 0));  /* what was in front is gone */
            assert(leaves(AWAY, 60) == away);
        }
    FM_FocusTrackingXpp_away = FM_FocusTrackingXpp_kept = 0;
    start(2, 2400);
    subject();
    assert(!leaves(AWAY, 38) && measure(1010) == 1000 && measure(1010) == 1010);    /* covered for 2.3 s, found again */
    assert(FM_FocusTrackingXpp_away == 1 && FM_FocusTrackingXpp_kept == 1);
    assert(!leaves(AWAY, 5) && measure(1000) == 1000);                  /* 0.3 s: stock keeps that too */
    assert(FM_FocusTrackingXpp_away == 2 && FM_FocusTrackingXpp_kept == 1);
    for (int i = 0; i < 38; ++i) assert(measure(i % 3 ? AWAY : NONE) == 1000);  /* failed measurements between */
    assert(measure(1000) == 1000 && measure(1000) == 1000 && FM_FocusTrackingXpp_kept == 2);
    assert(leaves(AWAY, 60) == 2400 && FM_FocusTrackingXpp_kept == 2);  /* gone for good: not kept */
    start(2, 2400);
    subject();
    assert(!leaves(AWAY, 8) && !leaves(CLOSER, 1));                     /* 0.54 s without the subject, */
    assert(leaves(CLOSER, 60) == 720 - 540);                            /* and what is there now is closer */
    longest = 0;
    start(2, 2400);
    subject();
    for (int i = 1; i <= 40; ++i) assert(measure(1000 - 60 * i) == 1000 - 60 * i);  /* walks away: no jump */
    assert(longest == 707);

    /* Stock has 100 records: the followed one is let go before it is written over. */
    start(4, 30000);
    subject();
    assert(leaves(AWAY, 99) == 82 * 60);

    camera(3, 0x2c);                                                    /* a movie keeps stock's time */
    start(2, 2400);
    subject();
    assert(leaves(AWAY, 60) == 720);
    camera(3, 0x21);
    for (int mode = 0; mode <= 8; ++mode) {                             /* so do manual focus and single AF */
        set_input(mode, 1, 0);
        start(2, 2400);
        subject();
        assert(leaves(AWAY, 60) == (mode < 5 || mode > 7 ? 720 : 2400));
    }
    set_input(7, 1, 1);
    start(2, 2400);
    subject();
    assert(leaves(AWAY, 60) == 720);
    set_input(7, 1, 0);
    FM_Focus_setTracking(0);
    start(0, 2400);
    subject();
    assert(leaves(AWAY, 60) == 60);
}

int main(void)
{
    assert(stock() && !asked);                          /* nobody registered */
    FM_Focus_setTracking(feature);
    assert(call(hook_af_tracking_sensitivity) == 40 && last == FM_FOCUS_TRACKING_SENSITIVITY && last_stock == 2);
    assert(call(hook_af_tracking_speed) == 41 && last == FM_FOCUS_TRACKING_SPEED && last_stock == 1);
    assert(call(hook_af_tracking_zone) == 42 && last == FM_FOCUS_TRACKING_ZONE && last_stock == 0 && asked == 3);
    camera(3, 0x2c);                                    /* a movie */
    assert(stock());
    camera(4, 0x21);                                    /* playback */
    assert(stock() && asked == 3);
    camera(3, 0x21);
    assert(!stock() && asked == 4);
    FM_Focus_setTracking(0);
    assert(stock() && asked == 4);
    FM_Focus_setTracking(feature);
    for (int mode = 0; mode <= 8; ++mode)
        for (int state = 0; state < 5; ++state)
            for (int menu = 0; menu < 2; ++menu) {
                set_input(mode, state, menu);
                assert(call(hook_af_tracking_zone) == 42);
                assert(zone_held == (mode == 7 && state == 1 && !menu));
            }
    tracker_test();
    moving_test();
    return 0;
}
'''


def test_tracking(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    main, stock, program = tmp_path / "main.c", tmp_path / "stock.c", tmp_path / "main"
    main.write_text(MAIN)
    stock.write_text(STOCK)
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", f"-I{PROVIDER.parent / 'tests/stubs'}",
                    f"-I{PROVIDER.parent}", "-o", program, main, stock], check=True)
    subprocess.run([program], check=True)
