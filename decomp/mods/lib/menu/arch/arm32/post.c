/* Timer/device callbacks can request bounded work on the native UI task. */
#include "api.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70_uilib_callback.h"
#include "fm_log.h"
#define POST_KEY 0x211u
#define POST_MESSAGE 0x50000000u
#define POST_SLOTS 16
#define GENERATION_MASK ((1u << 24) - 1)
#define RESENT (1u << 24)
/* occupied: 0 free, 1 producer reservation, 2 published callback.
 * resent: RESENT | the generation sent again at boot, whose first copy may
 * still be queued. */
struct posted { unsigned int occupied, generation, resent; void (*callback)(void); };
X70_SHARED static struct posted menu_post_slots[POST_SLOTS];

int x70_screen_overlay_post(void (*callback)(void))
{
    /* Stock overlay_dispatch_event_word's 0x3000 action invokes the payload
     * callback in UILIB, without building an OSD pass. The queue copies the
     * packet before returning (playback_post_ui_event uses this transport). */
    return x70_uilib_post(callback);
}

int x70_menu_post(void (*callback)(void))
{
    unsigned int slot, generation;
    struct posted *entry;
    if (!callback) return -22;
    for (slot = 0; slot < POST_SLOTS; ++slot)
        if (__sync_bool_compare_and_swap(&menu_post_slots[slot].occupied, 0, 1)) break;
    if (slot == POST_SLOTS) return -16;
    entry = &menu_post_slots[slot];
    generation = (entry->generation + 1) & GENERATION_MASK;
    entry->generation = generation;
    entry->callback = callback;
    __sync_synchronize();
    __sync_lock_test_and_set(&entry->occupied, 2);
    /* AE/AF-L is only the verified transport accepted by ui_send_event.
     * The private argument is consumed before input observation/routing. */
    if (!ui_send_event(POST_KEY, POST_MESSAGE | generation << 4 | slot)) return 0;
    entry->callback = 0;
    __sync_lock_release(&entry->occupied);
    return -5;
}

int x70_menu_post_continuation(void (*callback)(void))
{
    int result = x70_menu_post(callback);
    /* UILIB (task 0x21, priority 9) can enqueue its next draw through
     * the higher-priority UI consumer before returning to its receive
     * loop. A continuous chain then keeps USB (priority 11) ready but
     * unscheduled. Rotate-ready/zero-tick calls do not admit it. Sleep
     * for a positive tick after publication, outside every slot update.
     * One-shot posts must not delay the producer's remaining draw work. */
    if (!result && (dispatch_current_task() & 0xffff) == 0x21)
        (void)dispatch_delay_ticks(1);
    return result;
}

int x70_menu_internal_is_post(unsigned int code, unsigned int argument)
{
    return code == POST_KEY && (argument & 0xf0000000u) == POST_MESSAGE;
}

/* A packet read before FM_BootScreenOn is held back from stock and its
 * callback waits; this sends it again once packets are processed. A packet
 * still queued from the first send finds its slot released and is dropped;
 * a resend the queue refuses loses its callback and is logged. */
void x70_menu_internal_resend_posts(void)
{
    unsigned int slot;
    for (slot = 0; slot < POST_SLOTS; ++slot) {
        struct posted *entry = &menu_post_slots[slot];
        if (__sync_val_compare_and_swap(&entry->occupied, 2, 2) != 2) continue;
        entry->resent = RESENT | entry->generation;
        if (!ui_send_event(POST_KEY, POST_MESSAGE | entry->generation << 4 | slot)) continue;
        entry->callback = 0;
        __sync_lock_release(&entry->occupied);
        FM_LOG_TEXT("Menu post resend refused", slot);
    }
}

int x70_menu_internal_posted(unsigned int code, unsigned int argument)
{
    struct posted *entry;
    void (*callback)(void);
    if (code != POST_KEY || (argument & 0xf0000000u) != POST_MESSAGE) return 0;
    entry = &menu_post_slots[argument & 15];
    if (__sync_val_compare_and_swap(&entry->occupied, 2, 2) != 2 ||
        entry->generation != ((argument >> 4) & GENERATION_MASK)) {
        /* The other copy of a packet sent again at boot ran it. Any other
         * packet without its callback is a lost post. */
        if (entry->resent == (RESENT | ((argument >> 4) & GENERATION_MASK))) entry->resent = 0;
        else FM_LOG_TEXT("Menu post dropped", argument);
        return 1;
    }
    callback = entry->callback;
    entry->callback = 0;
    __sync_lock_release(&entry->occupied);
    callback();
    return 1;
}
