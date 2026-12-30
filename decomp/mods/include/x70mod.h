/* FujiMod lifecycle and region declarations. */
#ifndef X70MOD_H
#define X70MOD_H
#include "fm_mod_declarations.h"
#include "fm_hook.h"
#ifdef XPP_TARGET
/* X-Processor Pro has one late-start list (lib/xpp-settings runs it on the first
 * ui_display_off_policy): the X70's early and late init macros both feed it. */
#ifndef X70_INIT
#define X70_INIT(fn) static void (*const x70_init_entry_##fn)(void) \
    __attribute__((used, section(".xpp.late_start." #fn))) = (fn)
#endif
#ifndef X70_INIT_LATE
#define X70_INIT_LATE(fn) static void (*const x70_init_late_entry_##fn)(void) \
    __attribute__((used, section(".xpp.late_start." #fn))) = (fn)
#endif
#endif

#ifndef __ASSEMBLER__

/* fn (void fn(void)) undoes what the mod started outside lib/lifetime's
 * helpers (which TEARDOWN stops by itself): the runtime stub's TEARDOWN
 * operation calls every X70_FINI in reverse declaration order, once, before
 * the installer rolls the hooks back and frees the region. Image builds never
 * tear down. See README "Teardown". */
#define X70_FINI(fn) X70MOD_RECORD(X70MOD_KIND_FINI, 0, &(fn), __COUNTER__, #fn)

/* Read-only data (icon pixels, records) for the target's data-only region: a
 * const object, never code or writable data. `name` gives it its own section
 * (.x70mod.data_region.name), so an unreferenced object is dropped. The SD
 * card builder links it into the data region its target names, else into
 * .rodata; other builders refuse the section. See README "Data region". */
#define X70_DATA_REGION(name) __attribute__((section(".x70mod.data_region." #name)))

/* Large read-only data that stays in the executable region even when the target has a data
 * region (a const table the code reads, too big for the data region's room): a const object with
 * its own section (.x70mod.code_rodata.name), so an unreferenced object is dropped. Only SD card
 * builders (A7_CARD_TARGET) define the section; they link it into the executable region's
 * read-only data. In any other build the macro is empty and the object stays in .rodata. */
#ifndef X70_CODE_RODATA
#ifdef A7_CARD_TARGET
#define X70_CODE_RODATA(name) __attribute__((section(".x70mod.code_rodata." #name)))
#else
#define X70_CODE_RODATA(name)
#endif
#endif

/* A zero-initialized writable buffer for the same data region (static or global, no
 * initializer): too large for the executable region, never code. The region file stores
 * it as zeros, so every boot starts it zeroed. A target without a data region links it
 * into .bss. Only SD card builders accept the section. */
#ifdef __APPLE__
/* Host checks link Mach-O, which has no such section; the buffer is ordinary .bss. */
#define X70_DATA_REGION_ZERO(name)
#else
#define X70_DATA_REGION_ZERO(name) __attribute__((section(".x70mod.data_region_zero." #name)))
#endif

/* A large zero-initialized writable buffer for the target's bulk region (static or global, no
 * initializer), when it declares one: DRAM the SD card does not carry, so the buffer costs no
 * card space or load time. The `bulk-zero` library clears the linked extent in its late-start
 * hook, so a mod that uses this lists the library and reads the buffer only after that hook
 * (the late-start list runs in section-name order; the clear sorts first). A target without a
 * bulk region links it into .bss. Only SD card builders accept the section. */
#ifdef __APPLE__
/* Host checks link Mach-O, which has no such section; the buffer is ordinary .bss. */
#define X70_DATA_REGION_BULK(name)
#else
#define X70_DATA_REGION_BULK(name) __attribute__((section(".x70mod.data_region_bulk." #name)))
#endif

/* A zero-initialized writable buffer that must keep its contents while stock runs (static or
 * global, no initializer), for a target with a bulk region: stock reuses bulk DRAM after boot, so
 * the buffer links into the card-loaded data region (stored as zeros on the card) instead. A target
 * without a bulk region links it exactly as X70_DATA_REGION_BULK. Only SD card builders accept the
 * section. */
#define X70_DATA_REGION_PERSIST(name) __attribute__((section(".x70mod.data_region_persist." #name)))

/* A zero-initialized writable buffer first used at or after late start that must keep its contents
 * while stock runs (static or global, no initializer). On a target whose bulk region is retained
 * (`"retained": true`: stock never writes it once the mods start) it links into the bulk region,
 * which `bulk-zero` clears before the late-start list runs (the builder refuses a linked bulk extent
 * in a build without that library); on any other target it links exactly as
 * X70_DATA_REGION_PERSIST. Only SD card builders accept the section. */
#ifdef __APPLE__
#define X70_DATA_REGION_LATE(name)      /* host checks, as X70_DATA_REGION_BULK */
#else
#define X70_DATA_REGION_LATE(name) __attribute__((section(".x70mod.data_region_late." #name)))
#endif

/* fn is called only by tools (tests, walkthroughs, USB trial tools), never
 * by the image: the link keeps it and its symbol. */
#define X70_TOOL_ENTRY(fn) \
    static const void *const x70mod_tool_entry_##fn \
    __attribute__((used, section(".x70mod.tool_entries"))) = (const void *)&(fn)

#else /* __ASSEMBLER__ */

.macro x70_fini fn
    x70mod_record X70MOD_KIND_FINI, 0, \fn, \@, \fn
.endm

#endif /* __ASSEMBLER__ */
#endif /* X70MOD_H */
