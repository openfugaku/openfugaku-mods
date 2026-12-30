/* A pass rests between strips on every walk over the picture, not only on the first.
 *
 * The chain runs on a stock task and rests in the provider's checkpoint, which also stops the run when the plane went
 * away during the rest. Reading rows for the first time checks; a pass whose settle has read the whole picture draws
 * over rows that are already read, and used to draw all of them in one stretch. The same pass without a settle is the
 * reference: it draws on the first read. */
#include <assert.h>
#include <string.h>

#include "xpp_still_picture.h"

enum { WIDTH = 8, STRIDE = 2 * WIDTH, STRIPS = 10, STRIP_ROWS = 4, HEIGHT = STRIPS * STRIP_ROWS - 1 };

static uint8_t pixels[HEIGHT * STRIDE];
static unsigned checkpoints, stop_at, strips, last_strip_checkpoint, cleanups, held;
static FM_StillOutcome outcome;

static bool checkpoint(void *context)
{
    (void)context;
    return ++checkpoints != stop_at;
}

static void *acquire(void *context, FM_StillXppMemory kind, size_t bytes, size_t alignment)
{
    static uint64_t scratch[8];
    (void)context;
    (void)alignment;
    assert(kind == FM_STILL_XPP_SCRATCH && bytes <= sizeof scratch && !held);
    held = 1;
    return scratch;
}

static void release(void *context, FM_StillXppMemory kind, void *storage, FM_StillOutcome result)
{
    (void)context;
    (void)kind;
    (void)storage;
    (void)result;
    assert(held);
    held = 0;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    (void)shot;
    return true;
}

static FM_StillSettle read_all(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    assert(view->rect.height == HEIGHT);
    return FM_STILL_APPLY;
}

static void draw(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    assert(view->rect.height <= STRIP_ROWS && view->rect.y == strips * STRIP_ROWS);
    assert(checkpoints > last_strip_checkpoint);        /* a rest since the strip before */
    last_strip_checkpoint = checkpoints;
    ++strips;
    memset(view->pixels, 1, view->rect.height * view->stride);
}

static void cleanup(void *self, void *state, FM_StillOutcome result)
{
    (void)self;
    (void)state;
    assert(!held);
    ++cleanups;
    outcome = result;
}

static FM_StillResult run(bool settles, unsigned stop)
{
    static const FM_StillXppOps operations = {.acquire = acquire, .release = release, .checkpoint = checkpoint};
    static const FM_StillScratchSpec scratch = {.bytes = 16, .alignment = 8, .last = {FM_STILL_CHANGE, 0}};
    static const FM_StillStage stage = {.kind = FM_STILL_ROW_LOCAL, .run.rows = draw};
    const FM_StillPass pass = {
        .scratch = &scratch, .scratch_count = 1, .stages = &stage, .stage_count = 1,
        .active = active, .settle = settles ? read_all : NULL, .cleanup = cleanup,
    };
    FM_StillEntry entry = {.pass = &pass, .owner = 1, .order = 1};
    FM_StillXppPicture picture = {
        .ops = &operations, .pixels = pixels, .stride = STRIDE, .width = WIDTH, .height = HEIGHT,
        .strip_rows = STRIP_ROWS, .native_packing = {0, 1, 2, 3},
    };
    FM_StillChain chain = {
        .provider = &FM_StillXppProvider, .self = &picture, .entries = &entry, .capacity = 1, .count = 1, .sealed = true,
    };
    const FM_StillShot shot = {.picture_id = 1, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG};
    const FM_StillDescription description = {
        .width = WIDTH, .height = HEIGHT, .saved = {0, 0, WIDTH, HEIGHT}, .saved_scale_q12 = 4096,
        .kept = {0, 0, WIDTH, HEIGHT},
    };
    FM_StillReceipt receipt = {0};
    memset(pixels, 0, sizeof pixels);
    checkpoints = strips = last_strip_checkpoint = cleanups = 0;
    stop_at = stop;
    FM_StillResult result = FM_StillXppOffer(&chain, &receipt, &shot, &description);
    assert(cleanups <= 1 && !held);
    for (unsigned y = 0; y < HEIGHT; ++y)
        assert(pixels[y * STRIDE] == (y < strips * STRIP_ROWS));
    return result;
}

int main(void)
{
    for (int settles = 0; settles < 2; ++settles) {
        assert(run(settles, 0) == FM_STILL_APPLIED && outcome == FM_STILL_COMPLETED && strips == STRIPS);
        unsigned all = checkpoints, stops_while_drawing = 0;
        /* The plane goes away in each rest in turn: the run stops there, cleans up once and draws no further strip. */
        for (unsigned stop = 1; stop <= all; ++stop) {
            assert(run(settles, stop) == FM_STILL_WITHHELD && checkpoints == stop && strips < STRIPS);
            assert(!cleanups || outcome == FM_STILL_STOPPED);
            stops_while_drawing += strips > 0;
        }
        assert(stops_while_drawing >= STRIPS - 1);
    }
    return 0;
}
