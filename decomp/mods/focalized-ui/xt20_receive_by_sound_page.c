/* X-T20 acoustic recipe capture, waveform and Focal review. */
#include "x70mod.h"
#include "xt20_receive_by_sound_page.h"

#if defined(XPP_TARGET_XT20_211_H) && \
    (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
#include "focal_components.h"
#include "focal_focus.h"
#include "focal_scroll_view.h"
#include "xpp_gl.h"
#include "focal_theme_assets.h"
#include "acoustic_modem.h"
#include "acoustic_song.h"
#include "xpp_audio_capture.h"
#include "x70_lifetime.h"
#include "focal_footer.h"
#include "focal_ui.h"
#include "fm_focal_host_frame.h"
#include "KeyActionRow.h"
#include "TitleBar.h"
#include "Image.h"
#include "x70_icons.h"
#include "../recipe-qr-import/xpp/qr_scan_xpp.h"
#include <string.h>

#ifdef ACOUSTIC_TEST_SOURCE
#define am_receiver_size test_receiver_size
#define am_init test_init
#define am_feed test_feed
#define am_payload test_get_payload
#define am_restart test_restart
static const int16_t test_silence[2 * 2400];
#endif

/* ---- the recipe side (recipes/receive.c), weak like any other mod ---- */
extern int recipes_receive_review(const uint8_t *payload, unsigned length) __attribute__((weak));
extern unsigned int recipes_receive_rows(void) __attribute__((weak));
extern int recipes_receive_row(unsigned int index, char *label, unsigned int label_capacity,
                               char *value, unsigned int value_capacity) __attribute__((weak));
extern const char *recipes_receive_name(void) __attribute__((weak));
extern int recipes_receive_import(void) __attribute__((weak));
extern int recipes_receive_film_poll(int *result) __attribute__((weak));
extern int recipes_receive_review_url(const char *url, unsigned int length) __attribute__((weak));

/* ---- the QR side (recipe-qr-import/xpp/qr_scan_xpp.h), weak ---- */
extern int FM_RecipeQrScan_start(void) __attribute__((weak));
extern void FM_RecipeQrScan_stop(void) __attribute__((weak));
extern int FM_RecipeQrScan_poll(char *url, int capacity) __attribute__((weak));
extern int FM_RecipeQrScan_area(struct FM_RecipeQrScanArea *area) __attribute__((weak));
extern int FM_RecipeQrScan_status(void) __attribute__((weak));

#ifdef ACOUSTIC_TEST_SOURCE
/* The stub receiver: LISTENING for 20 blocks, SYNC for 10, RECEIVING for 40,
 * then AM_DONE with the SPEC 6.2 vector A payload (or AM_FAILED when the
 * test asks). `fed` counts the blocks am_feed was given. */
struct am_test_receiver {
    unsigned fed, mode;
};
/* A test build's mode: 0 the SPEC vector, 1 no frame (FAILED). */
volatile unsigned int Focalized_xt20ReceiveBySoundTestMode;
static struct am_test_receiver test_receiver;
static struct am_status test_status;

/* SPEC 6.2, vector A: the 64-byte payload of kodachrome.json. */
static const uint8_t test_payload[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
    0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
    0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
};

static unsigned am_receiver_size(void) { return sizeof test_receiver; }
static void am_init(struct am_receiver *r)
{
    (void)r;
    memset(&test_receiver, 0, sizeof test_receiver);
    test_receiver.mode = Focalized_xt20ReceiveBySoundTestMode;
    memset(&test_status, 0, sizeof test_status);
    test_status.weak_from = test_status.weak_to = -1;
    test_status.state = AM_LISTENING;
    test_status.level_db = -60;
}
static void am_feed(struct am_receiver *r, const int16_t *stereo, unsigned frames)
{
    (void)r;
    (void)stereo;
    (void)frames;
    ++test_receiver.fed;
}
static void test_get_status(const struct am_receiver *r, struct am_status *out)
{
    (void)r;
    if (test_receiver.fed < 20u) {
        test_status.state = AM_LISTENING;
        test_status.level_db = -60 + (int)test_receiver.fed * 2;
        test_status.progress = 0;
    } else if (test_receiver.fed < 30u) {
        test_status.state = AM_SYNC;
        test_status.progress = 0;
    } else if (test_receiver.fed < 70u) {
        test_status.state = AM_RECEIVING;
        test_status.progress = (int)((test_receiver.fed - 30u) * 25u);
    } else if (test_receiver.mode == 1u) {
        test_status.state = AM_LISTENING;
        test_status.hint = AM_HINT_INCOMPLETE;
        test_status.progress = 0;
    } else {
        test_status.state = AM_DONE;
        test_status.progress = 1000;
    }
    *out = test_status;
}
static int am_payload(const struct am_receiver *r, uint8_t *out, unsigned capacity)
{
    (void)r;
    if (test_status.state != AM_DONE || capacity < sizeof test_payload) return -1;
    memcpy(out, test_payload, sizeof test_payload);
    return (int)sizeof test_payload;
}
static void am_restart(struct am_receiver *r)
{
    (void)r;
    test_receiver.fed = 0;
    test_status.state = AM_LISTENING;
    test_status.progress = 0;
    test_status.hint = AM_HINT_NONE;
}
#endif

/* ---- the page's state ---- */

enum {
    RS_TEXT = 48,
    RS_NAME_MAX = 63,
    RS_BAR_COUNT = 40,
    RS_BAR_MS = 50,
    RS_BAR_FRAMES = 48 * RS_BAR_MS,
    RS_POLL_MS = 40,
    RS_HINT_MS = 2000,
    RS_RECEIVED_MS = 500,
    RS_PRESENT_MS = 3000,
    RS_LEARNED_MS = 2800,
};

struct receive_state {
    unsigned char phase, capture;
    unsigned char mode;             /* FM_RECIPE_IMPORT_SOUND or _QR */
    unsigned char importing;        /* the recipe's film is on its way to the card */
    struct FM_RecipeQrScanArea qr_area; /* what the scanner reads, as last drawn; no width before its first pass */
    unsigned qr_since_ms;           /* when QR scanning started */
    FM_FocalMark qr_mark;        /* the scanner starts once this frame is shown */
    unsigned char qr_waiting;
    unsigned sound_since_ms;        /* when the sound mode was asked for */
    unsigned rows, progress, since_ms, last_poll;
    unsigned bars_written, partial_frames, frame_start, weak_start, weak_end;
    unsigned quiet_frames, status_revision;
    unsigned flash_revision;
    uint8_t history[RS_BAR_COUNT];
    struct am_receiver *receiver;
    struct as_receiver *song;
    int song_style;
    unsigned song_notes, song_percent, learned_frame;
    /* Song mode's motion: the staff scrolls with the song's clock. */
    unsigned detect_ms, song_ms, song_ms_at, frozen_ms, learned_ms;
    unsigned song_data_notes, song_data_heard; /* the song's data notes: all, heard */
    /* The ultrasonic frame under a song: its progress and, once complete,
     * the full recipe, which the song's settings give way to. */
    unsigned full_progress;
    int full_size;
    uint8_t full[AM_MAX_PAYLOAD];
    unsigned note_ms[AS_MAX_NOTES]; /* when each note appeared, 0 already there at the lock */
    uint32_t *signature;            /* the style's clef and key, SIG_W x SIG_H pixels */
    uint32_t *sprites;              /* note heads and glow, white: filled, hollow, glow */
    int signature_style;
    const int16_t *pending;
    unsigned pending_frames;
    char name[RS_NAME_MAX + 1];
    char status[RS_TEXT];
    const char *message;
};

volatile struct Focalized_XT20ReceiveProbe Focalized_xt20ReceiveProbe;
static struct receive_state state;
static char qr_url[3200];           /* FM_QR_SCAN_URL_CAPACITY */
static struct x70_timer receive_timer;

static void close_page(void);
static void import(void);
static void import_step(void);
static void review_ready(unsigned now);

static void set_status(const char *text)
{
    if (!strcmp(state.status, text)) return;
    ++state.status_revision;
    unsigned int i;
    for (i = 0; i + 1u < sizeof state.status && text[i]; ++i) state.status[i] = text[i];
    state.status[i] = 0;
    for (i = 0; i + 1u < sizeof Focalized_xt20ReceiveProbe.status && text[i]; ++i)
        Focalized_xt20ReceiveProbe.status[i] = text[i];
    Focalized_xt20ReceiveProbe.status[i] = 0;
}

static void set_phase(unsigned int phase)
{
    state.phase = (unsigned char)phase;
    Focalized_xt20ReceiveProbe.phase = phase;
    Focalized_xt20ReceiveProbe.open = Focalized_xt20ReceiveOpened;
}

static void capture_stop(void)
{
    state.pending = NULL;
    state.pending_frames = 0;
    if (!state.capture) return;
    state.capture = 0;
#ifndef ACOUSTIC_TEST_SOURCE
    xpp_audio_capture_stop();
#endif
    ++Focalized_xt20ReceiveProbe.stops;
}

static void listen(void);

static int capture_ready(void)
{
#ifndef ACOUSTIC_TEST_SOURCE
    if (xpp_audio_capture_start() < 0) {
        capture_stop();
        return 0;
    }
#endif
    if (!state.capture) {
        state.capture = 1;
        ++Focalized_xt20ReceiveProbe.starts;
        am_init(state.receiver);
#ifndef ACOUSTIC_TEST_SOURCE
        am_set_profiles(state.receiver, AM_PROFILES_ULTRASONIC);
#endif
        as_init(state.song);
        state.partial_frames = 0;
        state.frame_start = state.weak_start = state.weak_end = 0;
        state.quiet_frames = 0;
        if (state.phase == FOCALIZED_XT20_RECEIVE_FAILED) listen();   /* PAUSED while an earlier try failed */
    }
    return 1;
}

static void hint(unsigned now, const char *title, const char *message)
{
    if (state.phase != FOCALIZED_XT20_RECEIVE_FAILED || strcmp(state.status, title)) {
        state.since_ms = now;
        set_phase(FOCALIZED_XT20_RECEIVE_FAILED);
        set_status(title);
        state.message = message;
    }
}

static void copy_name(char *out, unsigned capacity, const char *name)
{
    unsigned i = 0;
    for (; i + 1 < capacity && name[i]; ++i) out[i] = name[i];
    out[i] = 0;
}

static void payload_review(unsigned now, const uint8_t *payload, int size)
{
    if (size <= 0 || recipes_receive_review(payload, (unsigned)size) < 0) {
        am_restart(state.receiver);
        hint(now, "NOT A RECIPE", "");
        return;
    }
    ++Focalized_xt20ReceiveProbe.payloads;
    review_ready(now);
}

/* A recipe (sound or QR) is reviewed: release the sources, flash, review. */
static void review_ready(unsigned now)
{
    const char *name = recipes_receive_name();
    copy_name(state.name, sizeof state.name, name);
    for (unsigned i = 0; i < sizeof state.name; ++i)
        Focalized_xt20ReceiveProbe.name[i] = state.name[i];
    state.rows = recipes_receive_rows();
    Focalized_xt20ReceiveProbe.rows = state.rows;
    capture_stop();
    x70_free(state.receiver);
    x70_free(state.song);
    state.receiver = NULL;
    state.song = NULL;
    if (state.mode == FM_RECIPE_IMPORT_QR && FM_RecipeQrScan_stop) FM_RecipeQrScan_stop();
    state.since_ms = now;
    set_phase(FOCALIZED_XT20_RECEIVE_FLASH);
    set_status("RECEIVED");
    state.message = "";
}

static void payload_done(unsigned now)
{
    uint8_t payload[AM_MAX_PAYLOAD];
    payload_review(now, payload, am_payload(state.receiver, payload, sizeof payload));
}

/* While a song plays, the ultrasonic frame under it completes quietly. */
static void song_frame(const struct am_status *status)
{
    if (state.full_size > 0) return;
    if (status->state == AM_DONE) {
        const int size = am_payload(state.receiver, state.full, sizeof state.full);
        am_restart(state.receiver);
        if (size > 0) {
            state.full_size = size;
            state.full_progress = 100;
            ++Focalized_xt20ReceiveProbe.full;
        }
    } else if (status->state == AM_SYNC || status->state == AM_RECEIVING) {
        const unsigned percent = (unsigned)status->progress / 10u;
        state.full_progress = percent < 99u ? percent : 99u;
    }
}

static void record_bar(void)
{
#ifdef ACOUSTIC_TEST_SOURCE
    uint8_t height = (uint8_t)(32u + 17u * test_receiver.fed % 160u);
    const int tone = -1;
#else
    uint8_t height;
    const int tone = am_take_graph(state.receiver, &height);
#endif
    /* Use the same short ultrasonic window for the cutoff and the graph.
     * The broadband level takes several seconds to fall after a signal ends. */
    if (!height && (state.phase == FOCALIZED_XT20_RECEIVE_SYNC ||
                    state.phase == FOCALIZED_XT20_RECEIVE_RECEIVING)) {
        state.quiet_frames += RS_BAR_FRAMES;
    } else {
        state.quiet_frames = 0;
    }
    if (tone >= 0) height = (uint8_t)(((unsigned)tone + 1u) * 255u / 16u);
    {
        /* An audible tune shows too: the song receiver's lead level. */
        struct as_status song;
        as_status(state.song, &song);
        const unsigned lead = song.level > 140u ? (song.level - 140u) * 255u / 115u : 0u;
        if (lead > height) height = (uint8_t)lead;
    }
    state.history[state.bars_written++ % RS_BAR_COUNT] = height;
    state.partial_frames = 0;
}

static void incomplete(unsigned now, const struct am_status *status)
{
    /* The modem retains its hint while new, unrelated samples scroll in.
     * Keep the failed frame's range fixed to the bars of that attempt. */
    if (state.phase == FOCALIZED_XT20_RECEIVE_FAILED && !strcmp(state.status, "INCOMPLETE"))
        return;
    const unsigned span = status->frame_ms > 0 ?
        ((unsigned)status->frame_ms + RS_BAR_MS - 1) / RS_BAR_MS : 0;
    state.weak_start = status->weak_from >= 0 && span ?
        state.frame_start + (unsigned)status->weak_from * span / 1000 : state.frame_start;
    state.weak_end = status->weak_to >= 0 && span ?
        state.frame_start + ((unsigned)status->weak_to * span + 999) / 1000 : state.bars_written;
    hint(now, "INCOMPLETE", "PLAY AGAIN");
}

static void listen(void)
{
    set_phase(FOCALIZED_XT20_RECEIVE_LISTENING);
    set_status("LISTENING");
    state.message = "PLAY THE RECIPE SOUND NEAR THE CAMERA";
}

/* Holds both of the sound mode's receivers, or neither. */
static int sound_ready(void)
{
    if (state.receiver) return 1;
    state.receiver = x70_malloc(am_receiver_size());
    state.song = x70_malloc(as_receiver_size());
    if (state.receiver && state.song) {
        /* capture_ready() prepares new receivers when it starts the capture. */
        listen();
        return 1;
    }
    if (state.receiver) x70_free(state.receiver);
    if (state.song) x70_free(state.song);
    state.receiver = NULL;
    state.song = NULL;
    return 0;
}

static void update_receive(unsigned now, const struct am_status *status)
{
    const unsigned previous = state.phase;
    const int locked = previous == FOCALIZED_XT20_RECEIVE_SYNC ||
        previous == FOCALIZED_XT20_RECEIVE_RECEIVING;

    if (status->state == AM_DONE) {
        payload_done(now);
        return;
    }
    if (status->state == AM_SYNC || status->state == AM_RECEIVING) {
        if (!locked) {
            /* The lock is reported after the preamble. At 50 ms per bar
             * the fast preamble covers six bars and the robust one twelve. */
            unsigned preroll = status->profile == AM_PROFILE_ULTRA_ROBUST ? 12 : 6;
            state.frame_start = state.bars_written > preroll ? state.bars_written - preroll : 0;
        }
        if (state.quiet_frames >= 6 * RS_BAR_FRAMES && status->state == AM_RECEIVING) {
            incomplete(now, status);
            state.weak_start = state.bars_written - 6;
            state.weak_end = state.bars_written;
            am_restart(state.receiver);
            return;
        }
        set_phase(status->state == AM_SYNC ? FOCALIZED_XT20_RECEIVE_SYNC :
                  FOCALIZED_XT20_RECEIVE_RECEIVING);
        set_status("RECEIVING");
        state.message = "";
        return;
    }
    if (status->hint == AM_HINT_INCOMPLETE || (locked && state.quiet_frames >= 6 * RS_BAR_FRAMES)) {
        incomplete(now, status);
    } else if (status->hint == AM_HINT_TOO_QUIET) {
        hint(now, "TOO QUIET", "MOVE THE PHONE CLOSER");
    } else if (status->hint == AM_HINT_TOO_LOUD) {
        hint(now, "TOO LOUD", "TURN THE PHONE DOWN");
    } else if (status->hint == AM_HINT_NOT_RECIPE) {
        hint(now, "NOT A RECIPE", "");
    } else if (previous != FOCALIZED_XT20_RECEIVE_FAILED || now - state.since_ms >= RS_HINT_MS) {
        listen();
    }
}

static void song_learned(unsigned now)
{
    uint8_t payload[AS_MAX_PAYLOAD];
    int size = as_payload(state.song, payload, sizeof payload);
    /* The ultrasonic frame carries the whole recipe; the song only its core. */
    if (state.full_size > 0 && recipes_receive_review(state.full, (unsigned)state.full_size) >= 0) {
        ++Focalized_xt20ReceiveProbe.full_used;
    } else if (size <= 0 || recipes_receive_review(payload, (unsigned)size) < 0) {
        as_restart(state.song);
        hint(now, "NOT A RECIPE", "");
        return;
    }
    ++Focalized_xt20ReceiveProbe.payloads;
    ++Focalized_xt20ReceiveProbe.songs;
    copy_name(state.name, sizeof state.name, recipes_receive_name());
    for (unsigned i = 0; i < sizeof state.name; ++i)
        Focalized_xt20ReceiveProbe.name[i] = state.name[i];
    state.rows = recipes_receive_rows();
    Focalized_xt20ReceiveProbe.rows = state.rows;
    capture_stop();
    state.frozen_ms = state.song_ms + (now - state.song_ms_at);
    state.learned_ms = now;
    state.since_ms = now;
    state.learned_frame = 0;
    set_phase(FOCALIZED_XT20_RECEIVE_LEARNED);
    set_status("RECIPE LEARNED");
    state.message = "";
}

/* Song mode takes the page while a motif is locked: 1 when it did. */
static int update_song(unsigned now)
{
    struct as_status song;
    as_status(state.song, &song);
    if (song.state == AS_LISTENING) {
        if (state.phase == FOCALIZED_XT20_RECEIVE_SONG) {
            /* A false start (the motif did not go on): listen again. */
            state.song_style = Focalized_xt20ReceiveProbe.song_style = -1;
            state.song_notes = Focalized_xt20ReceiveProbe.song_notes = 0;
            listen();
            return 1;
        }
        return 0;
    }
    if (song.state == AS_FAILED && state.full_size > 0) {
        /* The tune was lost, the frame under it arrived: take the frame. */
        const int size = state.full_size;
        state.full_size = 0;
        payload_review(now, state.full, size);
        return 1;
    }
    if (song.state == AS_FAILED) {
        static const char *const why[] = {"", "INCOMPLETE", "INCOMPLETE", "NOT A RECIPE"};
        as_restart(state.song);
        state.song_style = Focalized_xt20ReceiveProbe.song_style = -1;
        state.song_notes = Focalized_xt20ReceiveProbe.song_notes = 0;
        hint(now, why[song.failure], song.failure == AS_FAIL_NOT_RECIPE ? "" : "PLAY AGAIN");
        return 1;
    }
    if (song.state == AS_DONE) {
        song_learned(now);
        return 1;
    }
    if (state.phase != FOCALIZED_XT20_RECEIVE_SONG) state.detect_ms = now;
    for (unsigned k = state.song_notes; k < song.notes && k < AS_MAX_NOTES; ++k)
        state.note_ms[k] = state.phase != FOCALIZED_XT20_RECEIVE_SONG ? 0u : now | 1u;
    state.song_ms = song.song_ms;
    state.song_ms_at = now;
    state.song_style = Focalized_xt20ReceiveProbe.song_style = song.style;
    state.song_notes = Focalized_xt20ReceiveProbe.song_notes = song.notes;
    state.song_percent = song.data_notes ? song.data_heard * 100u / song.data_notes : 0u;
    state.song_data_notes = song.data_notes;
    state.song_data_heard = song.data_heard;
    Focalized_xt20ReceiveProbe.progress = state.progress = state.song_percent;
    if (state.phase != FOCALIZED_XT20_RECEIVE_SONG) {
        state.since_ms = now;
        set_phase(FOCALIZED_XT20_RECEIVE_SONG);
    }
    if (!song.data_heard && !song.ready) set_status("SONG DETECTED");
    else set_status("RECEIVING");
    state.message = "";
    return 1;
}

static int qr_available(void)
{
    return FM_RecipeQrScan_start && FM_RecipeQrScan_stop && FM_RecipeQrScan_poll &&
        recipes_receive_review_url;
}

static void scanning(void)
{
    set_phase(FOCALIZED_XT20_RECEIVE_SCANNING);
    set_status("SCANNING");
    state.message = "HOLD THE QR CODE IN THE FRAME";
}

/* QR mode: live view stays behind the page, so only words and marks that change redraw it; a URL the scanner
 * read is reviewed. A refused code keeps its hint while it stays in view. */
static int poll_qr(unsigned now)
{
    struct FM_RecipeQrScanArea area;
    int changed = 0, length;
    if (now - state.last_poll < RS_POLL_MS) return 1;
    state.last_poll = now;
    if (state.qr_waiting) {
        if (!FM_FocalHost_presentedSince(state.qr_mark) && now - state.qr_since_ms < RS_PRESENT_MS) return 1;
        state.qr_waiting = 0;
        state.qr_since_ms = now;
        if (FM_RecipeQrScan_start() < 0) {
            hint(now, "SCANNER UNAVAILABLE", "");
            FM_FocalHost_changed();
        }
        return 1;
    }
    if (FM_RecipeQrScan_area && FM_RecipeQrScan_area(&area)) {
        if (memcmp(&area, &state.qr_area, sizeof area)) {
            state.qr_area = area;
            ++Focalized_xt20ReceiveProbe.areas;
            changed = 1;
        }
        if (state.phase == FOCALIZED_XT20_RECEIVE_SCANNING && strcmp(state.status, "SCANNING")) {
            scanning();
            changed = 1;
        }
    } else if (state.phase == FOCALIZED_XT20_RECEIVE_SCANNING && FM_RecipeQrScan_status &&
               now - state.qr_since_ms >= 2000u) {
        const unsigned status_rev = state.status_revision;
        switch (FM_RecipeQrScan_status()) {
        case -1: /* FM_QR_SCAN_ERR_EXTENSION */
            set_status("SCANNER ERROR");
            state.message = "SCANNER DID NOT LOAD";
            break;
        case -2: /* FM_QR_SCAN_ERR_MEMORY */
            set_status("NOT ENOUGH MEMORY");
            state.message = "SCANNER CANNOT START";
            break;
        case -3: /* FM_QR_SCAN_ERR_LAYOUT */
            set_status("UNSUPPORTED VIEW");
            state.message = "LIVE VIEW CROP NOT SUPPORTED";
            break;
        case -5: /* FM_QR_SCAN_ERR_TIMER */
            set_status("SCANNER UNAVAILABLE");
            state.message = "TRYING AGAIN";
            break;
        case -4: /* FM_QR_SCAN_ERR_NO_FRAMES */
            set_status("NO LIVE VIEW");
            state.message = "NO CAMERA FRAME RECEIVED";
            break;
        default:
            break;
        }
        if (state.status_revision != status_rev) changed = 1;
    }
    if (state.phase == FOCALIZED_XT20_RECEIVE_FAILED && now - state.since_ms >= RS_HINT_MS) {
        scanning();
        changed = 1;
    }
    length = FM_RecipeQrScan_poll(qr_url, (int)sizeof qr_url);
    if (length > 0) {
        const int rc = recipes_receive_review_url(qr_url, (unsigned)length);
        ++Focalized_xt20ReceiveProbe.qr_results;
        Focalized_xt20ReceiveProbe.qr_review = rc;
        if (rc == 0) {
            review_ready(now);
        } else {
            if (rc == -95) hint(now, "SETTINGS CODE", "SCAN A RECIPE CODE");
            else hint(now, "NOT A RECIPE", "");
            state.since_ms = now;
        }
        changed = 1;
    }
    if (changed) {
        FM_FocalHost_changed();
        if (state.phase == FOCALIZED_XT20_RECEIVE_FLASH)
            state.flash_revision = FM_FocalHost_requestedMark();
    }
    return 1;
}

static int poll_audio(void *context)
{
    const unsigned now = (unsigned)Focal_nowMs();
    (void)context;
    ++Focalized_xt20ReceiveProbe.polls;
    if (Focalized_xt20ReceiveOpened && state.importing) import_step();
    if (!Focalized_xt20ReceiveOpened || state.phase == FOCALIZED_XT20_RECEIVE_REVIEW)
        return Focalized_xt20ReceiveOpened && state.importing;
    if (state.phase == FOCALIZED_XT20_RECEIVE_LEARNED) {
        if (state.flash_revision) {
            /* As for the flash: the effect's time starts once it is on screen. */
            if (!FM_FocalHost_presentedSince(state.flash_revision) &&
                now - state.since_ms < RS_PRESENT_MS) return 1;
            state.flash_revision = 0;
            state.since_ms = now;
        }
        /* The effect animates: one frame per poll period until the review.
         * Each request runs another layout pass and poll, so request at most
         * once per period, or the passes starve presentation. */
        state.learned_frame = (now - state.since_ms) / RS_POLL_MS;
        if (now - state.since_ms < RS_LEARNED_MS) {
            if (now - state.last_poll >= RS_POLL_MS) {
                state.last_poll = now;
                FM_FocalHost_changed();
            }
            return 1;
        }
        set_phase(FOCALIZED_XT20_RECEIVE_REVIEW);
        set_status("");
        (void)x70_timer_stop(&receive_timer);
        FM_FocalHost_changed();
        return 0;
    }
    if (state.phase == FOCALIZED_XT20_RECEIVE_FLASH) {
        if (state.flash_revision) {
            /* The renderer may coalesce revisions or lose its display
             * lease. Wait for the flash to appear, with a bounded fallback. */
            if (!FM_FocalHost_presentedSince(state.flash_revision) &&
                now - state.since_ms < RS_PRESENT_MS) return 1;
            state.flash_revision = 0;
            state.since_ms = now;
            return 1;
        }
        if (now - state.since_ms < RS_RECEIVED_MS) return 1;
        set_phase(FOCALIZED_XT20_RECEIVE_REVIEW);
        set_status("");
        (void)x70_timer_stop(&receive_timer);
        FM_FocalHost_changed();
        return 0;
    }
    if (state.mode == FM_RECIPE_IMPORT_QR) return poll_qr(now);
    if (now - state.last_poll < RS_POLL_MS) return 1;
    state.last_poll = now;
    const unsigned phase = state.phase;
    const unsigned bars = state.bars_written;
    const unsigned progress = state.progress;
    const unsigned status_revision = state.status_revision;
    const unsigned song_notes = state.song_notes;

    if (!sound_ready()) {
        /* The scanner lets go of its memory a moment after it stops. */
        hint(now, now - state.sound_since_ms < 2000u ? "PAUSED" : "NOT ENOUGH MEMORY", "");
    } else if (!capture_ready()) {
        hint(now, "PAUSED", "");
    } else {
#ifdef ACOUSTIC_TEST_SOURCE
        state.pending = test_silence;
        state.pending_frames = RS_BAR_FRAMES;
#else
        if (!state.pending_frames)
            (void)xpp_audio_capture_next(&state.pending, &state.pending_frames);
#endif
        for (unsigned i = 0; state.pending_frames && i < 4; ++i) {
            const unsigned remaining = RS_BAR_FRAMES - state.partial_frames;
            const unsigned frames = state.pending_frames < remaining ?
                state.pending_frames : remaining;
            struct am_status status;
            am_feed(state.receiver, state.pending, frames);
            as_feed(state.song, state.pending, frames);
            state.partial_frames += frames;
            if (state.partial_frames == RS_BAR_FRAMES) record_bar();
            state.pending += frames * 2;
            state.pending_frames -= frames;
            ++Focalized_xt20ReceiveProbe.feeds;
#ifdef ACOUSTIC_TEST_SOURCE
            test_get_status(state.receiver, &status);
#else
            am_status(state.receiver, &status);
#endif
            Focalized_xt20ReceiveProbe.level = status.level_db <= -60 ? 0u :
                (unsigned)(status.level_db + 60) * 100u / 60u;
            if (update_song(now)) {
                if (state.phase == FOCALIZED_XT20_RECEIVE_SONG) song_frame(&status);
                continue;
            }
            Focalized_xt20ReceiveProbe.progress = state.progress = (unsigned)status.progress / 10u;
            update_receive(now, &status);
        }
    }
    if (state.phase == FOCALIZED_XT20_RECEIVE_SONG || state.phase != phase || state.bars_written != bars ||
        state.progress != progress || state.status_revision != status_revision ||
        state.song_notes != song_notes) {
        FM_FocalHost_changed();
        if (state.phase == FOCALIZED_XT20_RECEIVE_FLASH ||
            state.phase == FOCALIZED_XT20_RECEIVE_LEARNED)
            state.flash_revision = FM_FocalHost_requestedMark();
    }
    return 1;
}

/* Starts a mode's source. Sound holds its receivers only in sound mode and
 * QR its scanner only in QR mode: with the menu open the heap holds one. */
static void begin_mode(unsigned mode)
{
    state.mode = (unsigned char)mode;
    Focalized_xt20ReceiveProbe.mode = mode;
    state.last_poll = 0;
    if (mode == FM_RECIPE_IMPORT_QR) {
        memset(&state.qr_area, 0, sizeof state.qr_area);
        state.qr_since_ms = (unsigned)Focal_nowMs();
        /* The scanner takes up to 230 KB. A page opened from shooting has no display yet: started now, the
         * scanner could take the memory the display needs, and the page would close. */
        state.qr_mark = FM_FocalHost_requestedMark() + 1u;
        state.qr_waiting = 1;
        scanning();
        return;
    }
    state.sound_since_ms = (unsigned)Focal_nowMs();
    if (!sound_ready()) hint(state.sound_since_ms, "PAUSED", "");
}

static void end_mode(void)
{
    if (state.mode == FM_RECIPE_IMPORT_QR) {
        if (FM_RecipeQrScan_stop) FM_RecipeQrScan_stop();
        return;
    }
    capture_stop();
    if (state.receiver) x70_free(state.receiver);
    if (state.song) x70_free(state.song);
    state.receiver = NULL;
    state.song = NULL;
}

/* Switching is offered while waiting, never during a transfer or review. */
static int can_switch(void)
{
    return qr_available() && (state.phase == FOCALIZED_XT20_RECEIVE_LISTENING ||
        state.phase == FOCALIZED_XT20_RECEIVE_SCANNING ||
        state.phase == FOCALIZED_XT20_RECEIVE_FAILED);
}

static void switch_mode(unsigned mode)
{
    if (mode == state.mode || !can_switch()) return;
    end_mode();
    begin_mode(mode);
    ++Focalized_xt20ReceiveProbe.switches;
    FM_FocalHost_changed();
}

static int open_mode(int mode)
{
    if (Focalized_xt20ReceiveOpened) {
        switch_mode((unsigned)mode);
        return 1;
    }
    if (mode == FM_RECIPE_IMPORT_QR && !qr_available()) mode = FM_RECIPE_IMPORT_SOUND;
    memset(&state, 0, sizeof state);
    memset((void *)&Focalized_xt20ReceiveProbe, 0, sizeof Focalized_xt20ReceiveProbe);
    state.signature_style = -1;
    state.song_style = -1;
    Focalized_xt20ReceiveProbe.song_style = -1;
    if (x70_timer_start(&receive_timer, X70_TIMER_PERIODIC, RS_POLL_MS, Focalized_xt20ReceiveTick))
        return 0;
    Focalized_xt20ReceiveOpened = 1;
    begin_mode((unsigned)mode);
    FM_FocalHost_redraw();
    return 1;
}

/* The RECEIVE BY SOUND row: the page in sound mode. */
static int open_page(void)
{
    return open_mode(FM_RECIPE_IMPORT_SOUND);
}

static void close_page(void)
{
    (void)x70_timer_stop(&receive_timer);
    if (state.mode == FM_RECIPE_IMPORT_QR && FM_RecipeQrScan_stop) FM_RecipeQrScan_stop();
    capture_stop();
    if (state.receiver) x70_free(state.receiver);
    if (state.song) x70_free(state.song);
    if (state.signature) x70_free(state.signature);
    if (state.sprites) x70_free(state.sprites);
    state.receiver = NULL;
    state.song = NULL;
    state.signature = NULL;
    state.sprites = NULL;
    Focalized_xt20ReceiveOpened = 0;
    set_phase(FOCALIZED_XT20_RECEIVE_CLOSED);
    FM_FocalHost_redraw();
}

/* ---- the review's buttons ---- */

static void import_ended(int rc)
{
    Focalized_xt20ReceiveProbe.last_result = rc;
    if (rc < 0) {
        switch (rc) {
        case -28: set_status(state.importing ? "FILMS FULL" : "RECIPES FULL"); break;
        case -5: set_status("SD CARD UNAVAILABLE"); break;
        case -12: set_status("NOT ENOUGH MEMORY"); break;
        case -16: set_status("BUSY"); break;
        default: set_status("FILE ERROR"); break;
        }
        state.importing = 0;
        FM_FocalHost_changed();
        return;
    }
    ++Focalized_xt20ReceiveProbe.imports;
    close_page();
}

static void import_step(void)
{
    int rc = 0;
    if (recipes_receive_film_poll(&rc)) return;
    (void)x70_timer_stop(&receive_timer);
    import_ended(rc);
}

/* A recipe with a film of its own stays on the page until the film is on the card: only then is it known whether the
 * recipe can come. */
static void import(void)
{
    if (!recipes_receive_import || state.importing) return;
    const int rc = recipes_receive_import();
    int film = 0;
    if (rc >= 0 && recipes_receive_film_poll && recipes_receive_film_poll(&film)) {
        state.importing = 1;
        set_status("SAVING");
        /* Without the timer the page's own redraws poll. */
        (void)x70_timer_start(&receive_timer, X70_TIMER_PERIODIC, RS_POLL_MS, Focalized_xt20ReceiveTick);
        FM_FocalHost_changed();
        return;
    }
    import_ended(rc < 0 ? rc : film);
}

/* ---- drawing ---- */

/* The page's geometry, in 720 x 480 LCD pixels, follows the song-mode
 * prototype: a title bar, the waveform and staff around one middle line,
 * the status and its message under them and the key row at the bottom. */
enum {
    RS_TITLE_H = 56, RS_WAVE_MID = 182, RS_STATUS_Y = 272, RS_MESSAGE_Y = 316,
    RS_WAVE_LEFT = 60, RS_WAVE_STEP = 15, RS_WAVE_HALF = 56,
    RS_FULL_Y = 360, RS_FULL_BAR_X = 190, RS_FULL_BAR_W = 370, RS_FULL_DONE = 102,
    RS_OVER_BAND_Y = 364, RS_OVER_STATUS_Y = 368, RS_OVER_MESSAGE_Y = 404, RS_OVER_BAND_ALPHA = 190,
};
static const Clay_Color rs_gold = {255, 213, 74, 255};
static const Clay_Color rs_staff_ink = {109, 112, 118, 255};
static const Clay_Color rs_chip_ink = {28, 28, 29, 255};

static float lcd_scale(void) { return Focal_screenSize().width / 720.0f; }

static void on_cancel(void)
{
    close_page();
}

static void receive_hint_selected(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    on_cancel();
}

static const struct Focal_KeyActionRowDelegate receive_hint_delegate = {
    .selected = receive_hint_selected,
};

static const struct Focal_FooterHint receive_hint = {
    FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL",
};

static int can_switch(void);
static void switch_mode(unsigned mode);

static void waiting_hint_selected(void *context, unsigned int index)
{
    (void)context;
    if (index) on_cancel();
    else switch_mode(state.mode == FM_RECIPE_IMPORT_QR ? FM_RECIPE_IMPORT_SOUND : FM_RECIPE_IMPORT_QR);
}

static const struct Focal_KeyActionRowDelegate waiting_hint_delegate = {
    .selected = waiting_hint_selected,
};

/* While waiting: the arrow to the other method, and BACK cancels. */
static void cancel_row(void)
{
    static const struct Focal_FooterHint hints[2][2] = {
        [FM_RECIPE_IMPORT_SOUND] = {{FOCAL_FOOTER_GLYPH_INLINE, 0, "\xef\x80\x86 QR CODE"},
                                    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"}},
        [FM_RECIPE_IMPORT_QR] = {{FOCAL_FOOTER_GLYPH_LEFT, 0, "SOUND"}, {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"}},
    };
    const int both = can_switch();
    FOCAL_KEY_ACTION_ROW(.hints = &hints[state.mode][!both], .count = both ? 2 : 1,
        .placement = FOCAL_KEY_ACTION_FOOTER, .delegate = both ? &waiting_hint_delegate : &receive_hint_delegate);
}

/* Text in a fixed box; size and spacing in screen pixels. */
static void spaced_words(Clay_ElementId id, float x, float y, float width, float height,
                         const char *text, float size, float spacing, Clay_Color ink,
                         Clay_TextAlignment alignment)
{
    Clay_String shown = {.chars = text, .length = (int32_t)strlen(text)};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)},
                   .childAlignment = {.x = alignment == CLAY_TEXT_ALIGN_RIGHT ? CLAY_ALIGN_X_RIGHT :
                                      alignment == CLAY_TEXT_ALIGN_CENTER ? CLAY_ALIGN_X_CENTER :
                                      CLAY_ALIGN_X_LEFT,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
    }) {
        CLAY_TEXT(Focal_text(shown.chars, (unsigned int)shown.length),
            CLAY_TEXT_CONFIG({.fontSize = (uint16_t)(size + 0.5f),
                              .letterSpacing = (uint16_t)(spacing + 0.5f), .textColor = ink,
                              .wrapMode = CLAY_TEXT_WRAP_NONE, .textAlignment = alignment}));
    }
}

static void words(Clay_ElementId id, float x, float y, float width, float height,
                  const char *text, unsigned short size, Clay_Color ink,
                  Clay_TextAlignment alignment)
{
    spaced_words(id, x, y, width, height, text, size, 0.0f, ink, alignment);
}

/* A rectangle at LCD coordinates. */
static void bar(Clay_ElementId id, float x, float y, float w, float h, Clay_Color ink, float radius,
                float scale)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w * scale), CLAY_SIZING_FIXED(h * scale)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x * scale, y * scale}},
        .backgroundColor = ink,
        .cornerRadius = CLAY_CORNER_RADIUS(radius * scale),
    }) {}
}

struct waveform_props {
    uint8_t peaks[RS_BAR_COUNT];
    uint8_t ink[RS_BAR_COUNT];
    uint8_t morph; /* song mode: the bars collapse into one line, percent */
};

static void waveform(struct waveform_props props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const float scale = lcd_scale();
    const Clay_Color colors[] = {
        theme->separator, theme->group.secondary, theme->accent_red, {224, 160, 0, 255},
    };
    const float m = props.morph / 100.0f;
    for (unsigned i = 0; i < RS_BAR_COUNT; ++i) {
        const float half = ((props.peaks[i] ? (float)RS_WAVE_HALF * props.peaks[i] / 255.0f : 1.0f) *
                            (1.0f - m) + 0.75f * m) * scale;
        Clay_Color ink = colors[props.ink[i]];
        ink.a *= 1.0f - m;
        CLAY(FOCAL_IDI("receive-wave-bar", i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(9.0f * scale), CLAY_SIZING_FIXED(2 * half)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                         .offset = {(float)RS_WAVE_STEP * i * scale, RS_WAVE_HALF * scale - half}},
            .backgroundColor = ink,
            .cornerRadius = CLAY_CORNER_RADIUS(scale),
        }) {}
    }
}
FOCAL_MEMOIZABLE(waveform, struct waveform_props)

static void show_waveform(float morph)
{
    struct waveform_props props = {0};
    props.morph = (uint8_t)(100.0f * morph + 0.5f);
    const unsigned count = state.bars_written < RS_BAR_COUNT ? state.bars_written : RS_BAR_COUNT;
    const unsigned first = state.bars_written - count;
    const unsigned signal = state.frame_start > first ? state.frame_start : first;
    const unsigned accent_end = state.phase == FOCALIZED_XT20_RECEIVE_SYNC ?
        state.bars_written : signal + ((state.bars_written - signal) * state.progress + 99) / 100;
    const int flash = state.phase == FOCALIZED_XT20_RECEIVE_FLASH;
    const int locked = state.phase == FOCALIZED_XT20_RECEIVE_SYNC ||
        state.phase == FOCALIZED_XT20_RECEIVE_RECEIVING;
    const int failed = state.phase == FOCALIZED_XT20_RECEIVE_FAILED &&
        !strcmp(state.status, "INCOMPLETE");
    for (unsigned i = 0; i < RS_BAR_COUNT; ++i) {
        props.ink[i] = flash ? 2 : 0;
        if (i < RS_BAR_COUNT - count) continue;
        const unsigned bar = first + i - (RS_BAR_COUNT - count);
        props.peaks[i] = state.history[bar % RS_BAR_COUNT];
        if (locked && bar >= signal) props.ink[i] = bar < accent_end ? 2 : 1;
        if (failed && bar >= state.weak_start && bar < state.weak_end) props.ink[i] = 3;
    }
    const float scale = lcd_scale();
    FOCAL_LAYER_MEMO(FOCAL_ID("receive-waveform"), waveform, &props,
        .layout = {.sizing = {CLAY_SIZING_FIXED(((RS_BAR_COUNT - 1) * RS_WAVE_STEP + 9) * scale),
                              CLAY_SIZING_FIXED(2 * RS_WAVE_HALF * scale)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {RS_WAVE_LEFT * scale, (RS_WAVE_MID - RS_WAVE_HALF) * scale}});
}

static char *put_text(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    return out;
}

static char *put_number(char *out, unsigned value)
{
    char digits[10];
    unsigned n = 0;
    do digits[n++] = (char)('0' + value % 10u); while ((value /= 10u) && n < sizeof digits);
    while (n) *out++ = digits[--n];
    return out;
}

struct chrome_props {
    char status[RS_TEXT];
    char message[RS_TEXT];
    uint8_t gold;    /* song mode's RECIPE LEARNED: 0 off, else its opacity 1..255 */
    uint8_t rise;    /* and how far below its place it still is */
    uint8_t spacing; /* and its letter spacing, LCD pixels */
    uint8_t chip;    /* the SONG chip: 0 none, 1 white, 2 gold */
    uint8_t full;    /* the FULL RECIPE line: 0 none, 1 + percent, RS_FULL_DONE received */
    uint8_t modes;   /* the SOUND | QR CODE switch: 0 none, 1 + the selected mode */
    uint8_t over;    /* over live view: bands behind the words, which make room for the frame */
};

/* The title bar's SOUND | QR CODE switch (LEFT/RIGHT): the selected mode in
 * a filled chip, the other in secondary text, where the SONG chip sits. */
static void mode_switch(unsigned selected, float s)
{
    static const char *const words[2] = {"SOUND", "QR CODE"};
    static const unsigned char lengths[2] = {sizeof "SOUND" - 1, sizeof "QR CODE" - 1};
    static const unsigned char order[2] = {FM_RECIPE_IMPORT_SOUND, FM_RECIPE_IMPORT_QR};
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("receive-modes"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(30.0f * s)},
                   .childGap = (uint16_t)(4.0f * s),
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP,
                                      .parent = CLAY_ATTACH_POINT_RIGHT_TOP},
                     .offset = {-28.0f * s, 13.0f * s}},
    }) {
        for (unsigned k = 0; k < 2; ++k) {
            const int on = order[k] == selected;
            CLAY(FOCAL_IDI("receive-mode", k), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                           .padding = {(uint16_t)(12.0f * s), (uint16_t)(12.0f * s), 0, 0},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = on ? theme->text : (Clay_Color){0, 0, 0, 0},
                .cornerRadius = CLAY_CORNER_RADIUS(3.0f * s),
            }) {
                CLAY_TEXT(Focal_text(words[k], lengths[k]),
                    CLAY_TEXT_CONFIG({.fontSize = (uint16_t)(15.0f * s + 0.5f),
                                      .letterSpacing = (uint16_t)(2.4f * s + 0.5f),
                                      .textColor = on ? rs_chip_ink : theme->group.secondary,
                                      .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

/* The title bar's SONG chip: a beamed pair of notes and the word. */
static void song_chip(Clay_Color fill, float s)
{
    static const char word[] = "SONG";
    CLAY(FOCAL_ID("receive-song-chip"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(30.0f * s)},
                   .padding = {(uint16_t)(12.0f * s), (uint16_t)(12.0f * s), 0, 0},
                   .childGap = (uint16_t)(8.0f * s),
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP,
                                      .parent = CLAY_ATTACH_POINT_RIGHT_TOP},
                     .offset = {-28.0f * s, 13.0f * s}},
        .backgroundColor = fill,
        .cornerRadius = CLAY_CORNER_RADIUS(3.0f * s),
    }) {
        CLAY(FOCAL_ID("receive-song-icon"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(14.0f * s), CLAY_SIZING_FIXED(16.0f * s)}},
        }) {
            bar(FOCAL_ID("receive-song-icon-a"), 0.4f, 10.6f, 5.6f, 4.2f, rs_chip_ink, 2.1f, s);
            bar(FOCAL_ID("receive-song-icon-b"), 8.4f, 9.2f, 5.6f, 4.2f, rs_chip_ink, 2.1f, s);
            bar(FOCAL_ID("receive-song-icon-s"), 4.4f, 1.6f, 1.8f, 11.0f, rs_chip_ink, 0, s);
            bar(FOCAL_ID("receive-song-icon-t"), 12.4f, 0.4f, 1.8f, 11.0f, rs_chip_ink, 0, s);
            bar(FOCAL_ID("receive-song-icon-u"), 4.4f, 0.4f, 9.8f, 2.6f, rs_chip_ink, 0, s);
        }
        CLAY_TEXT(Focal_text(word, sizeof word - 1),
            CLAY_TEXT_CONFIG({.fontSize = (uint16_t)(15.0f * s + 0.5f),
                              .letterSpacing = (uint16_t)(2.4f * s + 0.5f), .textColor = rs_chip_ink,
                              .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static void listen_chrome(struct chrome_props props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Dimensions size = Focal_screenSize();
    const float s = lcd_scale();
    const float status_y = props.over ? RS_OVER_STATUS_Y : RS_STATUS_Y;
    const float message_y = props.over ? RS_OVER_MESSAGE_Y : RS_MESSAGE_Y;
    if (props.over) {
        Clay_Color band = theme->background;
        band.a = RS_OVER_BAND_ALPHA;
        bar(FOCAL_ID("receive-band-top"), 0, 0, 720, RS_TITLE_H, band, 0, s);
        bar(FOCAL_ID("receive-band-bottom"), 0, RS_OVER_BAND_Y, 720, size.height / s - RS_OVER_BAND_Y, band, 0, s);
    }
    spaced_words(FOCAL_ID("receive-title"), 28.0f * s, 0, 440.0f * s, RS_TITLE_H * s,
                 qr_available() ? "IMPORT RECIPE" : "RECEIVE BY SOUND", 19.0f * s, 3.8f * s,
                 theme->group.secondary, CLAY_TEXT_ALIGN_LEFT);
    bar(FOCAL_ID("receive-title-rule"), 0, RS_TITLE_H, 720, 1, theme->separator, 0, s);
    if (props.chip) song_chip(props.chip == 2 ? rs_gold : theme->text, s);
    else if (props.modes) mode_switch(props.modes - 1u, s);
    Clay_Color shine = rs_gold;
    shine.a = props.gold;
    spaced_words(FOCAL_ID("receive-status"), 0, (status_y + props.rise) * s, size.width, 42.0f * s,
                 props.status, (props.gold ? 30.0f : 27.0f) * s,
                 (props.gold ? props.spacing : 1.6f) * s, props.gold ? shine : theme->text,
                 CLAY_TEXT_ALIGN_CENTER);
    spaced_words(FOCAL_ID("receive-message"), 0, message_y * s, size.width, 26.0f * s,
                 props.message, 16.0f * s, 2.2f * s, theme->group.secondary, CLAY_TEXT_ALIGN_CENTER);
    if (props.full) {
        /* The ultrasonic frame under the tune: name, ISO and the rest. */
        const int done = props.full >= RS_FULL_DONE;
        const unsigned percent = done ? 100u : props.full - 1u;
        char value[8], *at = value;
        if (done) at = put_text(at, "RECEIVED");
        else at = put_text(put_number(at, percent), " %");
        *at = 0;
        spaced_words(FOCAL_ID("receive-full-label"), 60.0f * s, (RS_FULL_Y - 2) * s, 130.0f * s, 22.0f * s,
                     "FULL RECIPE", 13.0f * s, 1.8f * s, theme->group.secondary, CLAY_TEXT_ALIGN_LEFT);
        bar(FOCAL_ID("receive-full-track"), RS_FULL_BAR_X, RS_FULL_Y + 7, RS_FULL_BAR_W, 4, theme->separator, 2, s);
        if (percent)
            bar(FOCAL_ID("receive-full-fill"), RS_FULL_BAR_X, RS_FULL_Y + 7,
                RS_FULL_BAR_W * (float)percent / 100.0f, 4, done ? rs_gold : theme->accent_red, 2, s);
        spaced_words(FOCAL_ID("receive-full-value"), 560.0f * s, (RS_FULL_Y - 2) * s, 100.0f * s, 22.0f * s,
                     value, 13.0f * s, 1.8f * s, done ? rs_gold : theme->group.secondary, CLAY_TEXT_ALIGN_RIGHT);
    }
}
FOCAL_MEMOIZABLE(listen_chrome, struct chrome_props)

/* "RECEIVING" becomes "RECEIVING 61 %". */
static void with_percent(char *status, unsigned percent)
{
    unsigned at = sizeof "RECEIVING" - 1;
    status[at++] = ' ';
    if (percent >= 100) status[at++] = '1';
    if (percent >= 10) status[at++] = (char)('0' + percent / 10 % 10);
    status[at++] = (char)('0' + percent % 10);
    status[at++] = ' ';
    status[at++] = '%';
    status[at] = 0;
}

static void listening_page(void)
{
    struct chrome_props props = {0};
    copy_name(props.status, sizeof props.status, state.status);
    copy_name(props.message, sizeof props.message, state.message);
    if (state.phase == FOCALIZED_XT20_RECEIVE_RECEIVING) with_percent(props.status, state.progress);
    if (can_switch()) props.modes = (uint8_t)(1u + state.mode);
    FOCAL_LAYER_MEMO(FOCAL_ID("receive-chrome"), listen_chrome, &props,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
    show_waveform(0.0f);
    cancel_row();
}

/* ---- QR mode: live view, with a frame around what the scanner reads ---- */
enum { RS_QR_MARGIN = 28, RS_QR_GAP = 16, RS_QR_ARM = 40, RS_QR_LINE = 3 };

/* The page over live view: QR mode until a recipe is up for review. */
static int scanning_view(void)
{
    return state.mode == FM_RECIPE_IMPORT_QR && state.phase != FOCALIZED_XT20_RECEIVE_REVIEW;
}

/* The scanned part of the picture in LCD pixels, as far as the words leave it free: a code inside the marks is
 * read. The live slot fills the panel's width and is centered in its height. */
static void qr_frame(float *l, float *t, float *r, float *b)
{
    const struct FM_RecipeQrScanArea *const a = &state.qr_area;
    *l = RS_QR_MARGIN;
    *r = 720.0f - RS_QR_MARGIN;
    *t = RS_TITLE_H + RS_QR_GAP;
    *b = RS_OVER_BAND_Y - RS_QR_GAP;
    if (!a->slot_width) return;
    const float k = 720.0f / (float)a->slot_width;
    const float top = (Focal_screenSize().height / lcd_scale() - (float)a->slot_rows * k) / 2.0f;
    const float x = (float)a->x * k, y = top + (float)a->y * k;
    if (*l < x) *l = x;
    if (*t < y) *t = y;
    if (*r > x + (float)a->width * k) *r = x + (float)a->width * k;
    if (*b > y + (float)a->height * k) *b = y + (float)a->height * k;
}

static void qr_page(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const float s = lcd_scale();
    struct chrome_props props = {.over = 1};
    copy_name(props.status, sizeof props.status, state.status);
    copy_name(props.message, sizeof props.message, state.message);
    if (can_switch()) props.modes = (uint8_t)(1u + state.mode);
    FOCAL_LAYER_MEMO(FOCAL_ID("receive-chrome"), listen_chrome, &props,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});

    /* Four corners: red on a refusal, gold once a recipe is read. */
    const Clay_Color ink = state.phase == FOCALIZED_XT20_RECEIVE_FAILED ? theme->accent_red :
        state.phase == FOCALIZED_XT20_RECEIVE_FLASH ? rs_gold : (Clay_Color){255, 255, 255, 255};
    float l, t, r, b;
    qr_frame(&l, &t, &r, &b);
    r -= RS_QR_LINE;
    b -= RS_QR_LINE;
    const float corner_x[4] = {l, r - RS_QR_ARM + RS_QR_LINE, l, r - RS_QR_ARM + RS_QR_LINE};
    const float corner_y[4] = {t, t, b, b};
    const float stem_x[4] = {l, r, l, r};
    const float stem_y[4] = {t, t, b - RS_QR_ARM + RS_QR_LINE, b - RS_QR_ARM + RS_QR_LINE};
    for (unsigned k = 0; k < 4; ++k) {
        bar(FOCAL_IDI("receive-qr-arm", k), corner_x[k], corner_y[k], RS_QR_ARM, RS_QR_LINE, ink, 0, s);
        bar(FOCAL_IDI("receive-qr-stem", k), stem_x[k], stem_y[k], RS_QR_LINE, RS_QR_ARM, ink, 0, s);
    }
    cancel_row();
}

/* ---- song mode: the staff ---- */

#include "xt20_song_glyphs.generated.inc"

enum {
    STAFF_BOTTOM = SIG_BOTTOM, STAFF_GAP = 16, /* the middle line meets the waveform's */
    STAFF_LEFT = 36, STAFF_RIGHT = 686,
    NOTES_LEFT = 150, NOTES_RIGHT = 700, /* notes fade in after the signature */
    NOW_X = 520,                         /* where the newest sound arrives */
    EIGHTH_PX = 30, STEM_PX = 50,
    HOLD_EIGHTHS = 5,                    /* the staff stops this far past the last note */
    VISIBLE = 24,
    MORPH_MS = 500, LEARN_MS = 1400, PLOP_MS = 220,
};

static float staff_y(int pos) { return STAFF_BOTTOM - pos * (STAFF_GAP / 2.0f); }
static float clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
static float ease(float x) { x = clamp01(x); return x * x * (3.0f - 2.0f * x); }

static Clay_Color faded(Clay_Color c, float alpha)
{
    c.a *= clamp01(alpha);
    return c;
}

/* One frame of the staff: every value is in 720-wide LCD pixels. */
struct staff_props {
    int16_t x10[VISIBLE];   /* note x, tenths of a pixel */
    int8_t pos[VISIBLE];
    uint8_t dur[VISIBLE];
    uint8_t ink[VISIBLE];   /* 0 text, 1 the newest note, 2 gold */
    uint8_t alpha[VISIBLE]; /* 0..255 */
    uint8_t stem[VISIBLE];  /* the stem's alpha: it follows its head */
    uint8_t grow[VISIBLE];  /* the plop: head scale - 1, hundredths */
    uint8_t beam[VISIBLE];  /* beamed with the next note */
    int16_t bar_x10[4];
    uint8_t bar_alpha[4];
    uint8_t count, bars, morph, signature, ottava;
    uint8_t spark[7];       /* sparkle phase 1..255, 0 none */
};

/* The note-head sprites (xt20_song_glyphs.generated.inc), unpacked once into
 * white pixels with the sprite's alpha; the page tints them per note. */
enum { SPRITE_FILLED, SPRITE_HOLLOW, SPRITE_GLOW, SPRITES };

static int sprite(unsigned k, struct Focal_LayerGLImage *out)
{
    static const unsigned short sizes[SPRITES][2] = {
        {HEAD_TEXELS_W, HEAD_TEXELS_H}, {HEAD_TEXELS_W, HEAD_TEXELS_H}, {GLOW_TEXELS_W, GLOW_TEXELS_H},
    };
    static const unsigned char *const alpha[SPRITES] = {
        song_head_filled, song_head_hollow, song_head_glow,
    };
    enum { HEAD_PIXELS = HEAD_TEXELS_W * HEAD_TEXELS_H, GLOW_PIXELS = GLOW_TEXELS_W * GLOW_TEXELS_H };
    static const unsigned offsets[SPRITES] = {0, HEAD_PIXELS, 2 * HEAD_PIXELS};
    if (!state.sprites) {
        state.sprites = x70_malloc((2 * HEAD_PIXELS + GLOW_PIXELS) * sizeof *state.sprites);
        if (!state.sprites) return 0;
        for (unsigned i = 0; i < SPRITES; ++i)
            for (unsigned p = 0; p < (unsigned)sizes[i][0] * sizes[i][1]; ++p)
                state.sprites[offsets[i] + p] = 0xffffff00u | alpha[i][p];
    }
    *out = (struct Focal_LayerGLImage){
        state.sprites + offsets[k], sizes[k][0], sizes[k][1], sizes[k][0], 1,
    };
    return 1;
}

/* A sprite centred on (x, y) in a w x h LCD-pixel box, tinted. */
static void draw_sprite(Clay_ElementId id, unsigned k, float x, float y, float w, float h,
                        Clay_Color ink, float scale)
{
    struct Focal_LayerGLImage image;
    if (ink.a <= 0.0f || !sprite(k, &image)) return;
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w * scale), CLAY_SIZING_FIXED(h * scale)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {(x - w / 2) * scale, (y - h / 2) * scale}},
    }) {
        /* One renderer slot per sprite, shared by every note. */
        Focal_ImageTinted(FOCAL_IDI("song-sprite-image", id.id), CLAY_IDI("song-sprite", k).id,
                          &image, ink, 1);
    }
}

static void staff(struct staff_props props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const float scale = lcd_scale();
    const Clay_Color inks[3] = {theme->text, theme->accent_red, rs_gold};
    const float morph = props.morph / 100.0f;
    const Clay_Color line = faded(rs_staff_ink, 0.4f + 0.6f * morph);
    const float mid = staff_y(4);

    /* The waveform's line opens into the five staff lines. */
    for (unsigned k = 0; k < 5; ++k)
        bar(FOCAL_IDI("song-line", k), STAFF_LEFT, mid + ((float)k - 2.0f) * STAFF_GAP * morph - 0.75f,
            STAFF_RIGHT - STAFF_LEFT, 1.5f, line, 0, scale);
    if (props.signature && state.signature) {
        const struct Focal_LayerGLImage image = {
            state.signature, SIG_W, SIG_H, SIG_W, props.signature,
        };
        CLAY(FOCAL_ID("song-signature"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(SIG_W * scale), CLAY_SIZING_FIXED(SIG_H * scale)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {SIG_LEFT * scale, SIG_TOP * scale}},
        }) {
            Focal_Image(FOCAL_ID("song-signature-image"), &image);
        }
        if (props.ottava)
            words(FOCAL_ID("song-8va"), 44 * scale, 102 * scale, 40 * scale, 18 * scale, "8va",
                  (unsigned short)(13 * scale + 0.5f), theme->group.secondary, CLAY_TEXT_ALIGN_LEFT);
    }
    for (unsigned k = 0; k < props.bars; ++k)
        bar(FOCAL_IDI("song-bar", k), props.bar_x10[k] / 10.0f, staff_y(8), 1.5f, 4 * STAFF_GAP + 1,
            faded(rs_staff_ink, props.bar_alpha[k] / 255.0f), 0, scale);

    for (unsigned i = 0; i < props.count; ++i) {
        const float x = props.x10[i] / 10.0f, y = staff_y(props.pos[i]), a = props.alpha[i] / 255.0f;
        const float g = 1.0f + props.grow[i] / 100.0f;
        const Clay_Color ink = faded(inks[props.ink[i]], a), ledger = faded(rs_staff_ink, a);
        for (int p = 10, k = 0; p <= props.pos[i]; p += 2, ++k)
            bar(FOCAL_IDI("song-ledger", i * 8u + (unsigned)k), x - 13, staff_y(p) - 0.75f, 26, 1.5f, ledger, 0, scale);
        for (int p = -2, k = 4; p >= props.pos[i]; p -= 2, ++k)
            bar(FOCAL_IDI("song-ledger", i * 8u + (unsigned)k), x - 13, staff_y(p) - 0.75f, 26, 1.5f, ledger, 0, scale);
        if (props.ink[i]) /* the newest note glows red, learned notes glow gold */
            draw_sprite(FOCAL_IDI("song-glow", i), SPRITE_GLOW, x, y, GLOW_W * g, GLOW_H * g,
                        faded(inks[props.ink[i]], (props.ink[i] == 1 ? 0.9f : 0.6f) * a), scale);
        draw_sprite(FOCAL_IDI("song-head", i), props.dur[i] >= 4 ? SPRITE_HOLLOW : SPRITE_FILLED,
                    x, y, HEAD_W * g, HEAD_H * g, ink, scale);
        if (props.dur[i] == 6) /* dotted */
            bar(FOCAL_IDI("song-dot", i), x + 13, y - 6, 5, 5, ink, 2.5f, scale);
    }
    /* Stems, and beams over two eighths of one beat. */
    for (unsigned i = 0; i < props.count; ++i) {
        const unsigned n = props.beam[i] && i + 1 < props.count ? 2 : 1;
        float mean = 0;
        for (unsigned k = 0; k < n; ++k) mean += props.pos[i + k];
        const int up = mean / n < 4.0f;
        float end = up ? 1e9f : -1e9f;
        for (unsigned k = 0; k < n; ++k) {
            const float y = staff_y(props.pos[i + k]);
            end = up ? (y - STEM_PX < end ? y - STEM_PX : end) : (y + STEM_PX > end ? y + STEM_PX : end);
        }
        for (unsigned k = 0; k < n; ++k) {
            const unsigned j = i + k;
            const float x = props.x10[j] / 10.0f, y = staff_y(props.pos[j]);
            const float sx = up ? x + 7.5f : x - 6.5f;
            const Clay_Color ink = faded(inks[props.ink[j]], props.stem[j] / 255.0f);
            bar(FOCAL_IDI("song-stem", j), sx, up ? end : y, 1.8f, up ? y - end : end - y, ink, 0, scale);
            if (n == 1 && props.dur[j] == 1)
                bar(FOCAL_IDI("song-flag", j), sx, up ? end : end - 5, 10, 5, ink, 2.5f, scale);
        }
        if (n == 2) {
            const float x0 = props.x10[i] / 10.0f, x1 = props.x10[i + 1] / 10.0f;
            const float sx = up ? 7.5f : -6.5f;
            const uint8_t k = props.ink[i + 1] > props.ink[i] ? props.ink[i + 1] : props.ink[i];
            /* The beam fades with the fainter of its stems (one may leave at the left). */
            const uint8_t alpha = props.stem[i] < props.stem[i + 1] ? props.stem[i] : props.stem[i + 1];
            bar(FOCAL_IDI("song-beam", i), x0 + sx, up ? end : end - 5, x1 - x0 + 1.8f, 5,
                faded(inks[k], alpha / 255.0f), 0, scale);
            ++i;
        }
    }
    /* The learned effect's sparkles: four-pointed stars that grow, turn faint and come back. */
    static const short spots[7][2] = {
        {191, 107}, {311, 247}, {431, 115}, {531, 237}, {621, 129}, {251, 179}, {671, 207},
    };
    for (unsigned k = 0; k < 7; ++k) {
        if (!props.spark[k]) continue;
        const float p = (props.spark[k] - 1) / 254.0f;
        const float o = p < 0.4f ? p / 0.4f : 1.0f - (p - 0.4f) / 0.6f;
        const float size = 22.0f * (p < 0.4f ? 0.3f + 0.7f * p / 0.4f : 1.0f - 0.6f * (p - 0.4f) / 0.6f);
        const float thin = size / 9.0f + 0.6f, thick = size / 3.6f, inner = size * 0.42f;
        const float x = spots[k][0], y = spots[k][1];
        const Clay_Color ink = faded(rs_gold, o);
        /* Long thin arms over a short thick cross: the arms taper to points. */
        bar(FOCAL_IDI("song-spark-h", k), x - size / 2, y - thin / 2, size, thin, ink, thin / 2, scale);
        bar(FOCAL_IDI("song-spark-v", k), x - thin / 2, y - size / 2, thin, size, ink, thin / 2, scale);
        bar(FOCAL_IDI("song-spark-x", k), x - inner / 2, y - thick / 2, inner, thick, ink, thick / 2, scale);
        bar(FOCAL_IDI("song-spark-y", k), x - thick / 2, y - inner / 2, thick, inner, ink, thick / 2, scale);
    }
}
FOCAL_MEMOIZABLE(staff, struct staff_props)

/* The style's clef and key signature, unpacked once per style. */
static unsigned signature_revision(int style)
{
    if (style < 0 || style >= 4) return 0;
    if (state.signature_style == style) return (unsigned)style + 1u;
    if (!state.signature) state.signature = x70_malloc(SIG_W * SIG_H * sizeof *state.signature);
    if (!state.signature) return 0;
    const Clay_Color c = Focal_theme()->text;
    const uint32_t rgb = (uint32_t)c.r << 24 | (uint32_t)c.g << 16 | (uint32_t)c.b << 8;
    const unsigned char *run = song_signatures[style];
    unsigned at = 0;
    for (unsigned i = 0; i < song_signature_bytes[style] && at < SIG_W * SIG_H; ++i) {
        const uint32_t pixel = rgb | (run[i] & 15u) * 17u;
        for (unsigned k = 0; k <= run[i] >> 4u && at < SIG_W * SIG_H; ++k) state.signature[at++] = pixel;
    }
    while (at < SIG_W * SIG_H) state.signature[at++] = 0;
    state.signature_style = style;
    return (unsigned)style + 1u;
}

/* The song's clock in ms from the motif's first note: the receiver's,
 * carried forward between audio chunks; once the recipe is learned it runs
 * on so the staff glides to rest (the page holds it past the last note). */
static unsigned song_clock(unsigned now)
{
    if (state.phase == FOCALIZED_XT20_RECEIVE_LEARNED) return state.frozen_ms + (now - state.learned_ms);
    const unsigned ahead = now - state.song_ms_at;
    return state.song_ms + (ahead < 150u ? ahead : 150u);
}

/* Notes fade in after the signature and out at the right edge. */
static float note_fade(float x)
{
    if (x < NOTES_LEFT - 6 || x > NOTES_RIGHT) return 0.0f;
    return x < NOTES_LEFT + 14 ? (x - (NOTES_LEFT - 6)) / 20.0f : 1.0f;
}

static void song_page(void)
{
    struct staff_props props = {0};
    struct chrome_props chrome = {0};
    const unsigned now = (unsigned)Focal_nowMs();
    const int learned = state.phase == FOCALIZED_XT20_RECEIVE_LEARNED;
    const struct as_style_info *info = as_style(state.song_style);
    const float morph = ease((float)(now - state.detect_ms) / MORPH_MS);
    const float learn_s = learned ? (float)(now - state.since_ms) / 1000.0f : 0.0f;
    const float learn = learned ? ease(learn_s * 1000.0f / LEARN_MS) : 0.0f;
    props.morph = (uint8_t)(100.0f * morph + 0.5f);
    if (state.song && info) {
        const float beat = (float)song_clock(now) / (float)info->eighth_ms;
        struct as_note last = {0};
        (void)as_note(state.song, state.song_notes ? state.song_notes - 1 : 0, &last);
        const float hold = (float)last.e + HOLD_EIGHTHS;
        const float shown = beat < hold || !state.song_notes ? beat : hold;
        if (morph >= 0.5f) {
            props.signature = (uint8_t)signature_revision(state.song_style);
            props.ottava = (uint8_t)info->ottava;
        }
        unsigned first = state.song_notes;
        while (first > 0 && state.song_notes - first < VISIBLE) {
            struct as_note n;
            if (as_note(state.song, first - 1, &n) ||
                NOW_X + (n.e - shown) * EIGHTH_PX < NOTES_LEFT - 30) break;
            --first;
        }
        for (unsigned i = first; i < state.song_notes; ++i) {
            struct as_note n;
            if (as_note(state.song, i, &n)) break;
            const float x = NOW_X + ((float)n.e - shown) * EIGHTH_PX;
            const unsigned k = props.count++;
            const unsigned seen = state.note_ms[i < AS_MAX_NOTES ? i : 0];
            const float age = seen ? (float)(now - seen) : 1e6f;
            const float a = note_fade(x) * (seen ? clamp01(age / 60.0f) : morph);
            props.x10[k] = (int16_t)(x * 10.0f);
            props.pos[k] = n.pos;
            props.dur[k] = n.dur;
            props.alpha[k] = (uint8_t)(255.0f * a);
            props.stem[k] = (uint8_t)(255.0f * a * (seen ? clamp01((age - 40.0f) / 120.0f) : 1.0f));
            props.grow[k] = seen ? (uint8_t)(60.0f * (1.0f - ease(age / PLOP_MS))) : 0;
            props.ink[k] = learned ?
                ((props.count > 1 ? (float)k : 0.0f) <= learn * 1.05f * (float)(state.song_notes - first - 1) ? 2 : 0) :
                i + 1 == state.song_notes ? 1 : 0;
            if (i + 1 < state.song_notes) {
                struct as_note m;
                if (!as_note(state.song, i + 1, &m))
                    props.beam[k] = n.dur == 1 && m.dur == 1 && n.e % 2 == 0 && m.e == n.e + 1;
            }
        }
        if (props.count && props.beam[props.count - 1]) props.beam[props.count - 1] = 0;
        /* Bar lines come in with the sound. */
        for (unsigned b = 1; props.bars < 4 && b <= 31; ++b) {
            const float e = b * 8.0f - 0.55f, x = NOW_X + (e - shown) * EIGHTH_PX;
            if (e > beat || x < NOTES_LEFT - 6 || x > NOTES_RIGHT) continue;
            props.bar_x10[props.bars] = (int16_t)(x * 10.0f);
            props.bar_alpha[props.bars++] = (uint8_t)(255.0f * note_fade(x) * morph);
        }
    }
    chrome.chip = learned ? 2 : 1;
    if (state.full_size > 0) chrome.full = RS_FULL_DONE;
    else if (state.full_progress && !learned) chrome.full = (uint8_t)(1u + state.full_progress);
    if (learned) {
        for (unsigned k = 0; k < 7; ++k) {
            const float a = learn_s - k * 0.23f;
            if (a < 0.0f) continue;
            const float p = (a - 1.6f * (float)(int)(a / 1.6f)) / 1.6f;
            props.spark[k] = (uint8_t)(1.0f + 254.0f * p);
        }
        const float r = ease(learn_s / 0.7f);
        copy_name(chrome.status, sizeof chrome.status, "RECIPE LEARNED");
        copy_name(chrome.message, sizeof chrome.message, state.name);
        Focal_Material_textCase((struct Focal_MaterialOptions){.uppercase = 1}, chrome.message);
        chrome.gold = (uint8_t)(1.0f + 254.0f * r);
        chrome.rise = (uint8_t)(10.0f * (1.0f - r));
        /* The title settles from wide to its normal tracking. */
        chrome.spacing = (uint8_t)(30.0f * (0.5f - 0.28f * r) + 0.5f);
    } else {
        copy_name(chrome.status, sizeof chrome.status, state.status);
        if (!strcmp(state.status, "RECEIVING") && state.song_percent)
            with_percent(chrome.status, state.song_percent);
        if (state.song_data_heard && state.song_data_notes) {
            /* "SONG 17 OF 28 NOTES" */
            char *at = put_text(chrome.message, "SONG ");
            at = put_number(at, state.song_data_heard);
            at = put_text(at, " OF ");
            at = put_number(at, state.song_data_notes);
            at = put_text(at, " NOTES");
            *at = 0;
        } else {
            copy_name(chrome.message, sizeof chrome.message, "KEEP PLAYING");
        }
    }
    FOCAL_LAYER_MEMO(FOCAL_ID("receive-chrome"), listen_chrome, &chrome,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
    if (morph < 1.0f) show_waveform(morph);
    FOCAL_LAYER_MEMO(FOCAL_ID("song-staff"), staff, &props,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {0, 0}});
    cancel_row();
}

static void review_select(void *context, uint32_t member)
{
    (void)context;
    if (member == CLAY_ID("receive-import").id) import();
    else close_page();
}

static void review_focus(void *context, uint32_t member)
{
    (void)context;
    Focalized_xt20ReceiveProbe.focused = member == CLAY_ID("receive-discard").id;
    FM_FocalHost_changed();
}

static int review_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    const struct Focal_Theme *theme = context;
    (void)member;
    int steps;
    if (event->kind == FOCAL_MOVE && event->direction == FOCAL_UP) steps = -1;
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_DOWN) steps = 1;
    else if (event->kind == FOCAL_ADJUST) steps = event->amount;
    else return 0;

    const float row_height = Focal_Row_height(theme, Focal_screenSize().height);
    const float offset = Focal_ScrollView_scrollByID(CLAY_ID("receive-review-list").id,
                                                        steps * row_height, event->time_ms);
    Focalized_xt20ReceiveProbe.row_top = (unsigned)(offset / row_height + 0.0001f);
    FM_FocalHost_inputApplied();
    return 1;
}

static void review_button(Clay_ElementId id, const char *caption, const struct Focal_Theme *theme,
                          int touch_enabled)
{
    const int focused = Focal_focused(id.id);
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .focusable = true,
        .interactive = touch_enabled,
        .backgroundColor = focused ? theme->focus_bar : theme->background,
        .border = {.color = theme->accent_blue,
                   .width = {.left = focused ? theme->focus_stripe_width : 0}},
    }) {
        CLAY_TEXT(Focal_text(caption, (unsigned)strlen(caption)),
            CLAY_TEXT_CONFIG({.fontSize = theme->text_size, .textColor = theme->text}));
    }
}

static void review_page(const struct Focal_Theme *theme)
{
    const Clay_Dimensions size = Focal_screenSize();
    const float margin = 36.0f;
    const float width = size.width - 2 * margin;
    const float footer = (float)(theme->key_action.height + theme->key_action.bottom);
    const float buttons_y = size.height - footer - 70.0f;
    const float list_top = (float)theme->title_height + 6.0f;
    struct Focal_TitleBarProps title = {.accent = FOCAL_ACCENT_BLUE};
    char heading[RS_NAME_MAX + sizeof "ADD RECIPE ?"];
    memcpy(heading, "ADD RECIPE ", sizeof "ADD RECIPE " - 1);
    copy_name(heading + sizeof "ADD RECIPE " - 1,
              sizeof heading - sizeof "ADD RECIPE ", state.name);
    unsigned end = (unsigned)strlen(heading);
    heading[end++] = '?';
    heading[end] = 0;
    const struct Focal_MaterialOptions uppercase = {.uppercase = 1};
    Focal_Material_textCase(uppercase, heading);
    Focal_textSet(&title.title, heading);
    Focal_TitleBar(title);

    const float row_height = Focal_Row_height(theme, size.height);
    const float list_height = buttons_y - list_top - 34.0f;
    const unsigned visible = list_height >= row_height ? (unsigned)(list_height / row_height) : 1;
    const int key_only = FM_xpp_window_panel() == FM_XPP_PANEL_EVF;
    const struct Focal_ScrollViewStyle style = {
        .indicator_width = theme->scrollbar_width,
        .indicator_inset = theme->scrollbar_inset,
        .indicator_min_length = theme->scrollbar_min_length,
        .indicator_color = theme->scrollbar_color,
        .indicator_persistent = 1,
        .key_only = key_only,
    };
    const float text_width = width - 2 * style.indicator_inset - style.indicator_width;
    CLAY(FOCAL_ID("receive-review-viewport"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(visible * row_height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {margin, list_top}},
    }) {
        FOCAL_SCROLL_VIEW(CLAY_ID("receive-review-list"), &style,
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            for (unsigned row = 0; row < state.rows; ++row) {
                char label[RS_TEXT], value[RS_TEXT];
                if (!recipes_receive_row(row, label, sizeof label, value, sizeof value)) continue;
                Focal_Material_textCase(uppercase, label);
                Focal_Material_textCase(uppercase, value);
                CLAY(FOCAL_IDI("receive-review-row", row), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(text_width), CLAY_SIZING_FIXED(row_height)}},
                }) {
                    words(FOCAL_IDI("receive-review-label", row), 0, 0, text_width, row_height,
                          label, theme->text_size, theme->text, CLAY_TEXT_ALIGN_LEFT);
                    words(FOCAL_IDI("receive-review-value", row), 0, 0, text_width, row_height,
                          value, theme->text_size, theme->group.secondary, CLAY_TEXT_ALIGN_RIGHT);
                }
            }
        }
    }
    if (state.status[0])
        words(FOCAL_ID("receive-review-message"), margin, buttons_y - 26.0f, width, 20.0f,
              state.status, theme->popup_tag_size, theme->text, CLAY_TEXT_ALIGN_CENTER);
    struct Focal_FocusGroupProps focus = {
        .preferred = CLAY_ID("receive-import").id,
        .takes_focus = 1,
        .on_select = review_select,
        .on_event = review_event,
        .on_focus = review_focus,
        .context = (void *)theme,
    };
    CLAY(FOCAL_ID("review-actions"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(52)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {margin, buttons_y}},
    }) {
        FOCAL_FOCUS_GROUP(CLAY_ID("receive-review-focus"), &focus,
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
            .childGap = 20) {
            review_button(CLAY_ID("receive-import"), "IMPORT", theme, !key_only);
            review_button(CLAY_ID("receive-discard"), "DISCARD", theme, !key_only);
        }
    }
    CLAY(FOCAL_ID("receive-review-space"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {}
    FOCAL_KEY_ACTION_ROW(.hints = &receive_hint, .count = 1,
        .placement = FOCAL_KEY_ACTION_FOOTER, .delegate = &receive_hint_delegate);
}

static void draw_page(void)
{
    if (!Focalized_xt20ReceiveOpened) return;
    const struct Focal_Theme *theme = Focal_theme();
    ++Focalized_xt20ReceiveProbe.passes;
    FOCAL_COMPONENT(Focalized_XT20ReceiveScreen) {
        unsigned *owned = FOCAL_STATE(unsigned);
        if (!owned) return;
        Focal_work(owned, FM_FOCAL_CHANGE_FRAME, poll_audio);
        FOCAL_LAYER(FOCAL_ID("panel"),
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = scanning_view() ? (Clay_Color){0, 0, 0, 0} : theme->background,
        ) {
            if (state.phase == FOCALIZED_XT20_RECEIVE_REVIEW) review_page(theme);
            else if (state.mode == FM_RECIPE_IMPORT_QR) qr_page();
            else if (state.phase == FOCALIZED_XT20_RECEIVE_SONG ||
                     state.phase == FOCALIZED_XT20_RECEIVE_LEARNED) song_page();
            else listening_page();
        }
    }
}

static int page_key(const struct Focal_Event *event)
{
    if (!Focalized_xt20ReceiveOpened || !event) return 0;
    ++Focalized_xt20ReceiveProbe.keys;
    Focalized_xt20ReceiveProbe.last_kind = event->kind;
    Focalized_xt20ReceiveProbe.last_direction = event->direction;
    Focalized_xt20ReceiveProbe.last_key = event->key;
    if (event->kind == FOCAL_BACK) {
        on_cancel();
    } else if (event->kind == FOCAL_MOVE &&
               (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT) && can_switch()) {
        /* The switch reads SOUND | QR CODE. */
        switch_mode(event->direction == FOCAL_LEFT ? FM_RECIPE_IMPORT_SOUND : FM_RECIPE_IMPORT_QR);
    } else if (state.phase == FOCALIZED_XT20_RECEIVE_REVIEW) {
        struct Focal_Event review = *event;
        review.time_ms = FM_FocalHost_timestampMs();
        (void)Focal_dispatchCurrent(&review);
        FM_FocalHost_schedule();
    }
    return 1;
}

int (*const Focalized_xt20ReceiveOpenPage)(void) = open_page;
int (*const Focalized_xt20ReceiveOpenMode)(int) = open_mode;
void (*const Focalized_xt20ReceiveDrawPage)(void) = draw_page;
void (*const Focalized_xt20ReceiveClosePage)(void) = close_page;
int (*const Focalized_xt20ReceivePageKey)(const struct Focal_Event *) = page_key;
#endif
