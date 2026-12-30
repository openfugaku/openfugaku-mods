#ifndef FM_MEMORY_PLAN_H
#define FM_MEMORY_PLAN_H

/* Planned memory.
 *
 * Every buffer a mod borrows from spare memory is declared next to the call
 * that takes it: its class, the camera phases it is held in, the setting
 * that makes it exist, and its largest size. The declaration is a record in
 * .x70mod.memory_plan, a section the link keeps but never loads; the build
 * reads the records of the linked image and places every buffer in the
 * body's spare ranges (decomp/tools/mod_memory_plan.py). It refuses the
 * image when any combination of settings has no room.
 *
 * On EXR II the build then writes each buffer's address into the image (its
 * struct fm_memory_place), and a planned borrow takes exactly those bytes:
 * the order of borrows, the other holders and the number of blocks cannot
 * refuse it. Unplanned borrows never get planned bytes, held or not. What
 * still answers 0 is a mistake in a declaration: more borrows at once than
 * `count`, a request larger than `bytes`, or a borrow while a buffer declared
 * never to be held with it is held. The provider records it
 * (FM_Memory_planFaults) and never lends the bytes twice.
 *
 *     FM_MEMORY_PLAN(scratch, "stock-resources/exr2/glyphs/scratch", FM_PLAN_REQUIRED,
 *                    FM_PLAN_ALL_PHASES, "", FM_PLAN_DEVICE, 10000, 4, 1);
 *     buffer = FM_PLAN_RESERVE(scratch, 10000);    (x70_spare_memory.h)
 *
 * Classes:
 *   REQUIRED  the camera cannot work without it (Focal UI, glyph scratch);
 *             held in every plan and in every combination of settings.
 *   FEATURE   a user-visible feature needs it while its setting is on; a
 *             combination it does not fit in is refused in the menu.
 *   OPTIONAL  an upgrade with a working fallback.
 *
 * Phases say when the buffer is held. A buffer held in more than one phase
 * keeps one address in all of them; buffers that are never held at the
 * same time may share bytes.
 *
 * `when` is the setting that makes the buffer exist: "" (always), "key" (the
 * setting is on) or "key=VALUE" (one value of it), several joined by commas
 * when all must hold. Two conditions on one key with different values never
 * hold together, so steps of one task that never overlap, or user actions
 * that never run at once, name one key with different values
 * ("film-table,table-build=law", "storage=bug-report"). Declare that only
 * where the code makes it true, including after core 1 stalled and its
 * buffer stays held into the next shot.
 *
 * `bytes` and `alignment` are integer constant expressions: the largest
 * size the call can ask for. `count` is how many such buffers the site can
 * hold at once. A buffer sized by the link (one entry per record of a
 * linked section, as lib/work's pending words) uses FM_MEMORY_PLAN_ITEMS:
 * its largest size is `bytes` plus `per_item` for each `item_bytes`-sized
 * record between __start_<items> and __stop_<items>. */

#define FM_PLAN_REQUIRED 1u
#define FM_PLAN_FEATURE 2u
#define FM_PLAN_OPTIONAL 3u

/* Camera phases. A shot runs from the shutter to the saved file; STORAGE is
 * an SD card or internal-storage operation the user started (backup, bug
 * report); DEBUG is a developer tool that a release image does not link. */
#define FM_PLAN_REC 0x01u
#define FM_PLAN_MENU 0x02u
#define FM_PLAN_SHOT 0x04u
#define FM_PLAN_PLAYBACK 0x08u
#define FM_PLAN_STORAGE 0x10u
#define FM_PLAN_DEBUG 0x20u
#define FM_PLAN_ALL_PHASES 0x3fu

#define FM_PLAN_DEVICE 0u   /* uncached: another core or a device touches it */
#define FM_PLAN_CACHED 1u   /* the calling core's cached view, whole lines */

#if defined(__APPLE__)
/* Host checks use Mach-O's segment,section spelling. */
#define FM_PLAN_SECTION_ "__DATA,__x70_mplan"
#else
#define FM_PLAN_SECTION_ ".x70mod.memory_plan"
#endif

#define FM_PLAN_TEXT 48
#define FM_PLAN_ITEMS_TEXT 24

/* Where the build put one planned buffer, and who holds it now. */
struct fm_memory_place {
    unsigned int start;             /* physical; 0 where the build places nothing (not EXR II) */
    unsigned int end;
    volatile unsigned int held;     /* the provider's: 0 while free */
};

#if defined(__APPLE__)
#define FM_PLAN_PLACES_SECTION_ "__DATA,__x70_mplaces"
#else
#define FM_PLAN_PLACES_SECTION_ ".x70mod.memory_places"
#endif

struct fm_memory_plan_record {
    char id[FM_PLAN_TEXT];
    char when[FM_PLAN_TEXT];
    char items[FM_PLAN_ITEMS_TEXT];
    unsigned int bytes;
    unsigned int alignment;
    unsigned int count;
    unsigned int per_item;
    unsigned int item_bytes;
    unsigned char klass;
    unsigned char view;
    unsigned char phases;
    unsigned char reserved;
    const struct fm_memory_place *places;   /* `count` of them */
};

#define FM_MEMORY_PLAN_ITEMS(name, id, klass, phases, when, view, bytes, alignment,         \
                             count, items, item_bytes, per_item)                           \
    enum {                                                                                 \
        fm_plan_##name##_bytes = (bytes),                                                  \
        fm_plan_##name##_alignment = (alignment),                                          \
        fm_plan_##name##_view = (view),                                                    \
    };                                                                                     \
    typedef char fm_plan_##name##_text[(sizeof(id) > 1 && sizeof(id) <= FM_PLAN_TEXT &&    \
                                        sizeof(when) <= FM_PLAN_TEXT &&                    \
                                        sizeof(items) <= FM_PLAN_ITEMS_TEXT) ? 1 : -1]     \
        __attribute__((unused));                                                           \
    typedef char fm_plan_##name##_shape[((klass) >= FM_PLAN_REQUIRED &&                    \
                                         (klass) <= FM_PLAN_OPTIONAL &&                    \
                                         (phases) && !((phases) & ~FM_PLAN_ALL_PHASES) &&  \
                                         (view) <= FM_PLAN_CACHED && (bytes) > 0 &&        \
                                         (alignment) >= 4 &&                               \
                                         !((alignment) & ((alignment) - 1)) &&             \
                                         (count) >= 1 &&                                   \
                                         ((sizeof(items) > 1) == ((item_bytes) > 0))) ? 1 : -1]  \
        __attribute__((unused));                                                           \
    static struct fm_memory_place fm_plan_##name##_places[(count)]                         \
        __attribute__((used, aligned(4), section(FM_PLAN_PLACES_SECTION_))) = {{0, 0, 0}}; \
    static const struct fm_memory_plan_record fm_plan_##name                               \
        __attribute__((used, aligned(4), section(FM_PLAN_SECTION_))) = {                   \
            id, when, items, (bytes), (alignment), (count), (per_item), (item_bytes),      \
            (klass), (view), (phases), 0, fm_plan_##name##_places }

#define FM_MEMORY_PLAN(name, id, klass, phases, when, view, bytes, alignment, count)      \
    FM_MEMORY_PLAN_ITEMS(name, id, klass, phases, when, view, bytes, alignment, count, "", 0, 0)

/* The places of a declaration, as FM_Memory_reservePlanned takes them. */
#define FM_PLAN_PLACES_(name)                                                              \
    fm_plan_##name##_places,                                                               \
        (unsigned int)(sizeof fm_plan_##name##_places / sizeof fm_plan_##name##_places[0])

/* A constant request larger than its declaration fails the build; a computed
 * one is refused, so nothing borrows beyond its plan. */
extern void fm_plan_request_exceeds_its_declaration(void)
    __attribute__((error("a planned borrow is larger than its FM_MEMORY_PLAN declaration")));
#define FM_PLAN_FITS_(name, bytes)                                                         \
    ((__builtin_constant_p(bytes) && (unsigned int)(bytes) > (unsigned int)fm_plan_##name##_bytes) \
         ? (fm_plan_request_exceeds_its_declaration(), 0)                                  \
         : (unsigned int)(bytes) <= (unsigned int)fm_plan_##name##_bytes)

/* A planned memory-service block (FM_Memory_reserveSession, fm_memory.h). A
 * spare-memory buffer is borrowed with FM_PLAN_RESERVE (x70_spare_memory.h). */
#define FM_PLAN_RESERVE_SESSION(name, bytes, share)                                        \
    (FM_PLAN_FITS_(name, bytes)                                                            \
         ? FM_Memory_reservePlanned(FM_PLAN_PLACES_(name), (bytes), fm_plan_##name##_alignment, (share)) \
         : (struct FM_MemoryBlock){0})

/* A memory-service block sized by the link (FM_MEMORY_PLAN_ITEMS): the plan
 * holds its linked size, which no constant here bounds. */
#define FM_PLAN_RESERVE_SESSION_ITEMS(name, bytes, share)                                  \
    FM_Memory_reservePlanned(FM_PLAN_PLACES_(name), (bytes), fm_plan_##name##_alignment, (share))

#endif
