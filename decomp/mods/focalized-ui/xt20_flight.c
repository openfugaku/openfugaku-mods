/* Development-card flight recorder for the X-T20 page (camera freeze
 * diagnosis, owner approval 2026-11-22).
 *
 * The UI task records an entry when the page opens, closes, hides for a stock
 * screen, shows again, fails, and when the camera mode changes. An entry holds
 * stock's mode and menu position, the page's state and the LCD window's state
 * and interrupt counts (lib/xpp-gl window.h). The last FLIGHT_SLOTS entries
 * stay in RAM (Focalized_xt20Flight). After each recorded entry the stock timer
 * task writes the new lines into FUJIMOD/FOCAL.LOG, one 96-byte text line per
 * slot, so the file survives a freeze that needs a power cycle. Nothing else
 * writes the file; only recorded entries cause writes. At start the existing
 * file is read to continue its sequence (a read, no write).
 *
 * Line: sequence, boot, ms, event, mode and pending mode, menu open, menu key,
 * row, page bits (open 1, hidden 2, closing 4, Q 8), window state bits, then
 * window counts (commits, owed commits, boundaries, owed boundaries,
 * notifications, arms, failed arms, hides, retires), all hexadecimal. */
#include "xt20_crumbs.h"
#include "fm_cardio.h"
#include "fm_cardio_shot.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"
#include "fm_camera_state.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "xpp_gl.h"
#include "x70mod.h"
#include "xpp_settings.h"

extern volatile unsigned char ui_mode;
extern volatile unsigned char ui_mode_pending;
extern volatile unsigned char menu_open;
extern volatile struct { const void *table; unsigned short key, reserved; unsigned int row; }
    menu_node;

enum { FLIGHT_SLOTS = 64, FLIGHT_LINE = 96, FLIGHT_FILE = FLIGHT_SLOTS * FLIGHT_LINE };
enum { FLIGHT_RETRY_MS = 50, FLIGHT_POLL_MS = 20, FLIGHT_RETRIES = 200 };
/* Diagnostic A/B (cap11fu): 0 keeps the recorder in RAM only, so the page
 * never reads or writes FUJIMOD/FOCAL.LOG. Camera freezes on cap11ft came
 * while the writer had lines pending; this card tells whether its card I/O
 * takes part. A volatile word keeps the writer (and its declared buffers) in
 * the image; nothing sets it. */
volatile unsigned int Focalized_xt20FlightCardWrites;
#define FLIGHT_FOLDER "FUJIMOD"
#define FLIGHT_NAME "FOCAL.LOG"

struct Focalized_XT20FlightEntry {
    unsigned int ready; /* index + 1 once filled */
    unsigned int ms, event, mode, menu, key, row, page, window;
    struct FM_XppWindowFlight counts;
};

/* RAM copy: readable over ff80 or USB while the camera still answers. */
struct Focalized_XT20Flight {
    unsigned int magic, recorded, written, boot, base, failures, last_status;
    struct Focalized_XT20FlightEntry entries[FLIGHT_SLOTS];
};
/* Zero-filled data region (outside the executable region, like lib/settings'
 * card buffers); the magic is set by the first entry. */
volatile struct Focalized_XT20Flight Focalized_xt20Flight
    X70_DATA_REGION_ZERO(focalized_xt20_flight);

/* Focal entry/exit counters (xt20_crumbs.h), read over ff80. */
volatile struct Focalized_XT20Crumbs Focalized_xt20Crumbs
    X70_DATA_REGION_ZERO(focalized_xt20_crumbs);

static X70_SHARED struct FM_CardioJob flight_job;
static FM_CardioMedium flight_medium;   /* the SD card the file was read from */
static char flight_file[FLIGHT_FILE + 1] __attribute__((aligned(64)))
    X70_DATA_REGION_ZERO(focalized_xt20_flight_file);
static char flight_line[FLIGHT_LINE] __attribute__((aligned(64)))
    X70_DATA_REGION_ZERO(focalized_xt20_flight_line);
/* Timer task only. */
static enum { FLIGHT_START, FLIGHT_READING, FLIGHT_READY, FLIGHT_CREATING, FLIGHT_WRITING,
              FLIGHT_OFF } flight_state;
static int flight_file_present;
static unsigned int flight_writing, flight_retries, flight_reads;
static X70_SHARED volatile unsigned int flight_events_seen;
extern unsigned int FM_XppFocal_flightPage(void);

static const char *const flight_events[] = {
    "BOOT", "OPEN", "CLOS", "HIDE", "SHOW", "MODE", "FAIL", "LATE",
};

/* The stock one-shot software timer lib/settings uses on this body. */
static struct x70_timer flight_timer;
static X70_SHARED volatile unsigned int flight_armed;
static void flight_run(void);
static void flight_fire(void)
{
    __atomic_store_n(&flight_armed, 0u, __ATOMIC_RELEASE);
    flight_run();
}
XPP_STOCK_CALLBACK(flight_fire);
static void flight_schedule(unsigned int ms)
{
    if (__atomic_exchange_n(&flight_armed, 1u, __ATOMIC_ACQ_REL)) return;
    if (x70_timer_start(&flight_timer, X70_TIMER_ONESHOT, ms ? ms : 1u, flight_fire))
        __atomic_store_n(&flight_armed, 0u, __ATOMIC_RELEASE);
}

static char *hex(char *out, unsigned int value, unsigned int digits)
{
    unsigned int shift = digits * 4u;
    while (digits--) {
        shift -= 4u;
        *out++ = "0123456789ABCDEF"[(value >> shift) & 15u];
    }
    *out++ = ' ';
    return out;
}

static unsigned int parse_hex(const char *text, unsigned int digits, int *ok)
{
    unsigned int value = 0;
    while (digits--) {
        char c = *text++;
        unsigned int nibble;
        if (c >= '0' && c <= '9') nibble = (unsigned int)(c - '0');
        else if (c >= 'A' && c <= 'F') nibble = (unsigned int)(c - 'A' + 10);
        else { *ok = 0; return 0; }
        value = value << 4 | nibble;
    }
    return value;
}

static void format_line(char *line, const volatile struct Focalized_XT20FlightEntry *entry,
                        unsigned int sequence, unsigned int boot)
{
    char *out = line, *end = line + FLIGHT_LINE - 2;
    unsigned int event = entry->event;
    const char *name = event < sizeof flight_events / sizeof flight_events[0] ?
        flight_events[event] : "????";
    out = hex(out, sequence, 8);
    out = hex(out, boot, 4);
    out = hex(out, entry->ms, 8);
    for (int i = 0; i < 4; ++i) *out++ = name[i];
    *out++ = ' ';
    out = hex(out, entry->mode, 2);
    out = hex(out, entry->menu, 1);
    out = hex(out, entry->key, 4);
    out = hex(out, entry->row, 2);
    out = hex(out, entry->page, 1);
    out = hex(out, entry->window, 3);
    out = hex(out, entry->counts.commits, 4);
    out = hex(out, entry->counts.commit_owed, 2);
    out = hex(out, entry->counts.boundaries, 4);
    out = hex(out, entry->counts.boundary_owed, 2);
    out = hex(out, entry->counts.notifies, 4);
    out = hex(out, entry->counts.arms, 4);
    out = hex(out, entry->counts.arm_failures, 2);
    out = hex(out, entry->counts.hides, 2);
    out = hex(out, entry->counts.retires, 2);
    while (out < end) *out++ = ' ';
    end[0] = '\r';
    end[1] = '\n';
}

static void blank_file(void)
{
    for (unsigned int slot = 0; slot < FLIGHT_SLOTS; ++slot) {
        char *line = flight_file + slot * FLIGHT_LINE;
        for (unsigned int i = 0; i < FLIGHT_LINE - 2; ++i) line[i] = ' ';
        line[FLIGHT_LINE - 2] = '\r';
        line[FLIGHT_LINE - 1] = '\n';
    }
}

/* Continue the previous file's sequence and boot count. */
static void adopt_file(unsigned int length)
{
    unsigned int best = 0, boot = 0, any = 0;
    if (length != FLIGHT_FILE) return;
    for (unsigned int slot = 0; slot < FLIGHT_SLOTS; ++slot) {
        const char *line = flight_file + slot * FLIGHT_LINE;
        int ok = 1;
        unsigned int sequence = parse_hex(line, 8, &ok);
        unsigned int line_boot = parse_hex(line + 9, 4, &ok);
        if (!ok) continue;
        if (!any || sequence >= best) { best = sequence; boot = line_boot; }
        any = 1;
    }
    flight_file_present = 1;
    if (!any) return;
    Focalized_xt20Flight.base = best + 1u;
    Focalized_xt20Flight.boot = (boot + 1u) & 0xffffu;
}

static int card_free(void)
{
    return FM_Cardio_ready() && !FM_Cardio_busy() &&
#ifdef XPP_CARDIO_SHOT_QUIET_MS
        !FM_Cardio_captureActive() &&
#endif
#ifdef XPP_CARDIO_STOCK_GATE
        !FM_Cardio_stockBusy() &&
#endif
        FM_CameraState_normalMode(FM_CameraState_mode());
}

static void flight_run(void)
{
    volatile struct Focalized_XT20Flight *flight = &Focalized_xt20Flight;
    switch (flight_state) {
    case FLIGHT_START:
        if (!card_free()) break;
        flight_medium = FM_CardioCurrentMedium();
        if (FM_Cardio_read(&flight_job, FLIGHT_FOLDER, FLIGHT_NAME, flight_file,
                            FLIGHT_FILE + 1) == 0)
            flight_state = FLIGHT_READING;
        break;
    case FLIGHT_READING:
        if (flight_job.state == FM_CARDIO_BUSY) {
            flight_schedule(FLIGHT_POLL_MS);
            return;
        }
        if (flight_job.state == FM_CARDIO_DONE) {
            adopt_file((unsigned int)flight_job.length);
        } else if (++flight_reads < 3u) {
            /* Not necessarily missing: never replace a file read failed once. */
            flight_state = FLIGHT_START;
            break;
        }
        flight_state = FLIGHT_READY;
        /* fall through */
    case FLIGHT_READY: {
        unsigned int recorded = __atomic_load_n(&flight->recorded, __ATOMIC_ACQUIRE);
        unsigned int written = flight->written;
        if (written == recorded) return;
        if (recorded - written > FLIGHT_SLOTS) written = flight->written = recorded - FLIGHT_SLOTS;
        if (!card_free()) break;
        if (FM_CardioCheckMedium(flight_medium) == FM_CARDIO_STALE_MEDIUM) {
            flight_file_present = 0;
            flight_state = FLIGHT_START;        /* another SD card: read its file first */
            break;
        }
        if (!flight_file_present) {
            /* First write: the whole file, with every line recorded so far. */
            blank_file();
            unsigned int i;
            for (i = written; i != recorded; ++i) {
                const volatile struct Focalized_XT20FlightEntry *entry =
                    &flight->entries[i % FLIGHT_SLOTS];
                if (__atomic_load_n(&entry->ready, __ATOMIC_ACQUIRE) != i + 1u) break;
                format_line(flight_file + ((flight->base + i) % FLIGHT_SLOTS) * FLIGHT_LINE,
                            entry, flight->base + i, flight->boot);
            }
            if (i == written) break;
            recorded = i;
            if (FM_Cardio_write(&flight_job, flight_medium, FLIGHT_FOLDER, FLIGHT_NAME, flight_file,
                                 FLIGHT_FILE) == 0) {
                flight_writing = recorded;
                flight_state = FLIGHT_CREATING;
            }
        } else {
            const volatile struct Focalized_XT20FlightEntry *entry =
                &flight->entries[written % FLIGHT_SLOTS];
            if (__atomic_load_n(&entry->ready, __ATOMIC_ACQUIRE) != written + 1u) break;
            format_line(flight_line, entry, flight->base + written, flight->boot);
            if (FM_Cardio_writeAt(&flight_job, flight_medium, FLIGHT_FOLDER, FLIGHT_NAME, flight_line,
                    FLIGHT_LINE, ((flight->base + written) % FLIGHT_SLOTS) * FLIGHT_LINE) == 0) {
                flight_writing = written + 1u;
                flight_state = FLIGHT_WRITING;
            }
        }
        break;
    }
    case FLIGHT_CREATING:
    case FLIGHT_WRITING:
        if (flight_job.state == FM_CARDIO_BUSY) {
            flight_schedule(FLIGHT_POLL_MS);
            return;
        }
        flight->last_status = (unsigned int)flight_job.status;
        if (flight_job.state == FM_CARDIO_DONE) {
            if (flight_state == FLIGHT_CREATING) flight_file_present = 1;
            flight->written = flight_writing;
            flight->failures = 0;
            flight_retries = 0;
        } else if (++flight->failures >= 8u) {
            flight_state = FLIGHT_OFF; /* give up: never retry a failing card forever */
            return;
        }
        flight_state = FLIGHT_READY;
        flight_schedule(1);
        return;
    case FLIGHT_OFF:
        return;
    }
    /* The card or its queue was not free: retry for a while, then wait for
     * the next recorded entry. */
    if (++flight_retries <= FLIGHT_RETRIES)
        flight_schedule(FLIGHT_RETRY_MS);
}

/* UI task. */
void Focalized_xt20FlightRecord(unsigned int event, unsigned int page)
{
    volatile struct Focalized_XT20Flight *flight = &Focalized_xt20Flight;
    flight->magic = 0x464c4f47u;
    unsigned int index = __atomic_fetch_add(&flight_events_seen, 1u, __ATOMIC_ACQ_REL);
    volatile struct Focalized_XT20FlightEntry *entry = &flight->entries[index % FLIGHT_SLOTS];
    __atomic_store_n(&entry->ready, 0u, __ATOMIC_RELEASE);
    entry->ms = (unsigned int)FM_FocalHost_timestampMs();
    entry->event = event;
    entry->mode = (unsigned int)ui_mode << 4 | (ui_mode_pending & 15u);
    entry->menu = menu_open;
    entry->key = menu_node.key;
    entry->row = menu_node.row;
    entry->page = page;
    entry->window = FM_xpp_window_flight_state();
    entry->counts = FM_xpp_window_flight;
    __atomic_store_n(&entry->ready, index + 1u, __ATOMIC_RELEASE);
    /* Raise the published count to this entry without waiting: the writer
     * stops at an earlier entry another task is still filling (its ready
     * word) and takes it on a later run. */
    {
        unsigned int expected = __atomic_load_n(&flight->recorded, __ATOMIC_ACQUIRE);
        while ((int)(index + 1u - expected) > 0 &&
               !__atomic_compare_exchange_n(&flight->recorded, &expected, index + 1u, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        }
    }
    if (event && Focalized_xt20FlightCardWrites) {
        flight_retries = 0;
        flight_schedule(1);
    }
}

static void flight_mode_changed(void)
{
    Focalized_xt20FlightRecord(5, FM_XppFocal_flightPage());
}
FM_ON(FM_CameraStateChanged, flight_mode_changed);

/* LATE: the first late-start function (lib/xpp-settings sorts them by name),
 * after every settings section has started and before the other mods' late
 * starts and BOOT. Written at once, so a start that stops in between shows
 * which side it stopped on: no LATE means the settings starts or a UI-task
 * event before them, LATE without BOOT a later late start. */
static void A_xt20_flight_late(void)
{
    Focalized_xt20FlightRecord(7, 0);
}
XPP_LATE_START(A_xt20_flight_late);
