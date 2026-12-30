#ifndef FM_SPARE_GRAPHICS_ALLOCATOR_H
#define FM_SPARE_GRAPHICS_ALLOCATOR_H
/* X-T20 stock layouts, verified by allocator initialization, allocation and
 * release; evidence and field offsets: README.md. Intrusive lists point to
 * their sentinel when empty. */
struct FM_graphics_link { struct FM_graphics_link *previous, *next; };
struct FM_graphics_extent {
    struct FM_graphics_link link, allocations;
    unsigned int translated, start, bytes;
    unsigned char free;
    unsigned char padding[3];
};
struct FM_graphics_allocation {
    struct FM_graphics_link link;
    unsigned int start, bytes, address;
};
_Static_assert(sizeof(struct FM_graphics_extent) == 32, "stock extent stride");
_Static_assert(sizeof(struct FM_graphics_allocation) == 20, "stock allocation stride");
_Static_assert(__builtin_offsetof(struct FM_graphics_extent, start) == 20, "stock extent start");
_Static_assert(__builtin_offsetof(struct FM_graphics_extent, free) == 28, "stock extent flag");
extern struct FM_graphics_link graphics_free_allocations;
extern struct FM_graphics_link graphics_free_extents;
extern struct FM_graphics_link graphics_extents;
extern struct FM_graphics_extent graphics_extent_descriptors[FM_SPARE_EXTENT_COUNT];
extern volatile unsigned int graphics_pool_base, graphics_pool_bytes, graphics_cpu_base;
extern volatile unsigned char ui_mode;
extern const char graphics_forbidden_timer_task[];
extern int graphics_semaphore_take(unsigned int id, int timeout);
extern int graphics_semaphore_give(unsigned int id);
extern void *graphics_allocate_raw(unsigned int bytes, unsigned int negative_alignment, unsigned int mode);
extern void *FM_XppGraphics_allocateFrom(struct FM_graphics_link *first,
                                        unsigned int negative_alignment, unsigned int rounded_bytes);
extern void graphics_release(void *address);
#endif
