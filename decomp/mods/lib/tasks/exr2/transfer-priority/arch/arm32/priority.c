#include "../../../../include/fm_rec_priority.h"

/* The OS abstraction calls the priority getter a timer read. Both dispatch
 * calls take one-based priorities and translate static and automatic IDs. */
extern int dispatch_read_task_timer(unsigned task, unsigned *priority);
extern int dispatch_configure_task(unsigned task, unsigned priority);
extern volatile unsigned x70_network_dispatch_handle, x70_network_dispatch_priority;
/* Global linker aliases for the two local task entries in network_runtime.c.
 * Compare their addresses only. These symbols are never called here. */
extern void wait_network_runtime_shutdown(void), network_runtime_task(void), service_driver_task(void);
extern int byte_priority_set(unsigned slot, unsigned value);
extern volatile struct { unsigned current, slots[5]; } byte_priority_state;

/* kernel/src/object/object_configuration.h and sched/scheduler.h. Network
 * startup allocates IDs afresh. Match the live task's entry point and stack size,
 * including the ID in its configuration, before changing it. */
struct Task {
    unsigned links[2];
    const volatile unsigned *config;
    unsigned char state, rest[43];
};
extern volatile struct Task kernel0_task_table[];
_Static_assert(sizeof(struct Task) == 56, "kernel task stride");

static unsigned resolve(unsigned role)
{
    static const unsigned char ids[FM_REC_TASKS] = {0x62, 0, 0, 0, 0x56, 0x57, 0x58, 0x59, 0x69, 0x1c};
    if (ids[role]) return ids[role];
    unsigned entry = (unsigned)(role == FM_REC_DRIVER ? service_driver_task :
                                role == FM_REC_TIMER ? network_runtime_task : wait_network_runtime_shutdown);
    unsigned match = 0;
    for (unsigned id = 112; id <= 120; ++id) {
        volatile struct Task *task = &kernel0_task_table[id - 1];
        const volatile unsigned *config = task->config;
        if (!task->state || !config || config[2] != entry || config[8] != id ||
            config[4] != (role == FM_REC_DRIVER ? 2048u : 4096u)) continue;
        if (match) return 0;
        match = id;
    }
    if (role == FM_REC_DRIVER && match != x70_network_dispatch_handle) return 0;
    return match;
}

static unsigned read_priority(unsigned id)
{
    unsigned value;
    if (!id || dispatch_read_task_timer(id, &value) || value > 16) return 0;
    return value;
}

/* Stock writes, capture and movies vote through slots 0..2. A transfer
 * can temporarily boost the media service without undoing a stronger vote. */
static int set_priority(unsigned role, unsigned id, unsigned priority)
{
    if (role == FM_REC_SD_CARD_MEDIA) return byte_priority_set(3, priority);
    if (role == FM_REC_DRIVER) x70_network_dispatch_priority = priority;
    return dispatch_configure_task(id, priority);
}

int FM_RecPriority_end(struct FM_RecPriorityScope *s)
{
    int ok = 1;
    if (!s->active) return 1;
    for (unsigned i = FM_REC_TASKS; i-- > 0;) {
        unsigned id = s->task[i];
        if (!id) continue;
        unsigned current = resolve(i) == id ? read_priority(id) : 0;
        if (s->changed & (1u << i)) {
            unsigned restore = s->before[i];
            if (i == FM_REC_DRIVER) {
                /* The large-frame path can briefly change the live priority
                 * independently of the driver's saved policy. */
                if (x70_network_dispatch_priority != s->requested[i]) { ok = 0; continue; }
                x70_network_dispatch_priority = s->driver_policy;
            } else if (i == FM_REC_SD_CARD_MEDIA) {
                if (byte_priority_state.slots[3] != s->requested[i]) { ok = 0; continue; }
                restore = s->media_request;
            } else if (current != s->requested[i] && current != restore) {
                ok = 0;
                continue;
            }
            if (!current || (i == FM_REC_SD_CARD_MEDIA ? byte_priority_set(3, restore) :
                             dispatch_configure_task(id, restore))) ok = 0;
            current = read_priority(id);
            if (!current || current != (i == FM_REC_SD_CARD_MEDIA ? byte_priority_state.current : restore)) ok = 0;
        }
        s->report[i] |= current << 24;
    }
    s->active = 0;
    return ok;
}

int FM_RecPriority_begin(struct FM_RecPriorityScope *s, const volatile struct FM_RecPriorities *p, volatile unsigned *report)
{
    if (s->active) return 1;
    s->report = report;
    s->changed = 0;
    s->driver_policy = x70_network_dispatch_priority;
    s->media_request = byte_priority_state.slots[3];
    /* Snapshot all tasks before the first write. Missing optional tasks
     * never prevent transfers with the default (zero) overrides. */
    for (unsigned i = 0; i < FM_REC_TASKS; ++i) {
        s->task[i] = resolve(i);
        s->before[i] = read_priority(s->task[i]);
        s->requested[i] = p->value[i];
        s->report[i] = s->task[i] | (s->before[i] << 8);
    }
    for (unsigned i = 0; i < FM_REC_TASKS; ++i)
        if (s->requested[i] && (!s->before[i] || (i == FM_REC_SD_CARD_MEDIA && s->media_request > 15))) return 0;
    s->active = 1;
    for (unsigned i = 0; i < FM_REC_TASKS; ++i) {
        unsigned requested = s->requested[i], actual = s->before[i];
        if (requested) {
            s->changed |= 1u << i;
            if (set_priority(i, s->task[i], requested)) return 0;
            actual = read_priority(s->task[i]);
        }
        s->report[i] |= actual << 16;
        if (requested && (!actual || (i == FM_REC_SD_CARD_MEDIA ? actual > requested : actual != requested))) return 0;
    }
    return 1;
}
