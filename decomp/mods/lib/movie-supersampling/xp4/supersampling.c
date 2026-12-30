/* Supersampled Full HD on X-T4 2.12, in 16:9, 17:9 and, from an open gate readout, 3:2, up to 29.97p.
 *
 * A normal Full HD clip is what the sensor's front end makes of every second row. A 4K clip reads all 6240 columns, is
 * developed at three quarters of that, and one pass of the scaler makes the encoder's frame. A supersampled clip is that
 * 4K clip with a Full HD frame from the last step on. MOVIE MODE stays Full HD, for the menu and for the labels:
 *
 *   1. The movie size goes from the setting to the camera's state through one setter, movie_state_set_size. It gets 4K
 *      there when the switch is on and the other settings allow it. The rate has a setter of its own.
 *   2. movie_encoder_row_match looks up the encoder's settings for a new clip by a size in the job. It gets Full HD
 *      there, and 200 Mbps in place of 400, which has no Full HD row (without one the lookup never ends).
 *   3. The encoder's frames keep their 4K slots. Their rows are 4608 bytes long, as Full HD's always are.
 *   4. The scaler makes Full HD (lib/movie-frame, as steps 3 and 5).
 *   5. The clip's header names the Full HD size, which playback goes by.
 *   6. The shooting screen says Full HD.
 *
 * Steps 2 to 5 follow fhd-from-4k on the X-T3 5.11. The places are the X-T4's own.
 *
 * TRAP: the setters run during startup, before the unit with setp_effective_get is loaded. A camera with Full HD stored
 * hung at power-on when they called it. The menu asks FM_MovieSupersampling_isAvailable that early, too. All of them read
 * the settings through the two getters of the main image alone (tests/test_startup.py). */
#include <stdint.h>

#include "x70mod.h"
#include "fm_hook.h"
#include "fm_movie_frame.h"
#include "fm_movie_restart.h"
#include "../include/fm_movie_supersampling.h"

enum {
    SETTING_FRAME = 0x3dd,      /* MOVIE MODE's frame column */
    SETTING_RATE = 0x3df,       /* and its rate column, 0 is 23.98p */
    SETTING_HIGH_SPEED = 0x3e9, /* FULL HD HIGH SPEED REC, 0 is on */
    KEY_FULL_HD_16_9 = 2, KEY_FULL_HD_17_9 = 3,
    KEY_29_97P = 3,
    HIGH_SPEED_ON = 0,
    STATE_29_97P = 4,           /* movie_state_set_rate's codes: 1 is 23.98p */
    MODE_MOVIE = 0x2d,          /* input_record_mode */
    UI_REC = 3, UI_PLAY = 4,    /* ui_mode */
    OUTPUT_SD_4K = 0, OUTPUT_BOTH_4K = 3,           /* 4K MOVIE OUTPUT */
    LOG_TO_CARD_ONLY = 3, LOG_TO_HDMI_ONLY = 4,     /* F-Log/HLG RECORDING */
    /* Movie job. */
    JOB_SHOOTING_MODE = 0x5b0, JOB_SIZE = 0x5bd, JOB_ASPECT = 0x5be, JOB_BITRATE = 0x9bc, JOB_OUTPUT_SIZE = 0xa2a,
    JOB_SESSION = 0x6018, JOB_ENCODE_SIZE = 0xadd8,
    /* Movie control block and the session in it. */
    CONTROL_SESSION = 0x008, CONTROL_CLASS = 0xa8c, CONTROL_OUTPUT = 0xa8e, SESSION_HIGH_SPEED = 0x5f5,
    CLASS_4K_NORMAL = 7,        /* 23.98p to 29.97p; 4 and 5 are 50p and 59.94p, 6 develops every frame twice */
    BITRATE_50 = 0, BITRATE_200 = 2, BITRATE_400 = 3,
    ROW_BYTES = 0x1200,
    ROWS_16_9 = 1080, ROWS_3_2 = 1280, ROWS_4K_3_2 = 2560,
};

/* The camera's state as the settings make it. Stock copies it over the live one when a view starts. */
extern volatile uint8_t input_record_mode, movie_state_size, movie_live_size;
extern const volatile uint8_t movie_state_output_4k, movie_state_output_full_hd, movie_state_log_split, movie_fixed_crop;
extern volatile unsigned char menu_open, ui_mode;
extern uint8_t *volatile movie_session_ctrl_ptr;

extern unsigned int ui_setting_get_current_profile_value_forward(unsigned int property, unsigned int zero);
extern unsigned int uicom_map_setting_code(unsigned int property, unsigned int value, unsigned int from, unsigned int to);
extern uint32_t movie_height(uint32_t size, uint32_t aspect);

static X70_SHARED volatile int selected;
/* The switch as the view may use it, see FM_MovieSupersampling_set. A clip started from a 4K view whose switch had gone
 * off underneath would be a 4K clip. */
static X70_SHARED volatile int inUse = 1;
/* The camera stands in 4K for a Full HD setting. Stock keeps copies of the whole state and puts them back, so this
 * follows from the two sizes, each time that something asks (stands). */
static X70_SHARED volatile int standing;
static X70_SHARED volatile int chosen; /* what the latest size or rate made of it, when the setting isn't stored yet */
/* What the latest clip is: 0 as stock or open gate makes it, else the rows of its Full HD frame. It holds until the next
 * clip starts, because the header is finished after the recorder's control block is gone. */
static X70_SHARED volatile uint32_t clipRows;
X70_SHARED volatile uint32_t FM_MovieSupersamplingXp4_frames; /* scaled since power-on, for walkthroughs */

/* A value from the settings file waits here for the menu or photo mode. Every hook below calls this, and stock asks some
 * of them whenever it draws a menu row or the shooting screen. */
static void takeSwitch(void)
{
    if (menu_open || input_record_mode != MODE_MOVIE) inUse = selected;
}

void FM_MovieSupersampling_set(bool on, bool byUser)
{
    selected = on;
    if (byUser) inUse = on;
    else takeSwitch();
}

/* A setting's key as it is stored; see the TRAP above. */
static unsigned int stored(unsigned int property)
{
    return uicom_map_setting_code(property, ui_setting_get_current_profile_value_forward(property, 0), 1, 0);
}

static int stands(void)
{
    standing = movie_state_size == FM_MovieFrame_4K &&
               uicom_map_setting_code(SETTING_FRAME, ui_setting_get_current_profile_value_forward(SETTING_FRAME, 0), 1, 3) ==
                   FM_MovieFrame_FULL_HD;
    return standing;
}

/* What the settings beside a Full HD frame allow. F-Log to one output only and 4K to one output only develop every frame
 * twice, in sensor modes of their own. FIX MOVIE CROP MAGNIFICATION and FULL HD HIGH SPEED REC have their own readouts. */
static int possible(unsigned int rateKey)
{
    return rateKey <= KEY_29_97P && stored(SETTING_HIGH_SPEED) != HIGH_SPEED_ON && !movie_fixed_crop &&
           movie_state_log_split != LOG_TO_CARD_ONLY && movie_state_log_split != LOG_TO_HDMI_ONLY &&
           !movie_state_output_full_hd &&
           (movie_state_output_4k == OUTPUT_SD_4K || movie_state_output_4k == OUTPUT_BOTH_4K);
}

bool FM_MovieSupersampling_isAvailable(void)
{
    unsigned int frame = stored(SETTING_FRAME);

    takeSwitch();
    return (frame == KEY_FULL_HD_16_9 || frame == KEY_FULL_HD_17_9) && possible(stored(SETTING_RATE));
}

/* The running view against the settings, with no menu open. */
static void restartNeeded(const struct FM_MovieRestartNeeded *event)
{
    unsigned int size = uicom_map_setting_code(SETTING_FRAME, ui_setting_get_current_profile_value_forward(SETTING_FRAME, 0), 1, 3);

    inUse = selected;
    if (size != FM_MovieFrame_FULL_HD) return;
    if (inUse && possible(stored(SETTING_RATE))) size = FM_MovieFrame_4K;
    if (movie_live_size != size) *event->needed = 1;
}
FM_ON(FM_MovieRestartNeeded, restartNeeded);

/* movie_state_set_size(size): before every start of a view and when MOVIE MODE changes. */
__attribute__((used)) int FM_MovieSupersamplingXp4_setSize(unsigned int *args)
{
    takeSwitch();
    standing = chosen = (args[0] & 0xffu) == FM_MovieFrame_FULL_HD && inUse && possible(stored(SETTING_RATE));
    if (standing) args[0] = FM_MovieFrame_4K;
    return 0;
}
FM_HOOK_ENTRY_ARGS(movie_state_set_size, FM_MovieSupersamplingXp4_setSize);

/* movie_state_set_rate(rate): 25p to 50p and back can come without a new size. */
__attribute__((used)) int FM_MovieSupersamplingXp4_setRate(unsigned int *args)
{
    unsigned int rate = args[0] & 0xffu;

    takeSwitch();
    if (rate > STATE_29_97P && stands()) {
        movie_state_size = FM_MovieFrame_FULL_HD;
        standing = chosen = 0;
    } else if (movie_state_size == FM_MovieFrame_FULL_HD && rate && rate <= STATE_29_97P && inUse && possible(rate - 1u)) {
        movie_state_size = FM_MovieFrame_4K;
        standing = chosen = 1;
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(movie_state_set_rate, FM_MovieSupersamplingXp4_setRate);

/* In movie mode the menus and the shooting screen read MOVIE MODE from the state, not from the setting. They get Full HD,
 * or the supersampling row would be gray as soon as it is on. Both sites are inside setp_effective_get, with the state's
 * size in r2 (hooks.S). */
__attribute__((used)) int FM_MovieSupersamplingXp4_readSize(unsigned int *args)
{
    takeSwitch();
    if (args[2] == FM_MovieFrame_4K && stands()) args[2] = FM_MovieFrame_FULL_HD;
    return 0;
}

/* The signs under the card and HDMI symbols say 4K or DCI, from the state: stock's FHD sign instead. These are the icon
 * words of the screen overlay's records for them, one per color. A word that is neither stock's nor ours is left alone. */
#define SIGN_DCI 0xff00035eu
#define SIGN_4K 0xff00035fu
#define SIGN_FULL_HD 0xff000360u
#define SIGNS(X) \
    X(card_sign_0, SIGN_DCI) X(card_sign_1, SIGN_4K) X(card_sign_2, SIGN_DCI) X(card_sign_3, SIGN_4K) \
    X(card_sign_4, SIGN_DCI) X(card_sign_5, SIGN_4K) X(card_sign_6, SIGN_DCI) X(card_sign_7, SIGN_4K) \
    X(hdmi_sign_0, SIGN_4K) X(hdmi_sign_1, SIGN_4K)
#define SIGN_EXTERN(name, icon) extern volatile uint32_t shooting_overlay_##name;
#define SIGN_ROW(name, icon) {&shooting_overlay_##name, icon},
SIGNS(SIGN_EXTERN)
static const struct { volatile uint32_t *icon; uint32_t stock; } signs[] = {SIGNS(SIGN_ROW)};

/* The screen overlay calls this before it picks the sign under the card symbol (hooks.S). */
__attribute__((used)) void FM_MovieSupersamplingXp4_drawSigns(void)
{
    const uint32_t ours = SIGN_FULL_HD;
    unsigned int i;
    int show;

    takeSwitch();
    show = stands() && movie_live_size == FM_MovieFrame_4K && ui_mode == UI_REC && input_record_mode == MODE_MOVIE;
    for (i = 0; i < sizeof signs / sizeof signs[0]; ++i)
        if (*signs[i].icon == (show ? signs[i].stock : ours)) *signs[i].icon = show ? ours : signs[i].stock;
}

/* Two more places read the size back: movie_state_mode_key(size, aspect) makes the key of MOVIE MODE that a changed
 * setting is compared with, and shooting_label_movie_size(size, rate, ...) picks the shooting screen's label. */
static void shownSize(unsigned int *args)
{
    if (args[0] == FM_MovieFrame_4K && stands()) args[0] = FM_MovieFrame_FULL_HD;
}

__attribute__((used)) int FM_MovieSupersamplingXp4_modeKey(unsigned int *args)
{
    shownSize(args);
    return 0;
}
FM_HOOK_ENTRY_ARGS(movie_state_mode_key, FM_MovieSupersamplingXp4_modeKey);

__attribute__((used)) int FM_MovieSupersamplingXp4_label(unsigned int *args)
{
    FM_MovieSupersamplingXp4_drawSigns();
    shownSize(args);
    return 0;
}
FM_HOOK_ENTRY_ARGS(shooting_label_movie_size, FM_MovieSupersamplingXp4_label);

/* movie_time_row(size, rate, high-speed rate, bitrate) finds the row for the time left on the card. Its callers loop for
 * ever when there is none, and 4K has none at 50 Mbps, which a Full HD setting allows: it gets the Full HD row. Stock never
 * asks for 4K at 50 Mbps. */
__attribute__((used)) int FM_MovieSupersamplingXp4_timeRow(unsigned int *args)
{
    if ((args[0] & 0xffu) == FM_MovieFrame_4K && (args[3] & 0xffu) == BITRATE_50) args[0] = FM_MovieFrame_FULL_HD;
    return 0;
}
FM_HOOK_ENTRY_ARGS(movie_time_row, FM_MovieSupersamplingXp4_timeRow);

/* A new rate, a new bitrate, or frame and rate in one store the state's size, in r1, as the setting again. Without this,
 * Full HD would turn into 4K there. The sites are inside setp_apply_row. */
static void storeSize(unsigned int *args)
{
    if (args[1] == FM_MovieFrame_4K && (chosen || stands())) args[1] = FM_MovieFrame_FULL_HD;
}
#define STORE_SITE(site, name) \
    __attribute__((used)) int FM_MovieSupersamplingXp4_##name(unsigned int *args) { storeSize(args); return 0; } \
    FM_HOOK_ENTRY_ARGS(site, FM_MovieSupersamplingXp4_##name)
STORE_SITE(setp_apply_movie_size_rate, storeWithRate);
STORE_SITE(setp_apply_movie_size_bitrate, storeWithBitrate);
STORE_SITE(setp_apply_movie_size_mode, storeWithMode);

/* ---- The clip ---- */

static int pointer(const void *p)
{
    uint32_t address = (uint32_t)(uintptr_t)p;

    return address >= 0x00010000u && address < 0x80000000u && !(address & 3u);
}

static int wanted(const uint8_t *job)
{
    const uint8_t *control = movie_session_ctrl_ptr, *session; /* all ones after a clip */
    uint8_t aspect = job[JOB_ASPECT], output;

    if (!stands() || movie_live_size != FM_MovieFrame_4K || !pointer(control)) return 0;
    session = *(const uint8_t *const *)(job + JOB_SESSION);
    output = control[CONTROL_OUTPUT];
    return session == control + CONTROL_SESSION && !session[SESSION_HIGH_SPEED] &&
           control[CONTROL_CLASS] == CLASS_4K_NORMAL && (output == OUTPUT_SD_4K || output == OUTPUT_BOTH_4K) &&
           job[JOB_SHOOTING_MODE] == MODE_MOVIE && job[JOB_SIZE] == FM_MovieFrame_4K &&
           job[JOB_ENCODE_SIZE] == FM_MovieFrame_4K &&
           (aspect == FM_MovieFrame_16_9 || aspect == FM_MovieFrame_17_9) && job[JOB_BITRATE] <= BITRATE_400;
}

/* movie_encoder_row_match(job): once for every file of a clip, before its encoder settings are looked up. */
__attribute__((used)) int FM_MovieSupersamplingXp4_encoderRow(unsigned int *args)
{
    uint8_t *job = (uint8_t *)(uintptr_t)args[0];

    if (!wanted(job)) {
        clipRows = 0;
        return 0;
    }
    /* A 4K 3:2 clip has 2560 rows in stock's own answer, whoever opened the readout, so this is the clip's real shape. */
    clipRows = job[JOB_ASPECT] == FM_MovieFrame_16_9 &&
               movie_height(FM_MovieFrame_4K, FM_MovieFrame_16_9) == ROWS_4K_3_2 ? ROWS_3_2 : ROWS_16_9;
    job[JOB_ENCODE_SIZE] = FM_MovieFrame_FULL_HD;
    if (job[JOB_BITRATE] == BITRATE_400) job[JOB_BITRATE] = BITRATE_200;
    return 0;
}
FM_HOOK_ENTRY_ARGS(movie_encoder_row_match, FM_MovieSupersamplingXp4_encoderRow);

/* Whether `job` belongs to a supersampled clip. */
static int ours(const uint8_t *job)
{
    return clipRows && job[JOB_SHOOTING_MODE] == MODE_MOVIE && job[JOB_SIZE] == FM_MovieFrame_4K;
}

static void clipAsked(const struct FM_MovieFrameClipAsked *event)
{
    if (!ours(event->job)) return;
    event->answer->width = event->job[JOB_ASPECT] == FM_MovieFrame_17_9 ? 2048u : 1920u;
    event->answer->height = clipRows;
    event->answer->rowBytes = ROW_BYTES;
}
FM_ON(FM_MovieFrameClipAsked, clipAsked);

static void planning(const struct FM_MovieFramePlanning *event)
{
    if (event->pass || !ours(event->job) || event->job[JOB_OUTPUT_SIZE] != FM_MovieFrame_4K) return;
    event->answer->rowBytes = ROW_BYTES;
    event->answer->outputSize = FM_MovieFrame_FULL_HD;
    ++FM_MovieSupersamplingXp4_frames;
}
FM_ON(FM_MovieFramePlanning, planning);

/* Full HD 16:9 has 1280 rows while the scaler and the encoder ask for a clip made from a 3:2 readout. The live view of a
 * supersampled clip is a 4K one, so this never answers for a normal Full HD clip, nor for one that plays. */
static void sizeAsked(const struct FM_MovieFrameSizeAsked *event)
{
    if (event->size != FM_MovieFrame_FULL_HD || event->aspect != FM_MovieFrame_16_9 || clipRows != ROWS_3_2 ||
        !standing || movie_live_size != FM_MovieFrame_4K || ui_mode == UI_PLAY)
        return;
    event->answer->width = 1920u;
    event->answer->height = ROWS_3_2;
}
FM_ON(FM_MovieFrameSizeAsked, sizeAsked);
