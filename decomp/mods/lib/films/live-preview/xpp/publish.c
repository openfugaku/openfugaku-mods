/* Policies operate on an owned copy during the native live publication.
 * The stock shadow and the still publisher always retain stock inputs.
 * Target bindings own firmware addresses; shared policy code owns arbitration. */
#if XPP_PREPARED_LUT && XPP_THUMB_MODS
/* The opt-in card shares the resident code region with the preview worker. */
#pragma GCC target("thumb", "general-regs-only")
#pragma GCC optimize("Oz")
#endif
#include "fm_hook.h"
#include "film_live_override.h"

extern const unsigned char colour_unit_shadow[];
extern const volatile unsigned char ui_mode[];
extern void *volatile tx_current_threads[];
extern const volatile unsigned int tx_interrupt_states[];
extern const unsigned char colour_unit_live_mask[];
extern const unsigned char colour_unit_shadow_bytes[];
/* The native suspension gate the X-T20's live parameter wrapper tests (0x1aa8665). A body whose
 * callers run the live parameter apply without such a wrapper (the X-T2 4.41: its target header
 * defines XPP_LIVE_PARAMETERS_UNGATED) has no gate, so the service never sees it set. */
/* On X-E3 the service and film recipe rebuild have separate gates. */
#ifndef XPP_LIVE_APPLY_GATE
#define XPP_LIVE_APPLY_GATE live_parameters_suspended
#endif
#ifdef XPP_LIVE_PARAMETERS_UNGATED
static const volatile unsigned char XPP_LIVE_APPLY_GATE[1];
#else
extern const volatile unsigned char XPP_LIVE_APPLY_GATE[];
#endif
volatile unsigned int film_live_refresh_requested, film_live_refresh_completed;
volatile unsigned int film_live_refresh_services;
static const struct film_live_override *last_refresh_policy;
#ifdef XPP_PREPARED_LUT
extern const volatile unsigned int kernel_tick_count;
static unsigned int track_refresh, tracked_tick;
#endif

enum { CORES = 2, STAGING_BYTES = 1024, MAX_DESCRIPTORS = 64 };
struct descriptor {
    unsigned int destination, offset;
    unsigned short words, reserved;
};
_Static_assert(sizeof(struct descriptor) == 12, "native color descriptor");
struct live_scope {
    const void *owner;
    const struct film_live_override *policy;
    const void *snapshot;
    unsigned int observers, copying, level, mode, copies, refused;
    volatile unsigned int active;
};
static struct live_scope scopes[CORES];
static volatile unsigned int still_users;
unsigned int film_live_scratch[CORES][STAGING_BYTES / 4];
struct descriptor film_live_descriptors[CORES][MAX_DESCRIPTORS];
volatile unsigned int film_live_publications, film_live_copies, film_live_refusals;
volatile unsigned int film_live_entries;
volatile unsigned int film_live_still_entries;
volatile unsigned int film_live_stock_restores;
/* Bring-up counters: core, reserved (former no-task refusal), nesting, no policy. */
volatile unsigned int film_live_publish_declines[4];
volatile unsigned int film_live_last_core, film_live_last_owner, film_live_last_cpsr, film_live_last_level;

void film_live_publish_stock(void);

/* RECC has acquired its native processing resource before this builder.
 * Suppressing later live writes alone leaves a previous preview in shared
 * WB/chroma registers. Restore the canonical stock shadow before the still
 * profile is built and committed, while RECC retains the processing lease.
 *
 * REC only. PLAY's RAW CONVERSION builds its profile through the same path
 * with live view stopped, and no preview policy publishes outside REC. This
 * live publication was the only write the library made there when the X-T20
 * froze at RAW PROCESSING (#579). The scope below still
 * counts PLAY owners, so live publications stay suspended. */
int film_live_restore_for_still(unsigned int *args)
{
    (void)args;
    if (*ui_mode != 3 || !still_users) return 0;
    FM_ENTRY_ARGS_STOCK(film_live_publish, void(unsigned int))((unsigned int)colour_unit_live_mask);
    ++film_live_stock_restores;
    return 0;
}
FM_HOOK_ENTRY_ARGS(image_pipeline_profile_build, film_live_restore_for_still);

/* Native RECC owns its processing request until the completion wait and
 * cleanup return. UI capture state can already be idle during that wait.
 * Count owners across both CPUs, including PLAY's native RAW conversion. */
void film_live_still_scope_stock(void);
int film_live_still_scope(unsigned int *args)
{
    unsigned int mode = *ui_mode;
    if (mode != 3 && mode != 4) return 0;
    __sync_add_and_fetch(&still_users, 1);
    ++film_live_still_entries;
    args[0] = FM_ENTRY_ARGS_STOCK(film_live_still_scope,
        unsigned int(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int))(
            args[0], args[1], args[2], args[3], args[4], args[5]);
    __sync_sub_and_fetch(&still_users, 1);
    if (*ui_mode == 3 && film_live_override_selected())
        __sync_add_and_fetch(&film_live_refresh_requested, 1);
    return 1;
}
FM_HOOK_ENTRY_ARGS(record_process_image, film_live_still_scope);

static unsigned int core(void)
{
    unsigned int mpidr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    return mpidr & 255;
}

static unsigned int processor_mode(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr & 31;
}

/* IRQ handlers run in SYS mode too. The kernel's per-core nesting count,
 * task identity and mode distinguish an idle IRQ callback from a task or
 * a nested interrupt. A thread may migrate; an interrupt stays on its core. */
static struct live_scope *current_scope(unsigned int c)
{
    unsigned int i, level = tx_interrupt_states[c], mode = processor_mode();
    const void *owner = tx_current_threads[c];
    for (i = 0; i < CORES; ++i) {
        struct live_scope *s = &scopes[i];
        if (i != c && (!owner || level)) continue;
        if (__atomic_load_n(&s->active, __ATOMIC_ACQUIRE) == 1 &&
            s->owner == owner && s->level == level && s->mode == mode)
            return s;
    }
    return 0;
}

void film_live_publish_stock(void);
static int publish(unsigned int mask, int *complete)
{
    unsigned int c;
    struct live_scope *scope;
    const struct film_live_override *policy;
    int observers;
    /* Updater/JIG and boot pass through before any mod store. */
    if (*ui_mode != 3 || still_users) return 0;
    ++film_live_entries;
    c = core();
    film_live_last_core = c;
    __asm__ volatile("mrs %0, cpsr" : "=r"(film_live_last_cpsr));
    if (c >= CORES) { ++film_live_publish_declines[0]; return 0; }
    film_live_last_owner = (unsigned int)tx_current_threads[c];
    film_live_last_level = tx_interrupt_states[c];
    if (scopes[c].active || current_scope(c)) { ++film_live_publish_declines[2]; return 0; }
    policy = film_live_override_selected();
    observers = film_live_override_has_observers();
    if (!policy && !observers) { ++film_live_publish_declines[3]; return 0; }
    scope = &scopes[c];
    /* Reserve before filling: the task may migrate between reading its core
     * and publishing the scope. State 2 is occupied but cannot be inherited. */
    if (!__sync_bool_compare_and_swap(&scope->active, 0, 2)) {
        ++film_live_publish_declines[2];
        return 0;
    }
    scope->owner = tx_current_threads[c];
    scope->policy = policy;
    scope->snapshot = policy && policy->snapshot ? policy->snapshot(c) : 0;
    scope->observers = observers;
    scope->copying = scope->copies = 0;
    scope->refused = policy && policy->snapshot && !scope->snapshot;
    scope->level = tx_interrupt_states[c];
    scope->mode = processor_mode();
    __atomic_store_n(&scope->active, 1, __ATOMIC_RELEASE);
    ++film_live_publications;
    FM_ENTRY_ARGS_STOCK(film_live_publish, void(unsigned int))(mask);
    if (complete) *complete = scope->copies != 0 && !scope->refused;
#ifdef XPP_PREPARED_LUT
    if (complete && *complete && mask == (unsigned int)colour_unit_live_mask &&
        scope->snapshot && policy->snapshot_published)
        *complete = policy->snapshot_published(scope->snapshot);
#endif
    /* Publish FREE last. Fields may remain for diagnostics; the next owner
     * replaces them under reservation. No old cleanup can race its stores. */
    __atomic_store_n(&scope->active, 0, __ATOMIC_RELEASE);
    return 1;
}
int film_live_publish(unsigned int *args) { return publish(args[0], 0); }
FM_HOOK_ENTRY_ARGS(colour_unit_block_apply, film_live_publish);

void film_live_copy_stock(void);
int film_live_copy(unsigned int *args)
{
    unsigned int c, i, j, address, value, used = 0;
    unsigned int source_bytes = (unsigned int)colour_unit_shadow_bytes;
    const struct descriptor *descriptors = (const struct descriptor *)args[1];
    struct live_scope *scope;
    struct film_live_override_state *observer;
    unsigned int *scratch;
    struct descriptor *copies;
    const unsigned int *source = (const unsigned int *)args[0];
    if (*ui_mode != 3 || still_users || source != (const unsigned int *)colour_unit_shadow) return 0;
    c = core();
    if (c >= CORES) return 0;
    scope = current_scope(c);
    if (!scope || scope->copying) return 0;
    c = (unsigned int)(scope - scopes);  /* staging belongs to the publication */
    if (args[2] > MAX_DESCRIPTORS || source_bytes > STAGING_BYTES) {
        scope->refused = 1;
        ++film_live_refusals;
        return 0;
    }
    for (i = 0; i < args[2]; ++i) {
        const struct descriptor *d = &descriptors[i];
        if ((d->offset & 3) || d->offset > source_bytes ||
            d->words > (source_bytes - d->offset) / 4 ||
            d->words > STAGING_BYTES / 4 - used) {
            scope->refused = 1;
            ++film_live_refusals;
            return 0;
        }
        used += d->words;
    }
    scope->copying = 1;
    scratch = film_live_scratch[c];
    copies = film_live_descriptors[c];
    used = 0;
    for (i = 0; i < args[2]; ++i) {
        copies[i] = descriptors[i];
        copies[i].offset = used * 4;
        for (j = 0; j < descriptors[i].words; ++j) {
            unsigned int offset = descriptors[i].offset / 4 + j;
            address = descriptors[i].destination + 4*j;
            value = source[offset];
            if (scope->snapshot)
                value = scope->policy->snapshot_word(scope->snapshot, address, value);
            else if (scope->policy && scope->policy->word)
                value = scope->policy->word(address, value);
            if (scope->observers)
                for (observer = film_live_override_first(); observer; observer = observer->next)
                    if (observer->policy->observe) observer->policy->observe(address, value);
            scratch[used++] = value;
        }
    }
    ++film_live_copies;
    FM_ENTRY_ARGS_STOCK(film_live_copy, void(unsigned int, unsigned int, unsigned int))(
        (unsigned int)scratch, (unsigned int)copies, args[2]);
    ++scope->copies;
    scope->copying = 0;
    return 1;
}
FM_HOOK_ENTRY_ARGS(colour_unit_descriptor_write, film_live_copy);

/* Producers enqueue in owned RAM; native settings service performs the copy.
 * This preserves the native suspension gate and never edits a stock setting. */
int film_live_request_refresh(void)
{
    if (*ui_mode != 3) return -16;
    __sync_add_and_fetch(&film_live_refresh_requested, 1);
    return 0;
}

#ifdef XPP_PREPARED_LUT
int film_live_request_tracked_refresh(unsigned int *ticket)
{
    if (*ui_mode != 3) return 0;
    __atomic_store_n(&track_refresh, 1, __ATOMIC_RELEASE);
    *ticket = __sync_add_and_fetch(&film_live_refresh_requested, 1);
    return 1;
}

int film_live_refresh_ready(unsigned int ticket, unsigned int *tick)
{
    if ((int)(__atomic_load_n(&film_live_refresh_completed, __ATOMIC_ACQUIRE) - ticket) < 0)
        return 0;
    *tick = __atomic_load_n(&tracked_tick, __ATOMIC_RELAXED);
    if (__atomic_load_n(&track_refresh, __ATOMIC_RELAXED))
        __atomic_store_n(&track_refresh, 0, __ATOMIC_RELEASE);
    return 1;
}
#endif

void film_live_refresh_service_stock(void);
int film_live_refresh_service(unsigned int *args)
{
    unsigned int requested, result, mask = (unsigned int)colour_unit_live_mask;
    const struct film_live_override *policy;
    int complete = 0;
    if (*ui_mode != 3) return 0;
    result = FM_ENTRY_ARGS_STOCK(film_live_refresh_service,
        unsigned int(unsigned int, unsigned int))(args[0], args[1]);
    if (*ui_mode != 3) { args[0] = result; return 1; }
    ++film_live_refresh_services;
    requested = film_live_refresh_requested;
    policy = film_live_override_selected();
#ifndef XPP_LIVE_TRACK_POLICY
    if (policy && !policy->snapshot) policy = 0;
#endif
    /* A canceled DRIVE preview can change the winning policy without a menu
     * callback or another native colour publication. Retry until a full copy. */
    if ((requested != film_live_refresh_completed || policy != last_refresh_policy) &&
        !still_users && !*XPP_LIVE_APPLY_GATE) {
        if (!publish(mask, &complete) && !film_live_override_selected() &&
            !film_live_override_has_observers()) {
            FM_ENTRY_ARGS_STOCK(film_live_publish, void(unsigned int))(mask);
            complete = 1;
        }
        if (complete) {
#ifdef XPP_PREPARED_LUT
            if (__atomic_load_n(&track_refresh, __ATOMIC_ACQUIRE))
                __atomic_store_n(&tracked_tick, kernel_tick_count, __ATOMIC_RELAXED);
#endif
            __atomic_store_n(&film_live_refresh_completed, requested, __ATOMIC_RELEASE);
            last_refresh_policy = policy;
        }
    }
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(live_parameters_apply_if_ready, film_live_refresh_service);
