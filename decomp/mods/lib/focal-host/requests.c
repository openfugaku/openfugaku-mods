/* Requests for frames, coalesced into one posted step, the stacks the step
 * and keys run on, and what each frame got as far as. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "include/fm_focal_host_limits.h"
#include "step_post.h"
#include "fm_elapsed.h"
#include <string.h>

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

/* The lowest bytes of each stack: a run that wrote them went past the stack's
 * end, into whatever the platform placed below it. */
#define STACK_CANARY_BYTES 32u
#define STACK_CANARY 0xa5u

/* Code reads it through the FM_FocalHost_*Mark queries; the symbol stays
 * global because tools read it by name. */
FM_FOCAL_SHARED volatile struct FM_FocalHostStatus FM_FocalHostStatus = {.requested = 1};
/* Every change but motion: a page whose screen reads stock directly (Q) lays
 * out again only when its content may have changed. */
volatile unsigned int FM_FocalHost__contentRevision;
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost__pending;
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost_animationRunning;
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost_animationStepping;
FM_FOCAL_SHARED volatile unsigned int FM_FocalHost__animationWaits, FM_FocalHost__animationWakeMs;
/* The step and the key filter run on the host's task, so on EXR II both stack
 * slices stay on CPU0, including IRQ context save and restore (stock's
 * dispatch_channel_interface_ids assigns the UI task to it;
 * test_cache_ownership.py pins the table bytes). No peer core or GPU consumes
 * stack contents: the provider reserves whole cache lines once and the
 * returned cached pointer is used exclusively. Publication flags and queues
 * keep their shared placement. */
static FM_FOCAL_SHARED unsigned char *host_stack, *input_stack;
static volatile unsigned int host_stack_active;

/* From a step to the next one it asked for: a tick. */
#define STEP_GAP_MS 10u

static void step(void);
static FM_FOCAL_SHARED struct FM_FocalStepPost step_post;
/* What a request posts to the host's task: null until something attached. */
static FM_FOCAL_SHARED void (*posted_step)(void);
/* The step's first error, latched where it happened: the step applies it. */
static FM_FOCAL_SHARED volatile int step_error;

/* ---- Buffers ---------------------------------------------------------------- */

void *FM_FocalHost__reserve(enum FM_FocalBuffer buffer, unsigned int bytes, unsigned int alignment)
{
    if (FM_FocalHost__faults && FM_FocalHost__faults->allocation &&
        FM_FocalHost__faults->allocation(buffer, bytes))
        return 0;
    return FM_FocalHostProvider_reserve(buffer, bytes, alignment);
}

unsigned int FM_FocalHost__bufferBytes(enum FM_FocalBuffer buffer)
{
    switch (buffer) {
    case FM_FOCAL_BUFFER_TOOLKIT: return FM_FocalEngine_toolkitBytes();
    case FM_FOCAL_BUFFER_LAYOUT: return FM_FocalEngine_layoutBytes();
    case FM_FOCAL_BUFFER_HOST_STACKS:
        return FM_FOCAL_HOST_STACK_BYTES + FM_FOCAL_INPUT_STACK_BYTES;
    default: return FM_FocalFrames_bytes(buffer);
    }
}

void *FM_FocalHost_allocate(unsigned int bytes)
{
    if (FM_FocalHost__faults && FM_FocalHost__faults->allocation &&
        FM_FocalHost__faults->allocation(FM_FOCAL_BUFFER_UI_ALLOCATOR, bytes)) return 0;
    return FM_FocalHostProvider_allocate(bytes);
}

void FM_FocalHost_free(void *block)
{
    if (block) FM_FocalHostProvider_free(block);
}

/* ---- Stacks ------------------------------------------------------------------ */

int FM_FocalHost__stacksCreate(void)
{
    const unsigned int bytes = FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_HOST_STACKS);
    host_stack = FM_FocalHost__reserve(FM_FOCAL_BUFFER_HOST_STACKS, bytes, 8);
    if (!host_stack) return FM_FOCAL_ERROR_STACK_ALLOC;
    input_stack = host_stack + FM_FOCAL_HOST_STACK_BYTES;
    memset(host_stack, 0x5a, bytes);
    memset(host_stack, STACK_CANARY, STACK_CANARY_BYTES);
    memset(input_stack, STACK_CANARY, STACK_CANARY_BYTES);
    posted_step = step;
    return 0;
}

/* A run that wrote `stack`'s canary went past its end, over memory that is
 * not the stack's (in the EXR II arena, the layout part's memo store and
 * props). The host fails at the next step and gives the display to stock
 * rather than lay out from what it overwrote. The canary is set again, so a
 * later overflow is caught too. */
static void check_stack(unsigned char *stack, const char *text)
{
    const uint32_t *words = (const uint32_t *)stack;
    const uint32_t canary = STACK_CANARY * 0x01010101u;
    unsigned int i;
    for (i = 0; i < STACK_CANARY_BYTES / 4u && words[i] == canary; ++i) {}
    if (i == STACK_CANARY_BYTES / 4u) return;
    memset(stack, STACK_CANARY, STACK_CANARY_BYTES);
    FM_FocalHost__latchStepError(FM_FOCAL_ERROR_STACK_OVERFLOW, text, 0);
    FM_FocalHost_schedule();
}

int FM_FocalHost__onHostStack(void) { return host_stack_active != 0; }

void FM_FocalHost__runOnHostStack(void (*function)(void *))
{
    host_stack_active = 1;
    FM_FocalHostProvider_runOnStack(host_stack + FM_FOCAL_HOST_STACK_BYTES, function, 0);
    host_stack_active = 0;
    check_stack(host_stack, "Focal host stack overflow");
}

void FM_FocalHost__runOnInputStack(void (*function)(void *), void *context)
{
    FM_FocalHostProvider_runOnStack(input_stack + FM_FOCAL_INPUT_STACK_BYTES, function, context);
    check_stack(input_stack, "Focal input stack overflow");
}

/* ---- The posted step ---------------------------------------------------------- */

/* Any task. Kits read the failure at once; the next step fails the host,
 * which gives the display to stock. */
void FM_FocalHost__latchStepError(int error, const char *text, unsigned int waited_ms)
{
    if (!__sync_bool_compare_and_swap(&step_error, 0, error)) return;
    FM_FocalDisplay__failed(error);
    /* Bits 0..15: ms waited (saturating); 16..31: owner generation. */
    FM_FocalHostProvider_text(text, (waited_ms > 0xffffu ? 0xffffu : waited_ms) |
                                        FM_FocalDisplay_generation() << 16);
}

int FM_FocalHost__stepError(void) { return READ(step_error); }
void FM_FocalHost__stepErrorClear(void) { WRITE(step_error, 0); }

void FM_FocalHost_schedule(void)
{
    const unsigned int now = FM_FocalHost_timestampMs();
    unsigned int waited_ms, ticket;
    int result = 0;
    /* A lost step fails when its deadline passes, with or without a page. */
    if (FM_FocalStepPost_overdue(&step_post, now, &waited_ms))
        FM_FocalHost__latchStepError(FM_FOCAL_ERROR_STEP_NOT_RUN, "Focal step not run", waited_ms);
    if (!FM_FocalHost__scene.attached || !posted_step) return;
    WRITE(FM_FocalHost__pending, 1);
    ticket = FM_FocalStepPost_request(&step_post);
    if (!ticket) return;
    /* Before the post: the step can run to its end first, and set this timer
     * for the one after it. It ends past the deadline of a prompt post. */
    (void)FM_FocalHostProvider_stepDeadline(FM_FOCAL_STEP_RUN_MS + STEP_GAP_MS, FM_FocalHost_schedule);
    if (FM_FocalHost__faults && FM_FocalHost__faults->queue)
        result = FM_FocalHost__faults->queue(1u, 0u) ? -1 : 0;
    if (!result) result = FM_FocalHostProvider_post(posted_step);
    if (!result) {
        /* The deadline runs from a clock read after the post. */
        FM_FocalStepPost_posted(&step_post, ticket, FM_FocalHost_timestampMs());
        return;
    }
    FM_FocalStepPost_unposted(&step_post);
    FM_FocalHost__latchStepError(FM_FOCAL_ERROR_STEP_POST, "Focal step post refused", 0);
}

static void step(void)
{
    const struct FM_FocalPage *page;
    FM_FocalStepPost_start(&step_post);
    __sync_lock_test_and_set(&FM_FocalHost__pending, 0);
    FM_FocalHost__runOnHostStack(FM_FocalEngine_step);
    FM_FocalStepPost_finish(&step_post);
    /* Until a released display's layer has left the panel, a step a tick. */
    if (FM_FocalHost__leavingPanel()) WRITE(FM_FocalHost__pending, 1);
    if (!READ(FM_FocalHost__pending)) return;
    /* Work requested during the step runs after a tick: back-to-back steps
     * keep the UI task busy and starve lower-priority tasks on its core
     * (X-E2S emulator: live view exposure falls to 1/4000 until they stop). A
     * provider that times its steps asks again itself; the request stays set. */
    page = FM_FocalHost__scene.page;
    if (page && page->root->paced && page->root->paced()) return;
    /* The step's own timer posts it, so the host's task takes stock's keys
     * meanwhile: asleep here, it took a full press up to 17 ms late. A post
     * from elsewhere sets the timer back to its deadline. */
    if (FM_FocalHostProvider_stepDeadline(STEP_GAP_MS, FM_FocalHost_schedule)) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
    }
}

int FM_FocalHost_animationWaitMs(void)
{
    if (!READ(FM_FocalHost__animationWaits)) return -1;
    return (int)FM_Elapsed_remaining(FM_FocalHost_timestampMs(), READ(FM_FocalHost__animationWakeMs));
}

/* ponytail: the platform's one delayed wake; a later rearm replaces it and any
 * step checks the deadline. A wake per caller if one is lost. */
int FM_FocalHost_wakeAfter(unsigned int ms)
{
    return FM_FocalHostProvider_wakeAfter(ms, FM_FocalHost_schedule) ? -1 : 0;
}

int FM_FocalHost_post(void (*work)(void)) { return FM_FocalHostProvider_post(work); }
int FM_FocalHost_postAssetJob(void (*job)(void)) { return FM_FocalHostProvider_postGlyphJob(job); }

/* ---- Revisions ----------------------------------------------------------------- */

/* Any task: a plain increment lost one of two changes counted at once, and
 * the frame that showed it. */
void FM_FocalHost__countChange(void)
{
    (void)__sync_fetch_and_add(&FM_FocalHostStatus.requested, 1u);
}

void FM_FocalHost__countContent(void)
{
    (void)__sync_fetch_and_add(&FM_FocalHost__contentRevision, 1u);
}

void FM_FocalHost_changed(void)
{
    FM_FocalHost__countContent();
    FM_FocalHost__countChange();
    FM_FocalHost_schedule();
}

void FM_FocalHost_redraw(void)
{
    FM_FocalHost__countContent();
    FM_FocalHost__countChange();
    FM_FocalEngine_forgetDrawn();
    FM_FocalHost_schedule();
}

void FM_FocalHost_inputApplied(void)
{
    FM_FocalHost__countChange();
    WRITE(FM_FocalHostStatus.last_input, FM_FocalHostStatus.requested);
    FM_FocalHost_schedule();
}

unsigned int FM_FocalHost_contentRevision(void) { return FM_FocalHost__contentRevision; }

FM_FocalMark FM_FocalHost_requestedMark(void) { return FM_FocalHostStatus.requested; }
FM_FocalMark FM_FocalHost_laidOutMark(void) { return FM_FocalHostStatus.laid_out; }
FM_FocalMark FM_FocalHost_inputMark(void) { return FM_FocalHostStatus.last_input; }

int FM_FocalHost_presentedSince(FM_FocalMark mark)
{
    return (int)(FM_FocalHostStatus.presented - mark) >= 0;
}

int FM_FocalHost_presentedAfter(FM_FocalMark mark)
{
    return (int)(FM_FocalHostStatus.presented - mark) > 0;
}

int FM_FocalHost_inputSince(FM_FocalMark mark) { return FM_FocalHostStatus.last_input != mark; }

int FM_FocalHost_layoutCurrent(void)
{
    return FM_FocalHostStatus.laid_out == FM_FocalHostStatus.requested;
}

unsigned int FM_FocalHost_drawnRevision(void) { return FM_FocalFrames_drawn(); }
