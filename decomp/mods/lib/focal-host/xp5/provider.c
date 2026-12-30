/* The Focal host on X-Processor 5, over the mod services of that generation;
 * it names no stock address.
 *
 * Storage: the page's own zeroed memory (FM_FocalPage.storage), whose size the
 * mod chooses, managed here (storage.h). lib/memory's provider on this
 * generation is a small block that is never given back, and the host releases
 * what a closed page held.
 *
 * The frame step runs on stock's UI task (FM_Tasks_onUi), the task that
 * delivers keys, on the host's own stack (see runOnStack below).
 *
 * The display: this generation has no layer of the host's own. Showing,
 * hiding and closing are the frames provider's (fm_focal_host_frame.h). */
#include "target/fm_focal_host_compile.h"
#include "../include/target/fm_focal_host_provider.h"
#include "include/fm_focal_host_storage.h"
#include "storage.h"
#include "fm_critical_sections.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_tasks.h"
#include "x70_lifetime.h"
#include "x70_timer_clock.h"

enum { TICK_MILLISECONDS = 10 };

/* Read by checks and emulator runs: what the platform half did. */
struct FM_FocalHostXp5State {
    struct FM_FocalHostXp5StorageUse storage;
    /* The storage in use at the first and at the latest time the display
     * was taken, and how often it was: equal numbers after many shows mean
     * that closing a page gives back all it took. */
    struct { uint32_t used, blocks; } first_show, last_show;
    uint32_t shows, hides, closes;
    /* Frame steps posted to the UI task and refused by it. */
    uint32_t posts, post_refused;
    /* Calls the tasks provider could not move to the runtime's stack. */
    uint32_t own_stack_calls;
    /* The latest text the runtime recorded, its value, and how many. */
    const char *text;
    uint32_t text_value, texts;
};
struct FM_FocalHostXp5State FM_FocalHostXp5_state;

static struct FM_FocalHostXp5Storage storage;
static FM_CriticalLock storage_lock;
/* The host's stacks, while reserved. */
static void *stacks;
static unsigned int stacks_bytes;

/* ---- Storage ------------------------------------------------------------ */

static void note_storage(void)
{
    FM_FocalHostXp5_state.storage = storage.use;
}

/* The first page's memory serves every page: they share one toolkit. */
int FM_FocalHostProvider_admit(const struct FM_FocalPage *page)
{
    if (storage.arena) return 0;
    if (!page->storage || !page->storage_bytes ||
        FM_FocalHostXp5Storage_create(&storage, page->storage, page->storage_bytes))
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    note_storage();
    return 0;
}

static void *take(unsigned int bytes, unsigned int alignment)
{
    const FM_CriticalToken token = FM_Critical_lock(&storage_lock);
    void *block = FM_FocalHostXp5Storage_take(&storage, bytes, alignment);
    note_storage();
    FM_Critical_unlock(&storage_lock, token);
    return block;
}

static void give(void *block)
{
    const FM_CriticalToken token = FM_Critical_lock(&storage_lock);
    (void)FM_FocalHostXp5Storage_give(&storage, block);
    note_storage();
    FM_Critical_unlock(&storage_lock, token);
}

void FM_FocalHost_storageUse(struct FM_FocalHostStorageUse *out)
{
    /* The copy the last take or give left: no lock, the three words are
     * read one by one and a diagnostic page may see them a block apart. */
    out->bytes = FM_FocalHostXp5_state.storage.bytes;
    out->used = FM_FocalHostXp5_state.storage.used;
    out->peak = FM_FocalHostXp5_state.storage.peak;
}

void *FM_FocalHostProvider_reserve(enum FM_FocalBuffer buffer, unsigned int bytes,
                                    unsigned int alignment)
{
    void *block = take(bytes, alignment);
    if (buffer == FM_FOCAL_BUFFER_HOST_STACKS && block) {
        stacks = block;
        stacks_bytes = bytes;
    }
    return block;
}

void FM_FocalHostProvider_release(void *block)
{
    if (block && block == stacks)
        stacks = 0;
    if (block)
        give(block);
}

void FM_FocalHostProvider_maintain(void) {}

void *FM_FocalHostProvider_allocate(unsigned int bytes) { return take(bytes, 16); }

void FM_FocalHostProvider_free(void *block)
{
    if (block)
        give(block);
}

/* The runtime's stacks are one reserved block, and a call names only the
 * top of the stack it wants: the block is what the task may run on. This
 * generation's kernel checks at every task switch that a task's stack
 * pointer lies inside the stack it knows for the task, so the switch goes
 * through FM_Tasks_onStack, which tells the kernel. A provider that cannot
 * leaves the call on the caller's stack. */
struct stack_call {
    void *top;
    void (*function)(void *);
    void *context;
};

void FM_FocalHostProvider_runOnStack(void *stack_top, void (*function)(void *), void *context)
{
    const uintptr_t top = (uintptr_t)stack_top & ~(uintptr_t)15u;
    const uintptr_t base = ((uintptr_t)stacks + 15u) & ~(uintptr_t)15u;
    const struct FM_TaskStack stack = {(void *)base, (uint32_t)(top - base)};
    if (stacks && top > base && top <= (uintptr_t)stacks + stacks_bytes &&
        FM_Tasks_onStack(&stack, function, context))
        return;
    ++FM_FocalHostXp5_state.own_stack_calls;
    function(context);
}

/* ---- Tasks and time ----------------------------------------------------- */

static void run_post(void *callback) { ((void (*)(void))(uintptr_t)callback)(); }

/* 1u << FM_FOCAL_CAPABILITY_GPU_LAYER is missing: frames go into stock's
 * display (the graphics unit is the frames provider's presenter). */
uint32_t FM_FocalHostProvider_capabilities(void) { return 1u << FM_FOCAL_CAPABILITY_RECLAIM; }

int FM_FocalHostProvider_post(void (*callback)(void))
{
    if (!FM_Tasks_onUi(run_post, (void *)(uintptr_t)callback)) {
        ++FM_FocalHostXp5_state.post_refused;
        return 1;
    }
    ++FM_FocalHostXp5_state.posts;
    return 0;
}

/* No delayed wake is wired on this generation (as on X-Processor Pro):
 * deadlines are noticed at the next UI message or frame step. */
int FM_FocalHostProvider_postGlyphJob(void (*job)(void)) { return FM_FocalHostProvider_post(job); }
int FM_FocalHostProvider_stopping(void) { return x70_lifetime_stopping(); }

int FM_FocalHostProvider_wakeAfter(unsigned int ms, void (*wake)(void))
{
    (void)ms;
    (void)wake;
    return -1;
}

int FM_FocalHostProvider_stepDeadline(unsigned int ms, void (*check)(void))
{
    (void)ms;
    (void)check;
    return -1;
}
int FM_FocalHostProvider_layoutStops(void) { return 0; }

/* The kernel's tick count in milliseconds: ten to a tick. */
unsigned int FM_FocalHost_timestampMs(void) { return FM_TimerClock_milliseconds(); }

/* Called on the UI task between frame steps: the running task sleeps. */
void FM_FocalHost_wait(unsigned int ticks)
{
    struct FM_TaskRunning running;
    if (ticks && FM_Tasks_current(&running))
        (void)FM_Tasks_park(running.task, ticks * TICK_MILLISECONDS);
}

/* ---- Display lifecycle -------------------------------------------------- */

int FM_FocalHostProvider_show(struct FM_GLDisplay *display)
{
    struct FM_FocalHostXp5State *state = &FM_FocalHostXp5_state;
    const int result = FM_FocalFrames_show();
    (void)display;
    if (result < 0)
        return result;
    state->last_show.used = state->storage.used;
    state->last_show.blocks = state->storage.blocks;
    if (!state->shows)
        state->first_show = state->last_show;
    ++state->shows;
    return result;
}

void FM_FocalHostProvider_hide(struct FM_GLDisplay *display)
{
    (void)display;
    ++FM_FocalHostXp5_state.hides;
    FM_FocalFrames_hide();
}

void FM_FocalHostProvider_close(struct FM_GLDisplay *display)
{
    (void)display;
    ++FM_FocalHostXp5_state.closes;
    FM_FocalFrames_close();
}

void FM_FocalHostProvider_hidden(void) {}
void FM_FocalHostProvider_firstFrame(void) {}

/* ---- Keys --------------------------------------------------------------- */

int FM_FocalHostProvider_filter(int (*filter)(unsigned int, unsigned int, unsigned int))
{
    return FM_Input_keyFilterRegister(filter) ? FM_FOCAL_ERROR_KEY_FILTER_REGISTER : 0;
}

int FM_FocalHostProvider_filterResult(void (*observer)(unsigned int, unsigned int, unsigned int,
                                                        int))
{
    return FM_Input_keyFilterResultRegister(observer) ? FM_FOCAL_ERROR_KEY_RESULT_REGISTER
                                                      : 0;
}

/* lib/input keeps every phase of a taken press from stock, so stock holds
 * nothing for the key and there is no flag to clear. */
void FM_FocalHostProvider_keyReleased(unsigned int key) { (void)key; }

int FM_FocalHostProvider_injectKey(unsigned int code)
{
    const enum FM_InputKey role = FM_Input_keyRole(code);
    return role == FM_InputKey_NONE ? -1 : FM_Input_keyToStock(role);
}

/* No overlay host is qualified on this generation. */
int FM_FocalHostProvider_shooting(void) { return 0; }
int FM_FocalHostProvider_outputRecorded(void) { return 0; }

/* ---- Teardown and log --------------------------------------------------- */

/* The host's stop goes into lifetime's registry, as on XPP. Nothing on
 * this generation unloads an image, but the X-E5 SD card loader takes one
 * back when stock's page tables near it and asks it first
 * (x70mod_rollback_ready, lib/lifetime/xe5-112): the stop closes an open
 * page and releases the display before the hook words go back. */
int FM_FocalHostProvider_hold(int (*stop)(void *), void *context)
{
    return x70_lifetime_hold(stop, context) > 0 ? 1 : -1;
}

void FM_FocalHostProvider_text(const char *text, unsigned int value)
{
    struct FM_FocalHostXp5State *state = &FM_FocalHostXp5_state;
    state->text = text;
    state->text_value = value;
    ++state->texts;
}

/* ---- Stock observation -------------------------------------------------- */

/* Stock's frames reach the runtime from the frames provider, which is the
 * one subscriber of stock's display update on this generation and calls
 * FM_FocalHost_stockFrame; no observer of stock's setting applications is
 * located. */
int FM_FocalHostProvider_observe(void) { return 0; }
/* No per-pass cache on this platform. */
void FM_FocalHostProvider_layoutScope(int open) { (void)open; }

/* The runtime's glyphs do not come from stock's font on this generation, so
 * text is ready whatever stock's language is; the language itself is not
 * located, and every one reads as 1. */
unsigned int FM_FocalHost_language(void) { return 1; }
int FM_FocalHost_fontReady(void) { return 1; }

/* Stock's operation sound has no located call on this generation: a
 * navigation key the toolkit took is silent. */
void FM_FocalHost_inputSound(void) {}

/* Pictures go into the display stock is drawing, whichever output shows
 * it: there is no output the surface does not fit, so the display owner
 * always reads LCD here (the frames provider follows the rear screen and
 * the viewfinder itself). No output facts are packed. */
enum FM_FocalDisplayOwner FM_FocalHostProvider_output(enum FM_FocalDisplayReason *reason,
                                                     uint32_t *facts)
{
    (void)reason;
    *facts = 0;
    return FM_FOCAL_DISPLAY_LCD;
}
