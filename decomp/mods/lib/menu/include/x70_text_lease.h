#ifndef X70_TEXT_LEASE_H
#define X70_TEXT_LEASE_H

/* Spare-memory storage for UTF-16 runs that stock text objects point at.
 *
 * A resource object keeps the address of its text (ov48b_draw_grid_text,
 * ov48b_create_resource_object), and stock reads that text in two places
 * only: while the owner's draw call measures it, and when
 * ov48b_update_object_banks creates the handle of a listed object still in
 * allocation state 0 (ov48b_create_object_handle -> ov48b_render_object_text).
 * A created handle holds the rasterized bitmap; updating or clearing it never
 * reads the text again, and ov48b_find_object only compares the address.
 * So the storage can go back once its owner no longer draws from it and no
 * listed object waiting for a handle points into it.
 *
 * The owner declares the storage with FM_MEMORY_PLAN and holds the lease
 * before each draw that offers text from it, and
 * settles it on the UI task outside its draw while the view is closed. A
 * refused reservation returns 0: the owner then offers no text, and its view
 * still draws and takes input. Include x70_spare_memory.h and link the
 * spare-memory library. */

#include "x70_spare_memory.h"
#include "ui/render/ov48b_state.h"

struct x70_text_lease {
    void *storage;
    unsigned int refusals;
};

/* Nonzero while a listed object awaiting its handle reads [start, end). */
static inline int x70_text_lease_pending(const void *storage, unsigned int bytes)
{
    const unsigned char *start = storage, *end = start + bytes;
    unsigned int bank, count;
    for (bank = 0; bank < sizeof ov48b_object_lists / sizeof ov48b_object_lists[0]; ++bank) {
        const struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        for (count = 0; object && count < 128; ++count, object = object->next) {
            const unsigned char *text = (const unsigned char *)object->text;
            if (!object->allocation_state && text >= start && text < end) return 1;
            if (object == ov48b_object_lists[bank].tail) break;
        }
    }
    return 0;
}

/* The lease's storage, reserving it with `reserve` (the owner's planned
 * FM_PLAN_RESERVE) when none is held; 0, counted, when refused. */
#define X70_TEXT_LEASE_HOLD(lease, reserve)                                                     \
    ((lease)->storage ? (lease)->storage                                                        \
     : ((lease)->storage = (reserve)) != 0 ? (lease)->storage                                   \
     : (++(lease)->refusals, (void *)0))

/* Releases the storage when nothing still reads it; 1 when released. */
static inline int x70_text_lease_settle(struct x70_text_lease *lease, unsigned int bytes)
{
    if (!lease->storage || x70_text_lease_pending(lease->storage, bytes)) return 0;
    x70_spare_memory_release(lease->storage);
    lease->storage = 0;
    return 1;
}

#endif
