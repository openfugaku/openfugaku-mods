/* The scaled canvas on four cores (lanes.h). One block a photo, a lease of one slot of the camera's image pool
 * (lib/memory), holds the lanes' work memory and the threads' stacks; the caller, whose own stack is small, only waits.
 * A lane writes its rows back to memory itself, so that the encoder's copy does not rest on which core walks its cache
 * later.
 *
 * The drawing goes over the picture it reads, so a photo that has lost a thread cannot be started again. When a thread
 * does not finish in time the crew is ended, by force if need be, and the caller does what is left on its own, a few rows
 * a call as without the lanes; every later photo is left to the caller alone. Only when a thread does not leave its
 * core, or was ended while it held the list of jobs, is the photo stopped half drawn, as one whose picture the camera
 * takes back. */
#include "lanes.h"
#include "fm_caches.h"
#include "fm_frame_crew.h"
#include "fm_memory.h"
#include "x70_timer_clock.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

enum {
    PARTS = 2,                  /* calls a photo takes: the chain rests, and looks at the picture's mapping, in between */
    STACK_BYTES = 8192,
    WAIT_TICKS = 600,           /* 6 s for a part that takes a fraction of one; too short a wait only costs time */
    ALONE_JOBS = 4,             /* a call, when the caller finishes a photo: 16 rows */
};
_Static_assert((int)FM_MATTE_LANES == (int)FM_FRAME_CREW_MEMBERS, "a lane per member");

/* For a debugger or a test, since power-on. */
struct lanes_state {
    unsigned int photos;        /* drawn by the lanes */
    unsigned int refused;       /* left to the caller for want of a block or a thread */
    unsigned int stuck;         /* a thread that did not finish or could not be removed: the lanes are off */
    unsigned int milliseconds;  /* the last photo's, from its first call to its last, chain rests included */
    unsigned int slept;         /* ticks the last photo's threads gave away to camera threads */
    unsigned int repaired;      /* photos that lost a thread and were finished by the caller */
    unsigned int rests;         /* ticks that threads slept while they waited for another one */
} FM_PictureShape_lanesState __attribute__((used));

/* One photo at a time: the chain runs on one task. */
static struct FM_FrameCrew crew;
static struct {
    struct FM_FrameCrewRows rows;
    struct FM_MemoryBlock block;
    struct FM_MatteLanes *lanes;
    unsigned int since, part;   /* jobs a call */
    bool threads, alone;        /* the crew is to be ended; the caller finishes the photo */
} photo;
static const char *const names[FM_FRAME_CREW_MEMBERS] = {"canvas_l0", "canvas_l1", "canvas_l2", "canvas_l3"};

static void write_back(void)
{
    (void)FM_Caches_transfer(photo.block.address, photo.block.bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

/* Part of one of the picture's rows, whose ends are not on cache lines. */
static void write_back_row(void *row, unsigned int bytes)
{
    (void)FM_Caches_transferEnclosing(row, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

static void rest(void)
{
    __atomic_fetch_add(&FM_PictureShape_lanesState.rests, 1, __ATOMIC_RELAXED);
    FM_FrameCrew_rest();
}

/* After it no thread writes into the picture or the block any more. False when one is left: it keeps the block for good. */
static bool end_threads(void)
{
    if (!photo.threads || FM_FrameCrew_end(&crew)) {
        photo.threads = false;
        return true;
    }
    ++FM_PictureShape_lanesState.stuck;
    photo.threads = false;
    photo.block.address = NULL;
    photo.lanes = NULL;
    return false;
}

void FM_PictureShape_lanesClose(void)
{
    if (!photo.block.address || !end_threads())
        return;
    photo.lanes = NULL;
    write_back();                       /* nothing of ours stays in a cache over a block stock will use */
    FM_Memory_release(photo.block);
    photo.block.address = NULL;
}

static unsigned int lanes_bytes(const struct FM_crop_layout *layout)
{
    return (FM_MatteLanes_bytes(layout) + FM_MATTE_LANES_ALIGN - 1u) & ~(FM_MATTE_LANES_ALIGN - 1u);
}

bool FM_PictureShape_lanesOpen(const struct FM_crop_layout *layout)
{
    struct FM_FrameCrewPlan plan = {.stack_bytes = STACK_BYTES, .members = FM_FRAME_CREW_MEMBERS, .own_core = 1, .names = names,
                                    .wait_ticks = WAIT_TICKS};
    unsigned int bytes = lanes_bytes(layout), members;
    if (!bytes || FM_PictureShape_lanesState.stuck || photo.block.address)
        return false;
    photo.block = FM_Memory_reserveLease(bytes + FM_FRAME_CREW_MEMBERS * STACK_BYTES, FM_MATTE_LANES_ALIGN, FM_MEMORY_OTHER_CORE);
    if (!photo.block.address) {
        ++FM_PictureShape_lanesState.refused;
        return false;
    }
    write_back();                       /* lines left by the block's earlier users */
    plan.stacks = (unsigned char *)photo.block.address + bytes;
    photo.alone = false;
    photo.threads = true;
    members = FM_FrameCrew_begin(&crew, &plan);
    if (members < FM_FRAME_CREW_MEMBERS) {
        ++FM_PictureShape_lanesState.refused;
        FM_PictureShape_lanesClose();
        return false;
    }
    FM_FrameCrew_rows(&photo.rows, &crew, members);
    return true;
}

enum lanes_step FM_PictureShape_lanesDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma)
{
    if (!photo.block.address)
        return LANES_FAILED;
    if (!photo.lanes) {
        photo.since = FM_TimerClock_milliseconds();
        photo.lanes = FM_MatteLanes_open(pixels, pitch, layout, luma, photo.block.address, lanes_bytes(layout), write_back_row,
                                         rest);
        if (!photo.lanes)
            return LANES_FAILED;
        photo.part = (FM_MatteLanes_left(photo.lanes) + PARTS - 1) / PARTS;
    }
    if (photo.alone) {
        if (!FM_MatteLanes_alone(photo.lanes, ALONE_JOBS))
            return LANES_FAILED;
    } else if (!FM_MatteLanes_run(photo.lanes, &photo.rows.crew, photo.part)) {
        ++FM_PictureShape_lanesState.stuck;
        if (!end_threads() || !FM_MatteLanes_recover(photo.lanes))
            return LANES_FAILED;
        photo.alone = true;
        return LANES_MORE;
    }
    if (FM_MatteLanes_left(photo.lanes))
        return LANES_MORE;
    if (photo.alone)
        ++FM_PictureShape_lanesState.repaired;
    else
        ++FM_PictureShape_lanesState.photos;
    FM_PictureShape_lanesState.milliseconds = FM_TimerClock_milliseconds() - photo.since;
    FM_PictureShape_lanesState.slept = 0;
    for (unsigned int k = 0; k < FM_FRAME_CREW_MEMBERS; ++k)
        FM_PictureShape_lanesState.slept += photo.rows.slept[k];
    return LANES_DONE;
}
