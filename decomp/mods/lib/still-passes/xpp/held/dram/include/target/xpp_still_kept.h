#ifndef XPP_STILL_KEPT_H
#define XPP_STILL_KEPT_H

/* Where a pass keeps the tables it builds between shots (held chain). XPP_STILL_KEPT(name, type) defines
 * name_take() and name_give(). Here they lie at the end of the arena's block (arena_dram.c), each at its place
 * below, so a take is never refused and stock's heap has no part in it. */
#ifndef XPP_STILL_CACHED_ARENA_BYTES
#define XPP_STILL_CACHED_ARENA_BYTES 0x120000u  /* 0x7d0000..0x8f0000 on the X100F */
#endif
enum {
    XPP_STILL_KEPT_AT_light = XPP_STILL_CACHED_ARENA_BYTES - 0x2a000u,
    XPP_STILL_KEPT_AT_color = XPP_STILL_KEPT_AT_light + 0x11800u,
    XPP_STILL_KEPT_AT_letters = XPP_STILL_KEPT_AT_color + 0x10800u,
    XPP_STILL_KEPT_END = XPP_STILL_KEPT_AT_letters + 0x8000u,

    XPP_STILL_KEPT_BYTES_light = 0x11800u,
    XPP_STILL_KEPT_BYTES_color = 0x10800u,
    XPP_STILL_KEPT_BYTES_letters = 0x8000u,
};
/* What the arena itself may use. */
#define XPP_STILL_ARENA_ROOM ((unsigned int)XPP_STILL_KEPT_AT_light)
_Static_assert(XPP_STILL_KEPT_END <= XPP_STILL_CACHED_ARENA_BYTES, "the kept tables lie in the arena's block");

extern unsigned char xpp_still_cached_arena[];

#define XPP_STILL_KEPT_PLACED 1
#define XPP_STILL_KEPT(name, type) \
    _Static_assert(sizeof(type) <= XPP_STILL_KEPT_BYTES_##name, "the tables fit their place"); \
    static type *name##_take(void) { return (type *)(xpp_still_cached_arena + XPP_STILL_KEPT_AT_##name); } \
    static void name##_give(type *kept) { (void)kept; }

#endif
