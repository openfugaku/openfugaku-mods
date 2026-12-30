/* The key filter: who took each held key, and its repeats and release. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "held_keys.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

FM_FOCAL_SHARED unsigned int FM_FocalHost_inputDeclinedCount;

/* A full table left an event stock's: counted and logged, never silent. */
static void input_declined(unsigned int value)
{
    ++FM_FocalHost_inputDeclinedCount;
    FM_FocalHostProvider_text("FocalUI input declined", value);
}

/* Presses the host took whose release has not arrived, by key code. The
 * body's ordinary controls are all below HOST_HELD_KEYS and take one bit
 * each; the X-Processor Pro's notification codes (AE-L 0x2023, AF-L 0x2024,
 * the rear dial's push 0x201f, Delete 0x203c, the drive dial's 0x50xx) are
 * above it and go into a sparse table instead, so the map keeps its 128 bytes
 * of shared RAM rather than covering the whole notification range. */
#define HOST_HELD_KEYS 1024u
FM_FOCAL_SHARED static volatile unsigned int filter_held[HOST_HELD_KEYS / 32u];
FM_FOCAL_SHARED static volatile struct FM_FocalHeldKeys filter_held_sparse;

static int key_held(unsigned int key)
{
    if (key >= HOST_HELD_KEYS)
        return FM_FocalHeldKeys_test(&filter_held_sparse, key);
    return (READ(filter_held[key >> 5]) & (1u << (key & 31))) != 0;
}

/* 0 when the sparse table is full and the press is not recorded. */
static int key_set(unsigned int key)
{
    if (key >= HOST_HELD_KEYS)
        return FM_FocalHeldKeys_set(&filter_held_sparse, key);
    WRITE(filter_held[key >> 5], READ(filter_held[key >> 5]) | (1u << (key & 31)));
    return 1;
}

static void key_clear(unsigned int key)
{
    if (key >= HOST_HELD_KEYS) FM_FocalHeldKeys_clear(&filter_held_sparse, key);
    else WRITE(filter_held[key >> 5], READ(filter_held[key >> 5]) & ~(1u << (key & 31)));
}

int FM_FocalHost_keysHeld(void)
{
    for (unsigned int word = 0; word < HOST_HELD_KEYS / 32u; ++word)
        if (READ(filter_held[word])) return 1;
    return FM_FocalHeldKeys_any(&filter_held_sparse);
}

/* ---- Owners -------------------------------------------------------------------- */

/* The provider or overlay that took each held key, only where several share
 * the host. The oldest record goes when all are taken (more keys held at once
 * than a hand can hold, or codes whose release never came): the open page is
 * then given the key's later phases. */
#define KEY_OWNERS 16u
static struct { unsigned int key; unsigned char owner; } key_owners[KEY_OWNERS];
static unsigned int next_owner;

unsigned int FM_FocalHost__keyOwner(unsigned int key)
{
    unsigned int index;
    for (index = 0; index < KEY_OWNERS; ++index)
        if (key_owners[index].owner && key_owners[index].key == key) return key_owners[index].owner;
    return FM_FOCAL_OWNER_NONE;
}

void FM_FocalHost__ownKey(unsigned int key, unsigned int owner)
{
    unsigned int index, at = next_owner % KEY_OWNERS;
    for (index = 0; index < KEY_OWNERS; ++index)
        if (key_owners[index].owner && key_owners[index].key == key) break;
    if (index < KEY_OWNERS) at = index;
    else if (owner) {
        for (index = 0; index < KEY_OWNERS && key_owners[index].owner; ++index) {}
        if (index < KEY_OWNERS) at = index;
        else ++next_owner;
    } else return;
    key_owners[at].key = key;
    key_owners[at].owner = (unsigned char)owner;
}

/* ---- Dispatch --------------------------------------------------------------------- */

struct key_call { unsigned int key, phase; int taken, result; };

static void key_call(void *context)
{
    struct key_call *call = context;
    call->result = FM_FocalHost__key(call->key, call->phase, call->taken);
}

static int dispatch(unsigned int key, unsigned int phase, int taken)
{
    struct key_call call = {key, phase, taken, 0};
    FM_FocalEngine_keyArrives();
    /* Providers handle keys before an on-demand toolkit exists and after a
     * failed open has retired it. */
    FM_FocalEngine_within(key_call, &call);
    /* A stock mode key can leave no later shooting frame to retire an
     * on-demand page's storage. After its callback releases the tree, attempt
     * retirement before the key returns to stock; a busy renderer resource is
     * retried. */
    if (FM_FocalHost__onDemand()) FM_FocalEngine_retireClosed();
    return call.result;
}

/* A press a provider takes is held from before its delivery, so the provider
 * sees it down while its handler runs; its repeats and release are the
 * provider's too, and the release clears stock's held-key flag, as stock never
 * saw the press. */
int FM_FocalHost__filter(unsigned int key, unsigned int argument, unsigned int phase)
{
    const int pressed = FM_FocalHost__pressed(phase);
    int taken;
    (void)argument;
    if (!FM_FocalHost__scene.attached) return 0;
    if (!FM_FocalHost__toolkit && !FM_FocalHost_failed() && !FM_FocalHost__onDemand()) {
        int result = FM_FocalEngine_create();
        if (result) {
            if (result < 0) FM_FocalHost_fail(result);
            return 0;
        }
    }
    /* The end: only what was taken is still followed to its release. */
    if (FM_FocalHost_tearingDown() && !key_held(key)) return 0;
    if (key_held(key) && !pressed) {
        const int released = FM_FocalHost__released(phase);
        if (released) {
            key_clear(key);
            FM_FocalHostProvider_keyReleased(key);
        }
        (void)dispatch(key, phase, 1);
        if (released) FM_FocalHost__ownKey(key, FM_FOCAL_OWNER_NONE);
        FM_FocalHost_schedule();
        return 1;
    }
    /* A one-shot notification can inherit the last key's press phase.
     * Deliver it without waiting for a release that will never come. */
    if (pressed && !FM_FocalHost__oneShot(key) && !key_set(key)) {
        input_declined(key);
        return 0;
    }
    taken = dispatch(key, phase, 0);
    if (!taken && pressed) key_clear(key);
    if (taken && FM_FocalHost__released(phase)) FM_FocalHostProvider_keyReleased(key);
    return taken;
}

struct result_call { unsigned int key, phase; int consumed; };
static void result_call(void *context)
{
    const struct result_call *call = context;
    FM_FocalHost__keyResult(call->key, call->phase, call->consumed);
}

void FM_FocalHost__filterResult(unsigned int key, unsigned int operation, unsigned int phase,
                                int consumed)
{
    struct result_call call = {key, phase, consumed};
    (void)operation;
    if (FM_FocalHost__scene.attached && (FM_FocalHost__toolkit || FM_FocalHost__onDemand()))
        FM_FocalEngine_within(result_call, &call);
}

int FM_FocalHost_injectKey(unsigned int code) { return FM_FocalHostProvider_injectKey(code); }
