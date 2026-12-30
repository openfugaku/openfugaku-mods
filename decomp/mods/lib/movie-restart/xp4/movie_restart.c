/* Movie live view restart, X-T4 2.12.
 *
 * The UI sends the whole camera state with rec_setparam, and the recorder restarts the view when a field that matters to
 * it has changed. With nothing changed it does not. The camera's own menu sets one bit of uwPowerSaveTimingInfo as it opens
 * and clears it as it closes, and each restarts the view. This does the same without a menu. The bit must not stay set, so
 * the restart is over only once the recorder's copy has it clear.
 *
 * rec_setparam copies the state into one buffer for the recorder. A second one sent too early would overwrite the first,
 * so it waits until the view has restarted. */
#include <stdint.h>

#include "x70mod.h"
#include "x70_menu.h"
#include "x70_timer_clock.h"
#include "fm_event.h"
#include "fm_work.h"
#include "../include/fm_movie_restart.h"

FM_EVENT_DEFINE(FM_MovieRestartNeeded);

enum {
    CHECK_MS = 50,
    QUIET_MS = 500,     /* without a menu or another change; the camera's own menu restarts the view as it closes */
    RESTARTED_MS = 100, GIVE_UP_MS = 2000, LOST_MS = 1000,
    MODE_MOVIE = 0x2d, UI_REC = 3, CAPTURE_RUNNING = 4,
};
enum { MENU_SESSION = 0x2 }; /* of uwPowerSaveTimingInfo */
enum step { IDLE, WAITING, SHOWN, FINISHED };

extern volatile unsigned char menu_open, ui_mode;
extern const volatile uint8_t input_record_mode, movie_capture_state;
extern const volatile uint32_t movie_view_setup; /* another value for every view */
extern uint8_t *volatile movie_session_ctrl_ptr;
extern int rec_setparam(void);
extern int rec_setparam_blocked(void);
extern void movie_state_refresh(unsigned int zero);
extern void movie_state_set_power_timing(unsigned int bits);
extern const volatile uint16_t movie_state_power_timing, movie_sent_power_timing; /* the UI's, the recorder's copy */

static X70_SHARED volatile int posted, askedAgain;
static X70_SHARED volatile int arrived; /* the recorder has had the bit; a new movie size takes it longer */
static X70_SHARED volatile unsigned int quietSince, sentAt, postedAt;
static X70_SHARED volatile int ready; /* timers can start */
static X70_SHARED volatile uint32_t oldView;
/* For walkthroughs: the restarts since power-on, and where one stands. */
X70_SHARED volatile uint32_t FM_MovieRestartXp4_count;
X70_SHARED volatile int FM_MovieRestartXp4_step;

/* The recorder's control block: null before the first clip, all ones after one. */
static int recording(void)
{
    uint32_t session = (uint32_t)(uintptr_t)movie_session_ctrl_ptr;

    return session != 0u && session != 0xffffffffu;
}

/* The recorder's copy has the bit until the camera's own menu has closed there too; that restarts the view by itself. */
static int standby(void)
{
    return !menu_open && !(movie_sent_power_timing & MENU_SESSION) && ui_mode == UI_REC &&
           input_record_mode == MODE_MOVIE && !recording() && movie_capture_state == CAPTURE_RUNNING;
}

static void show(void)
{
    int needed = 0;

    posted = 0;
    if (FM_MovieRestartXp4_step != WAITING || !standby() || rec_setparam_blocked()) return; /* the watch comes back */
    FM_MovieRestartNeeded_emit(&(struct FM_MovieRestartNeeded){&needed});
    if (!needed) {
        FM_MovieRestartXp4_step = FINISHED;
        return;
    }
    oldView = movie_view_setup;
    sentAt = FM_TimerClock_milliseconds();
    arrived = 0;
    movie_state_refresh(0);
    movie_state_set_power_timing(movie_state_power_timing | MENU_SESSION);
    (void)rec_setparam();
    ++FM_MovieRestartXp4_count;
    FM_MovieRestartXp4_step = SHOWN;
}

/* On every way out, and again until the recorder has it. A clip that has started meanwhile is left alone, and playback,
 * where the recorder is not sent a state, is waited out. */
static void hide(void)
{
    posted = 0;
    if (FM_MovieRestartXp4_step != SHOWN) return;
    if (menu_open) { /* the camera's own menu has the bit now, and clears it as it closes */
        FM_MovieRestartXp4_step = FINISHED;
        return;
    }
    if (ui_mode == UI_REC && !recording()) movie_state_refresh(0); /* stock may have put an older copy of the state back */
    movie_state_set_power_timing(movie_state_power_timing & ~(unsigned int)MENU_SESSION);
    if (ui_mode != UI_REC || recording() || rec_setparam_blocked()) return; /* the watch comes back */
    oldView = movie_view_setup;
    sentAt = FM_TimerClock_milliseconds();
    (void)rec_setparam();
}

static void post(void (*work)(void))
{
    posted = 1;
    postedAt = FM_TimerClock_milliseconds();
    if (x70_menu_post(work)) posted = 0; /* tried again at the next check */
}

static int check(void)
{
    unsigned int now = FM_TimerClock_milliseconds();

    if (FM_MovieRestartXp4_step == FINISHED) return 1;
    if (posted && now - postedAt < LOST_MS) return 0;
    if (FM_MovieRestartXp4_step == SHOWN) {
        int ours = movie_state_power_timing & MENU_SESSION, theirs = movie_sent_power_timing & MENU_SESSION;
        unsigned int waited = now - sentAt;

        if (theirs) arrived = 1;
        if (recording() || (!ours && ui_mode != UI_REC)) return 0;
        if (!ours && !theirs && waited >= (arrived ? RESTARTED_MS : GIVE_UP_MS)) {
            FM_MovieRestartXp4_step = FINISHED;
            return 1;
        }
        if ((theirs && movie_view_setup != oldView && movie_capture_state == CAPTURE_RUNNING && waited >= RESTARTED_MS) ||
            waited >= GIVE_UP_MS)
            post(hide);
        return 0;
    }
    if (!menu_open && input_record_mode != MODE_MOVIE) return 1; /* the next movie view starts anew */
    if (!standby()) quietSince = now;
    if (now - quietSince >= QUIET_MS) post(show);
    return 0;
}

static void watch(void);
FM_WORK_DEFINE(watching, watch, FM_PHASE_MAIN);

static void wait(void)
{
    if (FM_Work_scheduleAfter(&watching, CHECK_MS) < 0) FM_MovieRestartXp4_step = IDLE;
}

static int begin(void)
{
    if (!__sync_bool_compare_and_swap(&FM_MovieRestartXp4_step, IDLE, WAITING)) return 0;
    askedAgain = 0;
    quietSince = FM_TimerClock_milliseconds();
    wait();
    return 1;
}

static void watch(void)
{
    if (!check()) {
        wait();
        return;
    }
    FM_MovieRestartXp4_step = IDLE;
    if (askedAgain) (void)begin();
}

static void screenOn(void) { ready = FM_Work_prepare(); }
FM_ON(FM_BootScreenOn, screenOn);

void FM_MovieRestart_ask(void)
{
    if (!ready || begin()) return; /* not ready: the first view has yet to start */
    if (FM_MovieRestartXp4_step == WAITING) {
        quietSince = FM_TimerClock_milliseconds();
        return;
    }
    askedAgain = 1;
    if (FM_MovieRestartXp4_step == IDLE) (void)begin(); /* it ended meanwhile */
}
