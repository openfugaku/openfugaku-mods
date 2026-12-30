#include <string.h>

#include "fm_osd_capture.h"
#include "fm_focal_host.h"
#include "x70mod.h"

/* A lock-free double buffer. The client reads one slot; stock writes the
 * other, which is also where the newest frame waits until the client takes
 * it. Stock rewrites a waiting frame in place under WRITING, which keeps the
 * client from taking it meanwhile; the client then keeps its own frame and
 * takes the rewritten one on the change that follows. Neither side ever
 * waits, and stock never writes the slot the client reads, whose frame and
 * pixels stay unchanged until its next acquire. */
#define SLOTS 2u
#define INDEX 1u
#define FRESH 2u
#define WRITING 4u
#define INITIAL_ITEMS 64u

struct FM_OSDCaptureSlot {
    struct FM_OSDCaptureFrame *frame;
    unsigned int capacity;
    unsigned int *pixels;
    unsigned int pixel_capacity;
};

X70_SHARED struct FM_OSDCaptureSlot FM_osdCaptureSlots[SLOTS];
/* The newest slot's index, with FRESH until the client takes it and WRITING
 * while stock rewrites it. Without FRESH the client reads that slot. */
X70_SHARED volatile unsigned int FM_osdCaptureLatest;
/* Stock display updates the adapter has seen while held, published or not. */
X70_SHARED volatile unsigned int FM_osdCaptureUpdates;
X70_SHARED const struct FM_OSDCaptureClient *volatile FM_osdCaptureClient;
static X70_SHARED volatile unsigned int writing;
/* Stock's task: the slot this update writes (SLOTS before it picks one) and
 * the last published one. */
static unsigned int write_slot = SLOTS, published_slot, generation;
/* The client's task: the slot it reads. */
static unsigned int read_slot;
static const struct FM_OSDCaptureFrame *read_frame;

static unsigned int frame_bytes(unsigned int items)
{
    return sizeof(struct FM_OSDCaptureFrame) + items * sizeof(struct FM_OSDItem);
}

static void free_slots(void)
{
    unsigned int i;

    for (i = 0; i < SLOTS; ++i) {
        FM_FocalHost_free(FM_osdCaptureSlots[i].frame);
        FM_FocalHost_free(FM_osdCaptureSlots[i].pixels);
        FM_osdCaptureSlots[i] = (struct FM_OSDCaptureSlot){0, 0, 0, 0};
    }
}

int FM_OSDCapture_claim(const struct FM_OSDCaptureClient *client)
{
    unsigned int i;

    if (!client) return 0;
    if (FM_osdCaptureClient) return 1;
    for (i = 0; i < SLOTS; ++i) {
        struct FM_OSDCaptureFrame *frame = FM_FocalHost_allocate(frame_bytes(INITIAL_ITEMS));
        if (!frame) {
            free_slots();
            return 0;
        }
        memset(frame, 0, frame_bytes(INITIAL_ITEMS));
        FM_osdCaptureSlots[i] = (struct FM_OSDCaptureSlot){frame, INITIAL_ITEMS, 0, 0};
    }
    /* The client reads slot 1, an empty frame, until stock publishes. */
    published_slot = read_slot = 1;
    write_slot = SLOTS;
    read_frame = 0;
    FM_osdCaptureLatest = 1;
    __sync_synchronize();
    FM_osdCaptureClient = client;
    return 1;
}

void FM_OSDCapture_release(void)
{
    if (!__sync_lock_test_and_set(&FM_osdCaptureClient, 0)) return;
    __sync_synchronize();
    while (__sync_val_compare_and_swap(&writing, 0, 0) != 0)
        FM_FocalHost_wait(1);
    read_frame = 0;
    free_slots();
}

const struct FM_OSDCaptureFrame *FM_OSDCapture_acquire(void)
{
    const unsigned int latest = FM_osdCaptureLatest;

    if (!FM_osdCaptureClient) return read_frame = 0;
    /* A frame stock is rewriting stays stock's: the client keeps its own. */
    if ((latest & (FRESH | WRITING)) == FRESH &&
        __sync_bool_compare_and_swap(&FM_osdCaptureLatest, latest, latest & INDEX))
        read_slot = latest & INDEX;
    return read_frame = FM_osdCaptureSlots[read_slot].frame;
}

const struct FM_OSDCaptureFrame *FM_OSDCapture_frame(void)
{
    return read_frame;
}

const struct FM_OSDCaptureClient *FM_OSDCapture_begin(void)
{
    const struct FM_OSDCaptureClient *client;

    __sync_fetch_and_add(&writing, 1);
    client = FM_osdCaptureClient;
    if (!client) {
        __sync_sub_and_fetch(&writing, 1);
        return 0;
    }
    ++FM_osdCaptureUpdates;
    return client;
}

void FM_OSDCapture_end(void)
{
    /* An update that stopped before publishing gives back a waiting frame
     * it took to rewrite, as a fallback: stock draws it. */
    if (write_slot != SLOTS) {
        if (FM_osdCaptureLatest & WRITING) {
            struct FM_OSDCaptureFrame *frame = FM_osdCaptureSlots[write_slot].frame;
            frame->fallback = 1;
            frame->generation = ++generation;
            published_slot = write_slot;
            __sync_synchronize();
            __sync_fetch_and_and(&FM_osdCaptureLatest, ~WRITING);
        }
        write_slot = SLOTS;
    }
    __sync_sub_and_fetch(&writing, 1);
}

/* The slot this update writes: the waiting frame, taken back under WRITING,
 * or else the one the client does not read. Without FRESH only stock changes
 * the word, so the client keeps reading the slot it names. */
static unsigned int pick_slot(void)
{
    for (;;) {
        const unsigned int latest = FM_osdCaptureLatest;
        if (!(latest & FRESH)) return (latest & INDEX) ^ 1u;
        if (__sync_bool_compare_and_swap(&FM_osdCaptureLatest, latest, latest | WRITING))
            return latest & INDEX;
    }
}

struct FM_OSDCaptureFrame *FM_OSDCapture_writeFrame(unsigned int count)
{
    struct FM_OSDCaptureSlot *slot;
    struct FM_OSDCaptureFrame *frame, *old;
    unsigned int capacity;

    if (write_slot == SLOTS) write_slot = pick_slot();
    slot = &FM_osdCaptureSlots[write_slot];
    old = slot->frame;
    if (count <= slot->capacity) {
        frame = old;
    } else {
        capacity = (count + INITIAL_ITEMS - 1u) / INITIAL_ITEMS * INITIAL_ITEMS;
        frame = FM_FocalHost_allocate(frame_bytes(capacity));
        if (!frame) return 0;
        frame->generation = 0;
        /* The slot never names a freed frame. */
        slot->frame = frame;
        slot->capacity = capacity;
        FM_FocalHost_free(old);
    }
    frame->pixels = slot->pixels;
    frame->pixel_words = 0;
    return frame;
}

unsigned int *FM_OSDCapture_writePixels(unsigned int words)
{
    struct FM_OSDCaptureSlot *slot = &FM_osdCaptureSlots[write_slot];

    if (words > slot->pixel_capacity) {
        unsigned int *pixels;
        if (words > 0x3fffffffu) return 0;
        pixels = FM_FocalHost_allocate(words * sizeof *pixels);
        if (!pixels) return 0;
        FM_FocalHost_free(slot->pixels);
        slot->pixels = pixels;
        slot->pixel_capacity = words;
    }
    slot->frame->pixels = slot->pixels;
    slot->frame->pixel_words = words;
    return slot->pixels;
}

/* Every item and cross is written whole, so the comparison sees no padding. */
static int same_content(const struct FM_OSDCaptureFrame *left,
                        const struct FM_OSDCaptureFrame *right)
{
    return left->count == right->count && left->fallback == right->fallback &&
           left->width == right->width && left->height == right->height &&
           left->cross_count == right->cross_count &&
           left->text_count == right->text_count &&
           memcmp(left->crosses, right->crosses,
                  right->cross_count * sizeof right->crosses[0]) == 0 &&
           memcmp(left->texts, right->texts, right->text_count * sizeof right->texts[0]) == 0 &&
           memcmp(left->items, right->items, right->count * sizeof right->items[0]) == 0 &&
           left->pixel_words == right->pixel_words &&
           (!right->pixel_words ||
            memcmp(left->pixels, right->pixels, right->pixel_words * sizeof right->pixels[0]) == 0);
}

int FM_OSDCapture_publish(void)
{
    struct FM_OSDCaptureFrame *frame = FM_osdCaptureSlots[write_slot].frame;
    const unsigned int other = write_slot ^ 1u;
    int changed = 0;

    /* The other slot is the client's: nobody writes it, so it can be
     * compared here. A frame the same as the client's leaves it reading
     * its own. */
    if (same_content(frame, FM_osdCaptureSlots[other].frame)) {
        published_slot = other;
        __sync_synchronize();
        (void)__sync_lock_test_and_set(&FM_osdCaptureLatest, other);
    } else {
        frame->generation = ++generation;
        published_slot = write_slot;
        __sync_synchronize();
        (void)__sync_lock_test_and_set(&FM_osdCaptureLatest, write_slot | FRESH);
        changed = 1;
    }
    write_slot = SLOTS;
    return changed;
}

const struct FM_OSDCaptureFrame *FM_OSDCapture_newest(void)
{
    return FM_osdCaptureSlots[published_slot].frame;
}
