/* Mod image declaration metadata shared by native mod sources.
 * Stock hooks and patch records are declared in x70mod.h. */
#ifndef FM_MOD_DECLARATIONS_H
#define FM_MOD_DECLARATIONS_H

/* Earliest load phase in which an event or stock reader can run. fm_event.h
 * publishes the same names to sources that include the public event header. */
#ifndef FM_PHASE_STARTUP
#define FM_PHASE_STARTUP 1
#define FM_PHASE_MAIN 2
#define FM_PHASE_OVERLAYS 3
#endif

#ifndef __ASSEMBLER__
/* Storage shared by both processor cores or a DMA engine. */
#if defined(__APPLE__)
#define X70_SHARED __attribute__((section("__DATA,__x70_shared")))
#else
#define X70_SHARED_SECTION_(counter) ".x70mod.shared." #counter
#define X70_SHARED_SECTION(counter) X70_SHARED_SECTION_(counter)
#define X70_SHARED __attribute__((section(X70_SHARED_SECTION(__COUNTER__))))
#endif

/* Cached storage another agent reads or writes: core 1, or a device through
 * DMA (decomp/mods/CROSS_CORE.md, "Placement"). The object owns whole
 * 32-byte data-cache lines: the linker places every FM_CROSS_CORE object on a
 * line and pads the group to a line (decomp/tools/mod.py), so no other
 * object shares a line with it and one agent's write-back cannot overwrite
 * another's words. Use it on the definition:
 *
 *     static struct tables tables FM_CROSS_CORE;
 *
 * Zero-initialized only: the section holds no bytes, and the build refuses an
 * initializer (decomp/tools/mod.py, lint_cross_core). Core-1 code may reference
 * only FM_CROSS_CORE storage, X70_SHARED storage or read-only data; the build
 * checks every relocation of the linked image (decomp/tools/mod_core1_code.py).
 * A word both cores write is X70_SHARED instead. */
#if defined(__APPLE__)
#define FM_CROSS_CORE __attribute__((aligned(32)))
#else
#define FM_CROSS_CORE_SECTION_(counter) ".bss.x70mod.lines." #counter
#define FM_CROSS_CORE_SECTION(counter) FM_CROSS_CORE_SECTION_(counter)
#define FM_CROSS_CORE __attribute__((aligned(32), section(FM_CROSS_CORE_SECTION(__COUNTER__))))
#endif
#define FM_CROSS_CORE_LINE 32u
#define FM_CROSS_CORE_LINES(bytes) (((bytes) + FM_CROSS_CORE_LINE - 1u) & ~(FM_CROSS_CORE_LINE - 1u))

/* A function core 1 runs: a core-1 job, a hook at a stock site core 1
 * executes, or a callback or event subscriber such code calls. The build
 * follows its direct calls and branches and the read-only tables it names
 * through the linked mods' relocations (decomp/tools/mod_core1_code.py, and
 * decomp/mods/CROSS_CORE.md) and refuses floating point there, and any
 * reference to cached storage that is not FM_CROSS_CORE: core 1's copy of a
 * shared line would overwrite the other core's writes. Record every function
 * core 1 calls through a pointer. */
#ifdef __arm__
#define FM_CORE1_CODE(function) FM_CORE1_CODE_AT(function, __COUNTER__)
#else
#define FM_CORE1_CODE(function) _Static_assert(1, #function)
#endif
#define FM_CORE1_CODE_AT(function, n) FM_CORE1_CODE_NAMED(function, n)
#define FM_CORE1_CODE_NAMED(function, n) \
    static void (*const fm_core1_code_##n)(void) __attribute__((used, section(".x70mod.core1_code"))) = \
        (void (*)(void))(function)

/* A function core 1 runs that calls through a pointer (BLX rm, a register
 * jump). The build follows only direct calls and the tables core-1 code reads,
 * so it refuses such a call until the function is declared here, after every
 * function it can reach that way has its own FM_CORE1_CODE record or is a
 * still stage (decomp/tools/mod_core1_code.py). */
#ifdef __arm__
#define FM_CORE1_DISPATCH(function) FM_CORE1_DISPATCH_AT(function, __COUNTER__)
#else
#define FM_CORE1_DISPATCH(function) _Static_assert(1, #function)
#endif
#define FM_CORE1_DISPATCH_AT(function, n) FM_CORE1_DISPATCH_NAMED(function, n)
#define FM_CORE1_DISPATCH_NAMED(function, n) \
    static void (*const fm_core1_dispatch_##n)(void) __attribute__((used, section(".x70mod.core1_dispatch"))) = \
        (void (*)(void))(function)

/* A function a claimed core-1 job calls through a pointer: `job` is a
 * recorded function that calls FM_Core1Caches_drop (or a still stage), so the
 * function runs after core 1's claim invalidated its cache and may read
 * FM_CORE1_INPUT storage. It is core-1 code like an FM_CORE1_CODE record.
 * A function core 1 also runs outside such a job (a stock-site hook) keeps
 * FM_CORE1_CODE, and the build refuses an input it reads. */
#ifdef __arm__
#define FM_CORE1_CALLBACK(function, job) FM_CORE1_CALLBACK_AT(function, #job, __COUNTER__)
#else
#define FM_CORE1_CALLBACK(function, job) _Static_assert(1, #function)
#endif
/* The job is named, not linked, like an input's cleaner: it may live in a
 * library this one does not depend on. */
#define FM_CORE1_CALLBACK_AT(function, job, n) FM_CORE1_CALLBACK_NAMED(function, job, n)
#define FM_CORE1_CALLBACK_NAMED(function, job, n) \
    static const struct { void (*code)(void); char name[]; } fm_core1_callback_##n \
        __attribute__((used, aligned(4), section(".x70mod.core1_callback"))) = {(void (*)(void))(function), job}

/* A core-1 dispatcher whose pointer calls go only through one field of a
 * declared record table: `records` names a non-allocated section of word
 * records `stride` bytes apart whose first word is the address of a read-only
 * `type`, and the dispatcher calls that object's `field`. The build follows
 * the field of every linked record as core-1 code, so a new record needs no
 * FM_CORE1_CODE of its own. */
#ifdef __arm__
#define FM_CORE1_DISPATCH_FIELD(function, section_, stride_, type_, field_) \
    FM_CORE1_DISPATCH_FIELD_AT(function, section_, stride_, type_, field_, __COUNTER__)
#else
#define FM_CORE1_DISPATCH_FIELD(function, section_, stride_, type_, field_) _Static_assert(1, #function)
#endif
#define FM_CORE1_DISPATCH_FIELD_AT(function, section_, stride_, type_, field_, n) \
    FM_CORE1_DISPATCH_FIELD_NAMED(function, section_, stride_, type_, field_, n)
#define FM_CORE1_DISPATCH_FIELD_NAMED(function, section_, stride_, type_, field_, n) \
    static const struct { void (*dispatcher)(void); unsigned int offset, stride; char records[]; } \
        fm_core1_dispatch_field_##n __attribute__((used, aligned(4), section(".x70mod.core1_dispatch_field"))) = \
        {(void (*)(void))(function), __builtin_offsetof(type_, field_), (stride_), section_}

/* A function core 1 reaches by the build's static closure but never runs: its
 * first act is FM_CPU0_ONLY_GUARD (fm_tasks.h), which returns on any core but
 * CPU0. The build stops core 1's closure here and refuses a declared function
 * that does not call FM_Tasks_core before its first call. */
#ifdef __arm__
#define FM_CPU0_ONLY(function) FM_CPU0_ONLY_AT(function, __COUNTER__)
#else
#define FM_CPU0_ONLY(function) _Static_assert(1, #function)
#endif
#define FM_CPU0_ONLY_AT(function, n) FM_CPU0_ONLY_NAMED(function, n)
#define FM_CPU0_ONLY_NAMED(function, n) \
    static void (*const fm_cpu0_only_##n)(void) __attribute__((used, section(".x70mod.cpu0_only"))) = \
        (void (*)(void))(function)

/* Ordinary cached storage that core-1 code reaches (decomp/mods/CROSS_CORE.md).
 * Core 1 may reach cached storage only through one of these declarations;
 * everything else it touches is X70_SHARED. The build checks each against the
 * linked code (decomp/tools/mod_core1_code.py):
 *
 * FM_CORE1_INPUT(object, clean): CPU0 writes it and core 1 only reads it.
 *   `clean` names the CPU0 function that cleans it to memory after the writes
 *   and before the job is submitted: it calls FM_Core1Caches_drop on every path,
 *   or FM_Caches_transfer and forms the object's address. Core 1's claim (FM_Core1Caches_drop)
 *   invalidates its own copy.
 * FM_CORE1_OUTPUT(object, clean): core 1 writes it and CPU0 reads it after a
 *   join. It owns whole cache lines. `clean` names the core-1 function that cleans
 *   it before the job publishes; CPU0 invalidates its copy before reading.
 * FM_CORE1_PRIVATE(object): only core 1 reads and writes it (or each of its
 *   whole lines has one core as its only user). It owns whole cache lines.
 */
#define FM_CORE1_STORAGE_INPUT 1u
#define FM_CORE1_STORAGE_OUTPUT 2u
#define FM_CORE1_STORAGE_PRIVATE 3u
#ifdef __arm__
#define FM_CORE1_INPUT(object, clean) FM_CORE1_STORAGE_AT(object, FM_CORE1_STORAGE_INPUT, #clean, __COUNTER__)
#define FM_CORE1_OUTPUT(object, clean) FM_CORE1_STORAGE_AT(object, FM_CORE1_STORAGE_OUTPUT, #clean, __COUNTER__)
#define FM_CORE1_PRIVATE(object) FM_CORE1_STORAGE_AT(object, FM_CORE1_STORAGE_PRIVATE, "", __COUNTER__)
#else
#define FM_CORE1_INPUT(object, clean) _Static_assert(1, #object)
#define FM_CORE1_OUTPUT(object, clean) _Static_assert(1, #object)
#define FM_CORE1_PRIVATE(object) _Static_assert(1, #object)
#endif
/* The maintenance function is named, not linked: it may live in another library or be static elsewhere, and the
 * record costs no image bytes (non-allocated, like FM_CORE1_CODE). */
#define FM_CORE1_STORAGE_AT(object, kind, clean, n) FM_CORE1_STORAGE_NAMED(object, kind, clean, n)
#define FM_CORE1_STORAGE_NAMED(object, kind, clean, n) \
    static const struct { const volatile void *storage; unsigned int how; char maintenance[]; } \
        fm_core1_storage_##n __attribute__((used, aligned(4), section(".x70mod.core1_storage"))) = \
        {(const volatile void *)&(object), (kind), clean}

/* X70_SHARED storage that an SD card or NAND read writes into. It always
 * stays in the primary region: a zero-filled X70_SHARED object may spill to
 * the cache ranges, which are never SD/NAND read destinations. */
#if defined(__APPLE__)
#define X70_SHARED_READ __attribute__((section("__DATA,__x70_shared_rd")))
#else
#define X70_SHARED_READ X70_SHARED_READ_(__COUNTER__)
#define X70_SHARED_READ_(n) X70_SHARED_READ__(n)
#define X70_SHARED_READ__(n) __attribute__((section(".x70mod.shared.read." #n)))
#endif

/* A named compiler constant in unloaded metadata (a member offset, a size)
 * that walkthroughs read as inventory.constant(): a release image carries no
 * DWARF. Host checks link Mach-O, which spells a section segment,section. */
#if defined(__APPLE__)
#define FM_WALKTHROUGH_LAYOUT __attribute__((used, aligned(4), section("__DATA,__x70_owner")))
#else
#define FM_WALKTHROUGH_LAYOUT \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_owner_layout")))
#endif
#endif

#endif
