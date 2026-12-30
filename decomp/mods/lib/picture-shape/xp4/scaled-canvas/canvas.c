/* The canvas around an unscaled photo (canvas.h), on the X-T4 2.12.
 *
 * The memory: a run of neighboring slots of the camera's image pool 0x53, taken with the call stock's own large pictures use
 * (0x0219afcc) and given back with its partner (0x0219a194). A record of that pool has a photo's number, the pool and a kind for its
 * name; ours have a number no photo gets and a kind no photo uses. "No other bank" and "do not wait" are asked for, and kinds from
 * 0x40 on are served from the bank's far end, so a photo's own buffers lie where they lie without MATTE. The answer is looked at
 * all the same: memory bank 0, whole slots, not the slot playback draws in, not the one with Focal's frame buffers.
 *
 * One way through, whatever happens to the photo; every step is one exchange of `step`, so one caller only can give it back:
 *   FREE -> TAKING -> WAITING (the header is written) -> TAKEN (its picture is there) -> SENT (the encoder reads it) -> GIVING -> FREE
 * Given back:
 *   after the encoder's last try of the photo, canvas or not. Stock repeats an encode that came out too large, from the same
 *     request, up to ten times; the handler of an encode's end is asked whether it started another one;
 *   when a new header names the photo's memory, or the photo cannot be drawn (capture.c);
 *   in front of a change of stock's memory layout (movie, panorama, RAW CONVERSION), which must find no record: a photo whose
 *     picture never came. One that is in work has buffers of stock's own in the same list;
 *   by stock, which clears the whole list when playback is left. So it is asked for the record before each use, and giving
 *     back what it does not know does nothing.
 * Never given back: when the resize engine could not be stopped, for it might still write (KEPT, until power-off). */
#include "canvas.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "../../include/fm_picture_canvas.h"
#include "resz.h"
#include "xpp_osd_layout.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

enum {
    POOL = 0x53, KIND = 0x7A, ONLY_THIS_BANK = 4, SLOT = 6 << 20,
    BANK0 = 0x2023A000, BANK0_END = 0x3BE3A000,
    PLAYBACK = 0x21A3A000,              /* the slot in which playback has its frame buffers without a record */
    FOCAL = 0x3763A000,                 /* the slot of lib/xpp-osd-publish's window */
    CANVASES = 2, LINE = 64,
};
#define NUMBER(k) ((int16_t)(-0x4D01 - (int)(k)))

/* As stock keeps a slot: the bank, where, how much, and the picture in it. */
struct entry { uint32_t bank, address, bytes, pitch, width, height, kind; };
struct name { int16_t number, spare[3]; uint8_t bank, unused[3]; };

#ifdef FM_SCALED_CANVAS_HOST_TEST
int POOL_take(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes, uint32_t at_once, uint32_t banks, struct entry *picture);
void POOL_find(struct name *name, uint32_t pool, uint32_t kind, struct entry *out);
void POOL_give(struct name *name, uint32_t pool, uint32_t kind, uint32_t bytes);
extern uint8_t pool_layout;
#define POOL_LAYOUT pool_layout
void stock_encode_ended(uint8_t *event);
#define PIXELS(address) ((uint8_t *)(uintptr_t)(address))
#else
#include "xt4-212/canvas_stock.h"
#endif

enum step { FREE, TAKING, WAITING, TAKEN, SENT, GIVING, KEPT };
enum refusal { REFUSED_NOT, REFUSED_SIZE, REFUSED_LAYOUT, REFUSED_TWO_OUT, REFUSED_MEMORY, REFUSED_PLACE, REFUSED_HOOK };

static struct {
    uint32_t step, number, plane;       /* the photo's own picture, by which its encode is known if it goes without the canvas */
    struct canvas canvas;
    uint32_t tries, sent_at;
} lent[CANVASES];

/* For a debugger, in words, since power-on. taken = given + lost + out, and `out` is 0 when no photo is in work. */
volatile struct FM_PictureShape_canvasState {
    uint32_t out;               /*  0: canvases that are out now, a kept one too */
    uint32_t taken, given;      /*  1,  2 */
    uint32_t photos;            /*  3: encoded from a canvas */
    uint32_t refused, why;      /*  4,  5: photos shrunk for want of a canvas, and the last reason (enum refusal) */
    uint32_t dropped;           /*  6: canvases that were given back unused */
    uint32_t lost;              /*  7: stock had cleared its list */
    uint32_t kept;              /*  8: never given back, see above */
    uint32_t address, bytes;    /*  9, 10: the last canvas */
    uint32_t width, height, pitch;      /* 11, 12, 13; the pitch in bytes */
    uint32_t tries;             /* 14: encodes of the last photo from a canvas; it stays 0 while the first one runs */
    uint32_t jpeg_bytes, jpeg_limit;    /* 15, 16: of its last try */
    uint32_t jpeg_status;       /* 17: 0 fine, 2 too large for the limit or an error */
    uint32_t encode_us;         /* 18: all its tries */
    uint32_t step;              /* 19: where the last canvas is: enum step */
    uint32_t unsent;            /* 20: drawn, but a check in front of the encoder failed */
    uint32_t jpeg_too_large;    /* 21: of its last try: with more bytes stock encodes again; jpeg_limit is the encoder's own */
} FM_PictureShape_canvasState __attribute__((used));
#define state FM_PictureShape_canvasState

static bool move(unsigned int k, uint32_t from, uint32_t to)
{
    if (!__sync_bool_compare_and_swap(&lent[k].step, from, to))
        return false;
    state.step = to;
    return true;
}

static void count(volatile uint32_t *counter, int by)
{
    __atomic_fetch_add(counter, by, __ATOMIC_RELAXED);
}

static struct name name_of(unsigned int k)
{
    return (struct name){.number = NUMBER(k)};
}

static bool ours(unsigned int k)
{
    struct name name = name_of(k);
    struct entry now = {0};
    POOL_find(&name, POOL, KIND, &now);
    return !(now.bank & 0xFF) && now.address && PIXELS(now.address) == lent[k].canvas.pixels && now.bytes == lent[k].canvas.bytes;
}

/* From a step in which nobody else can: TAKING, or the GIVING that one caller of move() got. */
static void give(unsigned int k)
{
    struct name name = name_of(k);
    if (ours(k))
        count(&state.given, 1);
    else
        count(&state.lost, 1);
    POOL_give(&name, POOL, KIND, lent[k].canvas.bytes);
    lent[k].number = 0;
    count(&state.out, -1);
    (void)move(k, GIVING, FREE);
}

static bool overlaps(const struct entry *e, uint32_t slot)
{
    return e->address < slot + SLOT && slot < e->address + e->bytes;
}

static bool good(const struct entry *e, uint32_t bytes)
{
    return !(e->bank & 0xFF) && e->bytes == bytes && e->address >= BANK0 && e->address < BANK0_END &&
           bytes <= BANK0_END - e->address && !((e->address - BANK0) % SLOT) && !overlaps(e, PLAYBACK) && !overlaps(e, FOCAL) &&
           FM_StillMemoryWritable(PIXELS(e->address), bytes);
}

static uint32_t refuse(uint32_t why)
{
    count(&state.refused, 1);
    state.why = why;
    return 0;
}

/* Stock's table of handlers lies in an overlay; loaded again it would have stock's handler, and nothing would give a canvas back.
 * (The build puts a stub's address there, not the function's own.) */
#ifdef FM_SCALED_CANVAS_HOST_TEST
extern bool hook_there;
#define HOOK_THERE hook_there
#else
#define HOOK_THERE (*(const volatile uint32_t *)ENCODE_ENDED != STOCK_ENCODE_ENDED)
#endif

uint32_t FM_PictureShape_canvasTake(uint32_t plane, uint32_t width, uint32_t height)
{
    static uint32_t numbers;
    const uint32_t pitch = (2 * width + LINE - 1) / LINE * LINE, bytes = pitch * height;
    unsigned int k = 0;
    if (!width || !height || width > FM_PICTURE_CANVAS_AROUND_WIDTH || height > FM_PICTURE_CANVAS_AROUND_HEIGHT || (width & 15) || (height & 7))
        return refuse(REFUSED_SIZE);
    if (POOL_LAYOUT != 0)
        return refuse(REFUSED_LAYOUT);
    if (!HOOK_THERE)
        return refuse(REFUSED_HOOK);
    /* A photo that never got its picture, and whose record stock has cleared since. */
    for (unsigned int i = 0; i < CANVASES; ++i)
        if (__atomic_load_n(&lent[i].step, __ATOMIC_ACQUIRE) == WAITING && !ours(i) && move(i, WAITING, GIVING))
            give(i);
    while (k < CANVASES && !__sync_bool_compare_and_swap(&lent[k].step, FREE, TAKING))
        ++k;
    if (k == CANVASES)
        return refuse(REFUSED_TWO_OUT);
    struct name name = name_of(k);
    struct entry picture = {.bytes = bytes, .pitch = pitch, .width = width, .height = height}, got = {0};
    if (POOL_take(&name, POOL, KIND, bytes, 1, ONLY_THIS_BANK, &picture) != 1) {
        (void)move(k, TAKING, FREE);
        return refuse(REFUSED_MEMORY);
    }
    POOL_find(&name, POOL, KIND, &got);
    if (!good(&got, bytes)) {
        POOL_give(&name, POOL, KIND, bytes);
        (void)move(k, TAKING, FREE);
        return refuse(REFUSED_PLACE);
    }
    uint32_t number = __atomic_add_fetch(&numbers, 1, __ATOMIC_RELAXED);
    if (!number)
        number = __atomic_add_fetch(&numbers, 1, __ATOMIC_RELAXED);
    lent[k].plane = plane;
    lent[k].tries = 0;
    lent[k].canvas = (struct canvas){PIXELS(got.address), pitch, bytes, width, height};
    lent[k].number = number;
    state.address = got.address;
    state.bytes = bytes;
    state.width = width;
    state.height = height;
    state.pitch = pitch;
    count(&state.taken, 1);
    count(&state.out, 1);
    (void)move(k, TAKING, WAITING);
    return number;
}

static unsigned int find(uint32_t number)
{
    unsigned int k = 0;
    while (number && k < CANVASES && lent[k].number != number)
        ++k;
    return number ? k : CANVASES;
}

bool FM_PictureShape_canvasBegin(uint32_t number)
{
    const unsigned int k = find(number);
    return k < CANVASES && move(k, WAITING, TAKEN) && ours(k);
}

bool FM_PictureShape_canvasGet(uint32_t number, struct canvas *out)
{
    const unsigned int k = find(number);
    if (k == CANVASES || lent[k].step != TAKEN || !ours(k))
        return false;
    *out = lent[k].canvas;
    return true;
}

static void hold(unsigned int k)
{
    count(&state.kept, 1);
    lent[k].number = 0;
}

void FM_PictureShape_canvasForget(uint32_t number)
{
    const unsigned int k = find(number);
    if (k < CANVASES && move(k, WAITING, GIVING)) {
        count(&state.dropped, 1);
        give(k);
    }
}

void FM_PictureShape_canvasDrop(uint32_t number, bool keep)
{
    const unsigned int k = find(number);
    if (k == CANVASES)
        return;
    if (keep) {
        if (move(k, TAKEN, KEPT))
            hold(k);
    } else if (move(k, TAKEN, GIVING)) {
        count(&state.dropped, 1);
        give(k);
    }
}

/* The encoder's start spins for ever on an address that is not a multiple of 16, and leaves a wrong pitch or place out without
 * a word. */
bool FM_PictureShape_canvasSend(uint32_t number, const FM_StillSource *source, bool keep)
{
    struct canvas c;
    const unsigned int k = find(number);
    if (!FM_PictureShape_canvasGet(number, &c))
        return false;
    const uint32_t address = RESZ_address(c.pixels);
    if ((address & 15) || (c.pitch & 15) || (c.width & 15) || (c.height & 7) || !c.width || !c.height || 2 * c.width > c.pitch ||
        c.pitch / 2 > 0xFFFF || c.height > c.bytes / c.pitch || address < BANK0 || address >= BANK0_END ||
        c.bytes > BANK0_END - address || source->plane.address != lent[k].plane) {
        count(&state.unsent, 1);
        return false;
    }
    lent[k].sent_at = RESZ_microseconds();
    state.tries = state.jpeg_bytes = state.jpeg_limit = state.jpeg_too_large = state.jpeg_status = state.encode_us = 0;
    if (!move(k, TAKEN, SENT))
        return false;
    if (!FM_StillSourceReplace(source, &(FM_StillPlaneWindow){address, c.pitch, {0, 0, c.width, c.height}})) {
        (void)move(k, SENT, TAKEN);     /* the encode has not begun: nobody else has seen it */
        count(&state.unsent, 1);
        return false;
    }
    if (keep)
        hold(k);                /* its encode's end leaves it out */
    return true;
}

/* ---- The end of an encode ---- */

enum { EVENT_STATE = 7, EVENT_BUSY = 1 };
enum { REQUEST_SOURCE = 0xB8, REQUEST_LIMIT = 0xC8, REQUEST_TOO_LARGE = 0xCC, REQUEST_BYTES = 0xD0, REQUEST_STATUS = 0xD4 };

/* In place of stock's handler in its table, on the task that also starts the encodes. The handler reads the result and either
 * starts the next try, from the same request, or tells the photo's own steps that the file is there. */
__attribute__((used)) void FM_PictureShape_encodeEnded(uint8_t *event)
{
    const uint8_t *owner = 0, *request = 0;
    uint32_t source = 0, bytes = 0, limit = 0, too_large = 0, status = 0;
    if (event)
        __builtin_memcpy(&owner, event + 0x14, sizeof owner);
    if (owner)
        __builtin_memcpy(&request, owner + 0x20, sizeof request);
    if (request) {
        __builtin_memcpy(&source, request + REQUEST_SOURCE, 4);
        __builtin_memcpy(&bytes, request + REQUEST_BYTES, 4);
        __builtin_memcpy(&limit, request + REQUEST_LIMIT, 4);
        __builtin_memcpy(&too_large, request + REQUEST_TOO_LARGE, 4);
        status = request[REQUEST_STATUS];
    }
    stock_encode_ended(event);          /* the request is somebody else's after the last try */
    if (!source)
        return;
    const bool again = event[EVENT_STATE] == EVENT_BUSY;
    for (unsigned int k = 0; k < CANVASES; ++k) {
        const uint32_t step = __atomic_load_n(&lent[k].step, __ATOMIC_ACQUIRE);
        if (step == SENT && RESZ_address(lent[k].canvas.pixels) == source) {
            state.tries = ++lent[k].tries;
            state.jpeg_bytes = bytes;
            state.jpeg_limit = limit;
            state.jpeg_too_large = too_large;
            state.jpeg_status = status;
            state.encode_us = RESZ_microseconds() - lent[k].sent_at;
            if (again)
                return;
            count(&state.photos, 1);
            if (!lent[k].number)
                (void)move(k, SENT, KEPT);
            else if (move(k, SENT, GIVING))
                give(k);
            return;
        }
        /* The photo went without it, as when the still passes did not take its picture (TAKEN) or never saw it: they do not run
         * outside the shooting screen (WAITING). */
        if ((step == TAKEN || step == WAITING) && lent[k].plane == source && !again) {
            const uint32_t number = lent[k].number;
            FM_PictureShape_canvasDrop(number, false);
            FM_PictureShape_canvasForget(number);
            return;
        }
    }
}
#ifndef FM_SCALED_CANVAS_HOST_TEST
FM_HOOK_WORD(ENCODE_ENDED, &FM_PictureShape_encodeEnded, STOCK_ENCODE_ENDED, FM_PHASE_OVERLAYS);
#endif

/* Stock's list of lent picture memory has to be empty at a change of its layout. */
static void layout_changes(const struct FM_XppOSDLayoutChanging *changing)
{
    (void)changing;
    for (unsigned int k = 0; k < CANVASES; ++k)
        if (move(k, WAITING, GIVING)) {
            count(&state.dropped, 1);
            give(k);
        }
}
FM_ON(FM_XppOSDLayoutChanging, layout_changes);
