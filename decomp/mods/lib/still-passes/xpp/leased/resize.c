/* X-Processor Pro capture ownership at the blocking stock resize and encode calls. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "fm_hook.h"
#include "../include/xpp_still.h"
#include "../include/xpp_still_resize.h"

extern volatile unsigned char ui_mode;
extern const volatile unsigned char input_ccd_raw[];
extern const unsigned char record_still_metadata[];
extern const char record_resize_capture_preview_call[], record_capture_jpeg_dispatch_call[];

struct plane_descriptor {
    unsigned int format, source, bytes, pitch_bytes, width_bytes, height, flags;
};

extern unsigned int record_resize_plane_wait(const unsigned char *shot, const struct plane_descriptor *source,
                                               struct plane_descriptor *out, void *work,
                                               unsigned int a4, unsigned int a5, unsigned int a6, unsigned int a7);
extern unsigned int preview_jpeg_encode_wait(const unsigned char *shot, const unsigned char *kind,
                                              const struct plane_descriptor *source, void *out,
                                              unsigned char *status, void *result);

#ifndef XPP_STILL_RESIZE_PRIMARY_GROUP
#define XPP_STILL_RESIZE_PRIMARY_GROUP 0x21u
#endif
/* Capture kinds from XPP_CAPTURE_KIND_NORMAL on that stock develops as an ordinary still. */
#ifndef XPP_STILL_CAPTURE_KINDS
#define XPP_STILL_CAPTURE_KINDS 1u
#endif
#ifndef XPP_STILL_RESIZE_TICKETS
#define XPP_STILL_RESIZE_TICKETS 1u
#endif

enum {
    SHOT_FRAME = 0x2c, SHOT_PRIMARY = 0x70, SHOT_PREVIEW = 0xe0, SHOT_THUMBNAIL = 0x118,
    NORMAL_CAPTURE = XPP_CAPTURE_KIND_NORMAL, RAW_ONLY = 1, RAW_AND_JPEG = 2,
    PRIMARY_REQUEST = 0x54,
};
enum { IDLE, PROCESSING, READY, ENCODING, CLAIMED, TICKET_STEP = 8, PHASE_MASK = TICKET_STEP - 1 };

/* The early pass runs only where stock develops one frame to completion before it accepts the
 * next exposure. A continuous burst or a bracket starts the next exposure while the preceding
 * development is still owed, and a walk there costs the second development entirely (held CL:
 * one JPEG, no second development; emulator, work/opencode/xt20-lut-cl-oc-01/report.md). Those
 * drives keep the later path: the main JPEG is walked at its own begin, after the smaller
 * encodes. The qualifying drive kinds are a body fact (XPP_STILL_EARLY_DRIVES); a body without
 * one keeps the later path for every shot. */
#if defined(XPP_STILL_EARLY_DRIVES)
static int early_drive(const unsigned char *shot)
{
    static const unsigned char drives[] = XPP_STILL_EARLY_DRIVES;
    unsigned int drive = shot[XPP_STILL_CAPTURE_DRIVE_OFFSET];
    for (unsigned int i = 0; i < sizeof drives; ++i)
        if (drives[i] == drive)
            return 1;
    return 0;
}
#else
#define early_drive(shot) 1
#endif

struct resize_ticket {
    const unsigned char *shot;
    unsigned int frame, source, pitch, width, height, taking;
    unsigned int state;
};

/* Stock bracket frames can have live preview and encode calls at the same time.
 * The state contains both a phase and the reservation sequence. A reader may
 * race slot reuse, but only the exact sequence it observed can be transitioned. */
_Static_assert(XPP_STILL_RESIZE_TICKETS > 0, "the resize adapter needs a ticket");
static X70_SHARED struct resize_ticket owner[XPP_STILL_RESIZE_TICKETS];
static X70_SHARED unsigned int reserving, sequence;
X70_SHARED volatile unsigned int FM_XppStill_sharedRuns, FM_XppStill_sharedEncodes;

static unsigned int ticket_state(const struct resize_ticket *ticket)
{
    return __atomic_load_n(&ticket->state, __ATOMIC_ACQUIRE);
}

static unsigned int with_phase(unsigned int state, unsigned int phase)
{
    return (state & ~PHASE_MASK) | phase;
}

static int change_phase(struct resize_ticket *ticket, unsigned int state, unsigned int phase)
{
    return __atomic_compare_exchange_n(&ticket->state, &state, with_phase(state, phase),
                                       0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static int older(unsigned int candidate, unsigned int other)
{
    /* At most a few live sequences, including when the reservation counter wraps. */
    return (int)((candidate & ~PHASE_MASK) - (other & ~PHASE_MASK)) < 0;
}

static int same_shot(const struct resize_ticket *ticket, const unsigned char *shot, unsigned int frame)
{
    return __atomic_load_n(&ticket->shot, __ATOMIC_RELAXED) == shot &&
           __atomic_load_n(&ticket->frame, __ATOMIC_RELAXED) == frame;
}

static int same_plane(const struct resize_ticket *ticket, unsigned int source, unsigned int pitch,
                      unsigned int width, unsigned int height)
{
    return __atomic_load_n(&ticket->source, __ATOMIC_RELAXED) == source &&
           __atomic_load_n(&ticket->pitch, __ATOMIC_RELAXED) == pitch &&
           __atomic_load_n(&ticket->width, __ATOMIC_RELAXED) == width &&
           __atomic_load_n(&ticket->height, __ATOMIC_RELAXED) == height;
}

static struct resize_ticket *reserve_ticket(const unsigned char *shot, unsigned int frame, unsigned int source,
                                            unsigned int pitch, unsigned int width, unsigned int height)
{
    struct resize_ticket *available = 0;
    unsigned int empty = 0;
    /* Only reservations need to exclude each other, so two preview callbacks
     * cannot process the same plane. No waiting or stock calls under this gate. */
    if (!__atomic_compare_exchange_n(&reserving, &empty, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return 0;
    for (unsigned int i = 0; i < XPP_STILL_RESIZE_TICKETS; ++i) {
        struct resize_ticket *ticket = &owner[i];
        unsigned int state = ticket_state(ticket);
        if ((state & PHASE_MASK) == IDLE) {
            if (!available)
                available = ticket;
        } else if (same_shot(ticket, shot, frame) && same_plane(ticket, source, pitch, width, height) &&
                   state == ticket_state(ticket)) {
            available = 0;
            break;
        }
    }
    if (available) {
        __atomic_store_n(&available->shot, shot, __ATOMIC_RELAXED);
        __atomic_store_n(&available->frame, frame, __ATOMIC_RELAXED);
        __atomic_store_n(&available->source, source, __ATOMIC_RELAXED);
        __atomic_store_n(&available->pitch, pitch, __ATOMIC_RELAXED);
        __atomic_store_n(&available->width, width, __ATOMIC_RELAXED);
        __atomic_store_n(&available->height, height, __ATOMIC_RELAXED);
        sequence += TICKET_STEP;
        __atomic_store_n(&available->state, sequence | PROCESSING, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&reserving, 0u, __ATOMIC_RELEASE);
    return available;
}

/* An ordinary still at DYNAMIC RANGE 200 % or 400 % can carry another kind of the same family. */
static int normal_capture(const unsigned char *shot)
{
    return shot[XPP_CAPTURE_KIND_OFFSET] - NORMAL_CAPTURE < XPP_STILL_CAPTURE_KINDS;
}

static int is_full_plane(const struct plane_descriptor *source)
{
#if !defined(XPP_STILL_EARLY_DRIVES)
    if (source->pitch_bytes != source->width_bytes)
        return 0;
#endif
    return source->format == 1 && source->width_bytes && !(source->width_bytes & 3u) &&
           !(source->pitch_bytes & 3u) && source->pitch_bytes >= source->width_bytes &&
           source->pitch_bytes <= XPP_STILL_MAX_PITCH * 2 &&
           source->width_bytes <= XPP_STILL_MAX_WIDTH * 2 &&
           source->height && source->height <= XPP_STILL_MAX_HEIGHT &&
           source->bytes >= source->pitch_bytes * source->height;
}

static int preview_geometry(const struct plane_descriptor *source, const struct plane_descriptor *out)
{
    if (out->format != 0 || out->pitch_bytes != 640 || !out->width_bytes ||
        out->width_bytes > out->pitch_bytes || !out->height || out->height > 240)
        return 0;
#ifdef XPP_STILL_RESIZE_L_3_2_ONLY
    return source->width_bytes == 12000 && source->height == 4000 &&
           out->width_bytes == 640 && out->height == 213;
#else
    (void)source;
    return 1;
#endif
}

/* Run the passes on the developed plane before the first stock resize that reads it. A second
 * resize of the same plane finds its ticket and only derives its picture. */
static void process_primary(const unsigned char *shot, const struct plane_descriptor *source)
{
    if (!XPP_STILL_MODE_ALLOWED(ui_mode) || !normal_capture(shot) ||
        !early_drive(shot) || !is_full_plane(source))
        return;
    const struct plane_descriptor *primary = (const void *)(shot + SHOT_PRIMARY);
    unsigned int frame = *(const volatile unsigned short *)(shot + SHOT_FRAME);
    unsigned int pitch = source->pitch_bytes / 2, width = source->width_bytes / 2;
    unsigned int height = source->height, address = source->source;
    if (!frame || !is_full_plane(primary) || primary->source != address ||
        primary->pitch_bytes != pitch * 2 || primary->width_bytes != width * 2 || primary->height != height)
        return;
    struct resize_ticket *ticket = reserve_ticket(shot, frame, address, pitch, width, height);
    if (!ticket)
        return;
    const unsigned int channel[6] = {pitch, 0, 0, width, height, address};
    unsigned int state = ticket_state(ticket);
    unsigned int taking = FM_XppStill_runResize(channel, shot);
    if (taking) {
        __atomic_store_n(&ticket->taking, taking, __ATOMIC_RELAXED);
        if (taking & ~FM_XPP_STILL_RESIZE_OWNED)
            __atomic_add_fetch(&FM_XppStill_sharedRuns, 1u, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&ticket->state, with_phase(state, taking ? READY : IDLE), __ATOMIC_RELEASE);
}

#ifdef XPP_STILL_SMALL_PREVIEW
#include "small.h"
#endif

unsigned int FM_XppStill_resize(const unsigned char *shot, const struct plane_descriptor *source,
                                struct plane_descriptor *out, void *work,
                                unsigned int a4, unsigned int a5, unsigned int a6, unsigned int a7)
{
    int preview = preview_geometry(source, out);
#ifdef XPP_STILL_RAF_PREVIEW
    int quality = input_ccd_raw[0] != RAW_ONLY;
#else
    int quality = !input_ccd_raw[0];
#endif
    if (preview && quality)
        process_primary(shot, source);
    unsigned int answer = record_resize_plane_wait(shot, source, out, work, a4, a5, a6, a7);
#ifdef XPP_STILL_SMALL_PREVIEW
    if (preview && XPP_STILL_MODE_ALLOWED(ui_mode))
        remember_preview(shot, out);
#endif
    return answer;
}
FM_HOOK_BL_SITE(record_resize_capture_preview_call, FM_XppStill_resize);

#ifdef XPP_STILL_RAF_PREVIEW
extern const char record_resize_raf_preview_call[];

/* With RAW+JPEG stock derives the RAF's preview first, from the plane the main JPEG uses, on the
 * same task. RAW alone has no main JPEG and keeps stock's preview. */
unsigned int FM_XppStill_resizeRaf(const unsigned char *shot, const struct plane_descriptor *source,
                                   struct plane_descriptor *out, void *work,
                                   unsigned int a4, unsigned int a5, unsigned int a6, unsigned int a7)
{
    if (input_ccd_raw[0] == RAW_AND_JPEG)
        process_primary(shot, source);
    return record_resize_plane_wait(shot, source, out, work, a4, a5, a6, a7);
}
FM_HOOK_BL_SITE(record_resize_raf_preview_call, FM_XppStill_resizeRaf);
#endif

unsigned int FM_XppStill_encode(const unsigned char *shot, const unsigned char *kind,
                                const struct plane_descriptor *source, void *out,
                                unsigned char *status, void *result)
{
#ifdef XPP_STILL_SMALL_PREVIEW
    if (kind[0] == 1 && kind[1] == 1 && source == (const void *)(shot + SHOT_THUMBNAIL) &&
        XPP_STILL_MODE_ALLOWED(ui_mode)) {
        __atomic_store_n(&small_shot, shot, __ATOMIC_RELEASE);
        unsigned int answer = preview_jpeg_encode_wait(shot, kind, source, out, status, result);
        __atomic_store_n(&small_shot, (const unsigned char *)0, __ATOMIC_RELEASE);
        return answer;
    }
#endif
    if (XPP_STILL_MODE_ALLOWED(ui_mode) && kind[0] == 0 && kind[1] <= 1 && !*(const unsigned int *)(kind + 4) &&
        source == (const void *)(shot + SHOT_PRIMARY) && is_full_plane(source)) {
        unsigned int frame = *(const volatile unsigned short *)(shot + SHOT_FRAME);
        for (unsigned int attempt = 0; attempt < XPP_STILL_RESIZE_TICKETS; ++attempt) {
            struct resize_ticket *match = 0;
            unsigned int chosen = 0;
            for (unsigned int i = 0; i < XPP_STILL_RESIZE_TICKETS; ++i) {
                struct resize_ticket *ticket = &owner[i];
                unsigned int state = ticket_state(ticket);
                if ((state & PHASE_MASK) == READY && same_shot(ticket, shot, frame) &&
                    same_plane(ticket, source->source, source->pitch_bytes / 2,
                               source->width_bytes / 2, source->height) &&
                    (!match || older(state, chosen))) {
                    match = ticket;
                    chosen = state;
                }
            }
            if (!match || frame != *(const volatile unsigned short *)(shot + SHOT_FRAME))
                break;
            if (change_phase(match, chosen, ENCODING)) {
                /* The stock call waits for completion before returning. No
                 * publication may recycle this slot while the encode owns it. */
                unsigned int answer = preview_jpeg_encode_wait(shot, kind, source, out, status, result);
                __atomic_store_n(&match->state, with_phase(chosen, IDLE), __ATOMIC_RELEASE);
                return answer;
            }
        }
    }
    return preview_jpeg_encode_wait(shot, kind, source, out, status, result);
}
FM_HOOK_BL_SITE_AFTER(record_capture_jpeg_dispatch_load, record_capture_jpeg_dispatch_call, FM_XppStill_encode);

unsigned int FM_XppStill_takeResize(const unsigned char *request)
{
    if (request != record_still_metadata + PRIMARY_REQUEST || request[0xc] != 1 || request[0xd8] != 4)
        return 0;
    const unsigned int *channel = (const void *)(request + 0xa0);
    if (channel[1] || channel[2])
        return 0;
    for (unsigned int attempt = 0; attempt < XPP_STILL_RESIZE_TICKETS; ++attempt) {
        struct resize_ticket *match = 0;
        unsigned int chosen = 0, taking = 0;
        for (unsigned int i = 0; i < XPP_STILL_RESIZE_TICKETS; ++i) {
            struct resize_ticket *ticket = &owner[i];
            unsigned int state = ticket_state(ticket), phase = state & PHASE_MASK;
            if ((phase == ENCODING || phase == CLAIMED) && same_plane(ticket, channel[5], channel[0], channel[3], channel[4]) &&
                (!match || older(state, chosen))) {
                match = ticket;
                chosen = state;
                taking = __atomic_load_n(&ticket->taking, __ATOMIC_RELAXED);
            }
        }
        if (!match)
            return 0;
        if ((chosen & PHASE_MASK) == CLAIMED) {
            /* A repeat begin for this synchronous encode must not run the
             * effects again or rebind a pass's first-submit hook. */
            if (ticket_state(match) == chosen)
                return FM_XPP_STILL_RESIZE_OWNED;
        } else if (change_phase(match, chosen, CLAIMED)) {
            if (taking & ~FM_XPP_STILL_RESIZE_OWNED)
                __atomic_add_fetch(&FM_XppStill_sharedEncodes, 1u, __ATOMIC_RELAXED);
            return taking;
        }
    }
    return 0;
}

void FM_XppStill_newPlane(unsigned int record, unsigned int unused1, unsigned int unused2, unsigned int unused3)
{
    const unsigned char *entry = (const void *)record;
    (void)unused1;
    (void)unused2;
    (void)unused3;
    if (!XPP_STILL_MODE_ALLOWED(ui_mode) || entry[2] != XPP_STILL_RESIZE_PRIMARY_GROUP || entry[3] != 0)
        return;
    unsigned int source = *(const unsigned int *)(entry + 0xc);
#if XPP_STILL_RESIZE_TICKETS == 1
    unsigned int frame = *(const unsigned short *)entry;
#endif
    /* The new primary reclaims that source buffer even when its frame ID
     * changes. A different source may still belong to another live frame. */
    for (unsigned int i = 0; i < XPP_STILL_RESIZE_TICKETS; ++i) {
        struct resize_ticket *ticket = &owner[i];
        unsigned int state = ticket_state(ticket);
        if ((state & PHASE_MASK) != READY)
            continue;
        int reused = __atomic_load_n(&ticket->source, __ATOMIC_RELAXED) == source;
#if XPP_STILL_RESIZE_TICKETS == 1
        reused = reused || __atomic_load_n(&ticket->frame, __ATOMIC_RELAXED) == frame;
#endif
        if (reused)
            (void)change_phase(ticket, state, IDLE);
    }
}
FM_HOOK_ENTRY_ARGS_OBSERVER(record_publish_object_record, FM_XppStill_newPlane, FM_STOCK_WORD(record_publish_object_record));
