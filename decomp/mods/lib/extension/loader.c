/* The extension loader (include/fm_extension.h, ../DESIGN.md "Loader").
 *
 * One work item runs every step on the stock timer task: it reads the pack
 * directory and the image header, borrows the body's memory for the image's
 * loaded and zeroed bytes, reads the image through lib/cardio, checks it,
 * relocates, clears the zeroed storage, publishes the data and instruction
 * caches, and runs init. A body with a writable uncached alias reads through that
 * alias and only invalidates the cached lines. A body without one reads
 * through the cached pointer: stock cleans the range before the DMA, and after
 * each read the loader cleans again (keeping a CPU bounce copy) and
 * invalidates before touching the image, then cleans the relocated image
 * (never discarding dirty writes) before its instructions run. Unloading
 * withdraws the exports, runs fini until it reports stopped and nothing in
 * lib/lifetime refers into the image, then cleans the cached alias and
 * returns the memory. One extension loads or unloads at a time; SD card
 * completions schedule the next step. */
#include "fm_work.h"
#include <string.h>
#include "x70mod.h"
#include "fm_event.h"
#include "fm_cardio_events.h"
#include "fm_extension.h"
#include "fm_extension_format.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "fm_caches.h"
#include "x70_lifetime.h"
#include "x70_spare_memory.h"
#include "fm_extension_memory.h"
#include "gen/extension_target.generated.h"

/* Bodies with an uncached alias read the image through it, so the loader only
 * invalidates the cached lines; their line is 32 bytes. Bodies without one
 * (the X-T30's XP4) read and write through the cached pointer, so the loader
 * cleans that data and invalidates the instruction cache; the Cortex-A7 line
 * is 64 bytes. */
#ifdef XPP_TARGET
/* The X-T20's high alias is read-only. Both SD reads and relocations use
 * the low mapping of the executable reservation. */
#define EXTENSION_WRITE_ALIAS 0u
#else
#define EXTENSION_WRITE_ALIAS EXTENSION_UNCACHED_ALIAS
#endif
#define EXTENSION_LINE_BYTES (EXTENSION_WRITE_ALIAS ? 32u : 64u)

enum {
    CHUNK = 64 * 1024,              /* bytes per SD card read */
    DIRECTORY_BYTES = 512,          /* pack header and directory, read at once */
    RESIDENT_CHUNK = 64 * 1024,     /* resident CRC bytes per work run */
    RETRY_MS = 20,
    STOP_RETRY_MS = 100,
};

enum step { IDLE, HEADER, IMAGE_HEADER, RESIDENT, RESERVE, IMAGE, START, STOP };

struct slot {
    volatile unsigned int references;
    unsigned char status;
    signed char error;
    unsigned char *base;            /* cached alias of the image's memory */
    unsigned int capacity;          /* bytes reserved from base */
    unsigned int bytes;             /* loaded + zeroed */
    const void *exports;
    int (*fini)(void);
    unsigned int safe;              /* an FM_EXTENSION_SAFE_MAGIC image */
    volatile unsigned int kept;     /* stays loaded without references */
    unsigned int pack;              /* pack_changes when the load began */
};

static struct slot slots[FM_EXTENSION_COUNT];
static unsigned int revision;
static char pack_folder[48], pack_name[16];
/* Read while no release named its pack (FM_Extension_setDefaultPack). */
static char default_folder[sizeof pack_folder], default_name[sizeof pack_name];
static volatile unsigned int pack_changes;
static X70_SHARED struct FM_CardioJob job;
static enum step step;
static int current = -1;
static int reading;                 /* a cardio job of ours is in flight */
static struct FM_ExtensionEntry entry;
static unsigned int read_done;
static unsigned int pack_resident_crc, pack_resident_bytes;
static int resident_known;
static unsigned int resident_crc, resident_done;
/* Holds the pack directory and image header while the image size is unknown. */
static unsigned char *scratch;
#ifdef XPP_TARGET
X70_DATA_REGION_ZERO(extension_directory) static unsigned char directory_scratch[DIRECTORY_BYTES]
    __attribute__((aligned(EXTENSION_LINE_BYTES)));
#endif

extern const unsigned char __x70mod_region_start[], __x70mod_rodata_end[];
#ifdef A7_CARD_TARGET
extern const unsigned char __x70mod_data_region_start[], __x70mod_data_region_ro_end[];
#endif

static void run(void);
FM_WORK_DEFINE(loader_work, run, FM_PHASE_OVERLAYS);
FM_NOTICE_EVENT_DEFINE(FM_ExtensionChanged);

static unsigned char *image_buffer(const struct slot *slot)
{
    return (unsigned char *)((unsigned int)slot->base | EXTENSION_WRITE_ALIAS);
}

static void changed(void)
{
    ++revision;
    FM_ExtensionChanged_emit();
}

static void release_memory(struct slot *slot)
{
    if (slot->base && (slot->safe || !EXTENSION_UNCACHED_ALIAS))
        x70_spare_memory_release(image_buffer(slot));
    else if (slot->base)
        FM_ExtensionMemory_release(slot->base);
    slot->safe = 0;
    slot->base = 0;
}

static void release_scratch(void)
{
#ifndef XPP_TARGET
    if (scratch)
        x70_spare_memory_release(scratch);
#endif
    scratch = 0;
}

/* Select the directory buffer for SD transfer. Cached buffers need cache
 * maintenance before parsing each completed read. */
static unsigned char *reserve_scratch(void)
{
#ifdef XPP_TARGET
    return directory_scratch;
#else
    /* One load runs at a time. */
    FM_MEMORY_PLAN(directory, "extension/directory", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "extension",
                   EXTENSION_UNCACHED_ALIAS ? FM_PLAN_DEVICE : FM_PLAN_CACHED, DIRECTORY_BYTES, 64, 1);
    return FM_PLAN_RESERVE(directory, DIRECTORY_BYTES);
#endif
}

static void finish(int error)
{
    struct slot *slot = &slots[current];
    release_scratch();
    if (error) {
        release_memory(slot);
        slot->status = FM_EXTENSION_FAILED;
        slot->error = (signed char)error;
    }
#if FM_EXTENSION_BOOT
    /* A run-once extension has run its init, or failed (a refused init drains
     * through STOP with its error kept): unload it. */
    if ((step != STOP || slot->error) && (FM_EXTENSION_BOOT >> current & 1u))
        FM_Extension_release((enum FM_Extension)current);
#endif
    current = -1;
    step = IDLE;
    changed();
    (void)FM_Work_schedule(&loader_work);
}

/* A read's extent in whole lines. Every read lands at a line-aligned offset
 * of a buffer that owns whole lines (the directory scratch, or a slot whose
 * capacity is rounded up to a line), so the rounding stays in that buffer;
 * only the image's last chunk is a partial line. */
static unsigned int lines(unsigned int bytes)
{
    return (bytes + EXTENSION_LINE_BYTES - 1u) & ~(EXTENSION_LINE_BYTES - 1u);
}

/* Start one read into the current slot's memory; 0 started, 1 queue busy. */
static int read(void *buffer, unsigned int length, unsigned int offset)
{
#ifdef XPP_TARGET
    /* Both buffers are line-isolated. Retire dirty data before the native
     * SD task can DMA into these cached mappings. */
    FM_Caches_transfer(buffer, lines(length), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
#endif
    if (FM_Cardio_readAt(&job, pack_name[0] ? pack_folder : default_folder,
                           pack_name[0] ? pack_name : default_name, buffer, (int)length, offset) != 0)
        return 1;
    reading = 1;
    return 0;
}

/* 1 when the job ended; sets *error for a failed or short read. */
static int read_finished(unsigned int expected, int *error)
{
    if (!reading) return 1;
    if (job.state == FM_CARDIO_BUSY) return 0;
    reading = 0;
    *error = job.state != FM_CARDIO_DONE || (unsigned int)job.length != expected ? FM_EXTENSION_ERROR_CARD : 0;
    return 1;
}

/* Stock's SD driver cleans and invalidates the transfer buffer before the DMA
 * and only reads the controller status after it, so a cached-only destination
 * needs its own maintenance before the CPU reads it. X-T30 2.01: 0x0108403c
 * does at most 0x1000 bytes through 0x01124628 to
 * 0x00058c3c, whose r2=1 body at 0x00058c64 issues DCCIMVAC
 * (mcr p15,0,r0,cr7,cr14,1) by 64-byte lines with DSB before, and a longer
 * transfer calls the whole-cache walk 0x01124544; both run
 * before the transfer at 0x0108414c, and the completion at 0x01084160 only
 * calls 0x01082824 (controller status). The clean comes first so a file layer
 * that copied a partial sector through the CPU (a dirty cache line) keeps that
 * copy; the DMA itself cannot have left a dirty line because stock cleaned.
 * An uncached-alias body reads through the alias and needs nothing here. */
static void read_complete(void *buffer, unsigned int bytes)
{
    if (!EXTENSION_WRITE_ALIAS)
        FM_Caches_transfer(buffer, lines(bytes), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

/* The pack directory in scratch: picks the current extension's entry. */
static int check_pack(void)
{
    const struct FM_ExtensionPackHeader *header = (const void *)scratch;
    const struct FM_ExtensionEntry *directory = (const void *)(header + 1);
    if (header->magic != FM_EXTENSION_PACK_MAGIC || header->version != FM_EXTENSION_VERSION ||
        header->count > (DIRECTORY_BYTES - sizeof *header) / sizeof *directory ||
        x70_crc32(directory, header->count * sizeof *directory) != header->directory_crc)
        return FM_EXTENSION_ERROR_PACK;
    if ((unsigned int)current >= header->count || !directory[current].size)
        return FM_EXTENSION_ERROR_ABSENT;
    entry = directory[current];
    if (entry.size < FM_EXTENSION_HEADER_BYTES)
        return FM_EXTENSION_ERROR_PACK;
    pack_resident_crc = header->resident_crc;
    pack_resident_bytes = header->resident_bytes;
    return 0;
}

/* The image header in scratch: a trusted image needs room for its file
 * (loaded bytes and relocations) and for its loaded and zeroed bytes, lent
 * by the body while it is loaded (fm_extension_memory.h). A safe
 * image always takes one whole 64 KiB MPU aperture, because its extent must
 * stay a power of two and leaves eight bytes for the completion SVC. */
static int reserve(struct slot *slot)
{
    const struct FM_ExtensionImageHeader *header = (const void *)scratch;
    unsigned int bytes = entry.size;
    if (header->loaded > entry.size || header->zeroed > ~0u - header->loaded - (EXTENSION_LINE_BYTES - 1u))
        return FM_EXTENSION_ERROR_IMAGE;
    if (slot->safe) {
        /* The aperture is one 64 KiB reservation, so an image that could make
         * the read run past it is refused before anything is reserved or an
         * IMAGE read is submitted. */
        if (entry.size > 0x10000u)
            return FM_EXTENSION_ERROR_IMAGE;
        release_scratch();
        slot->base = x70_spare_memory_reserve_cached(0x10000, 0x10000);
        if (!slot->base)
            return FM_EXTENSION_ERROR_MEMORY;
        slot->capacity = 0x10000;
        return 0;
    }
    if (header->loaded + header->zeroed > bytes)
        bytes = header->loaded + header->zeroed;
    bytes = (bytes + EXTENSION_LINE_BYTES - 1u) & ~(EXTENSION_LINE_BYTES - 1u);
    release_scratch();
    /* For cached-only memory the size and alignment already isolate whole
     * cache lines. A body with an alias may need a dedicated image lease. */
    slot->base = EXTENSION_UNCACHED_ALIAS
        ? FM_ExtensionMemory_reserve(bytes, FM_EXTENSION_HEADER_BYTES)
        : x70_spare_memory_reserve_cached(bytes, FM_EXTENSION_HEADER_BYTES);
    if (!slot->base)
        return FM_EXTENSION_ERROR_MEMORY;
    slot->capacity = bytes;
    /* An uncached-alias body writes only through the alias from here on, so
     * retire whatever an earlier owner left in the cached lines. A cached-only
     * body already claimed clean lines from spare memory. */
    if (EXTENSION_WRITE_ALIAS)
        FM_Caches_transfer(slot->base, slot->capacity, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    return 0;
}

/* 1 when the resident CRC is known; computed a chunk per work run. */
static unsigned int resident_size(void)
{
    unsigned int total = (unsigned int)(__x70mod_rodata_end - __x70mod_region_start);
#ifdef A7_CARD_TARGET
    total += (unsigned int)__x70mod_data_region_ro_end - (unsigned int)__x70mod_data_region_start;
#endif
    return total;
}

static int resident_step(void)
{
    const unsigned char *at = __x70mod_region_start;
    unsigned int offset = resident_done;
    unsigned int end = (unsigned int)(__x70mod_rodata_end - __x70mod_region_start);
    unsigned int length;
    if (resident_known) return 1;
#ifdef A7_CARD_TARGET
    if (offset >= end) {
        offset -= end;
        at = __x70mod_data_region_start;
        end = (unsigned int)__x70mod_data_region_ro_end - (unsigned int)at;
    }
#endif
    length = end - offset < RESIDENT_CHUNK ? end - offset : RESIDENT_CHUNK;
    if (length)
        resident_crc = x70_crc32_update(resident_crc, at + offset, length);
    resident_done += length;
    resident_known = resident_done == resident_size();
    return resident_known;
}

/* Add delta to every listed word: the list gives the distance in words from
 * one to the next, seven bits a byte, low bits first. 0: a malformed list. */
static int relocate(unsigned char *image, const struct FM_ExtensionImageHeader *header, unsigned int delta)
{
    const unsigned char *at = image + header->loaded, *const list_end = image + entry.size;
    const unsigned int words = header->loaded / 4;
    unsigned int word = FM_EXTENSION_HEADER_BYTES / 4, left;
    for (left = header->relocation_count; left; --left) {
        unsigned int gap = 0, shift = 0, byte;
        do {
            if (at == list_end || shift > 21)
                return 0;
            byte = *at++;
            gap |= (byte & 127u) << shift;
            shift += 7;
        } while (byte & 128u);
        word += gap;
        if (word >= words)
            return 0;
        ((unsigned int *)image)[word] += delta;
    }
    return list_end - at < 4; /* the file ends on a word */
}

static int start(struct slot *slot)
{
    unsigned char *image = image_buffer(slot);
    const struct FM_ExtensionImageHeader *header = (const void *)image;
    unsigned int delta, end;
    int (*init)(void) = 0;
    if (x70_crc32(image, entry.size) != entry.crc)
        return FM_EXTENSION_ERROR_IMAGE;
    if ((slot->safe ? header->magic != FM_EXTENSION_SAFE_MAGIC : header->magic != FM_EXTENSION_IMAGE_MAGIC) ||
        header->version != FM_EXTENSION_IMAGE_VERSION ||
        header->identifier != (unsigned int)current || header->loaded < FM_EXTENSION_HEADER_BYTES ||
        header->loaded > entry.size ||
        header->zeroed > slot->capacity - header->loaded ||
        header->exports < FM_EXTENSION_HEADER_BYTES || header->exports >= header->loaded ||
        header->init >= header->loaded || header->fini >= header->loaded ||
        header->alignment > FM_EXTENSION_HEADER_BYTES)
        return FM_EXTENSION_ERROR_IMAGE;
    end = header->loaded;
    delta = (unsigned int)slot->base + FM_EXTENSION_HEADER_BYTES - header->link_base;
    if (!relocate(image, header, delta))
        return FM_EXTENSION_ERROR_IMAGE;
    /* The relocation list lies in the zeroed storage; it is used up now. */
    memset(image + end, 0, header->zeroed);
    slot->bytes = (end + header->zeroed + EXTENSION_LINE_BYTES - 1u) & ~(EXTENSION_LINE_BYTES - 1u);
    if (EXTENSION_WRITE_ALIAS) {
        /* The writes went through the uncached alias; drop the cached lines. */
        FM_Caches_transfer(slot->base, slot->bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    } else {
        /* The writes went through the cached pointer; write them back for the
         * instruction fetch rather than discard dirty relocations and zeroing. */
        FM_Caches_transfer(slot->base, slot->bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
    FM_Caches_invalidateCode();
    if (header->init) init = (int (*)(void))(slot->base + header->init);
    slot->fini = header->fini ? (int (*)(void))(slot->base + header->fini) : 0;
    if (init && init() < 0)
        return FM_EXTENSION_ERROR_INIT;
    slot->exports = slot->base + header->exports;
    slot->status = FM_EXTENSION_LOADED;
    slot->error = 0;
    return 0;
}

/* A safe image has no privileged exports or lifetime hooks. Its loader only
 * verifies, relocates and publishes the image extent. */
static int start_safe(struct slot *slot)
{
    unsigned char *image = image_buffer(slot);
    const struct FM_ExtensionImageHeader *header = (const void *)image;
    unsigned int delta, end;
    if (x70_crc32(image, entry.size) != entry.crc)
        return FM_EXTENSION_ERROR_IMAGE;
    if (header->magic != FM_EXTENSION_SAFE_MAGIC || header->version != FM_EXTENSION_IMAGE_VERSION ||
        header->identifier != (unsigned int)current || header->loaded < FM_EXTENSION_HEADER_BYTES ||
        header->loaded > entry.size ||
        header->zeroed > slot->capacity - header->loaded ||
        header->loaded + header->zeroed > slot->capacity - 8 ||
        header->init || header->fini ||
        header->exports < FM_EXTENSION_HEADER_BYTES || header->exports >= header->loaded ||
        header->alignment > FM_EXTENSION_HEADER_BYTES)
        return FM_EXTENSION_ERROR_IMAGE;
    end = header->loaded;
    delta = (unsigned int)slot->base + FM_EXTENSION_HEADER_BYTES - header->link_base;
    if (!relocate(image, header, delta))
        return FM_EXTENSION_ERROR_IMAGE;
    memset(image + end, 0, header->zeroed);
    slot->bytes = (end + header->zeroed + EXTENSION_LINE_BYTES - 1u) & ~(EXTENSION_LINE_BYTES - 1u);
    if (EXTENSION_WRITE_ALIAS) {
        FM_Caches_transfer(slot->base, slot->bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    } else {
        FM_Caches_transfer(slot->base, slot->bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
    FM_Caches_invalidateCode();
    slot->exports = slot->base + header->exports;
    slot->status = FM_EXTENSION_LOADED;
    slot->error = 0;
    return 0;
}

/* 1 once the image may be returned to stock. */
static int stopped(struct slot *slot)
{
    struct FM_CardioJob *active = FM_cardioActive;
    unsigned int low = (unsigned int)slot->base, address = (unsigned int)active & ~(unsigned int)EXTENSION_WRITE_ALIAS;
    if (slot->fini && slot->fini() == FM_EXTENSION_BUSY) return 0;
    slot->fini = 0;
    if (x70_lifetime_held_in(slot->base, slot->bytes)) return 0;
    if (active && address >= low && address < low + slot->bytes) return 0;
    return 1;
}

/* Whether another trusted extension waits for its load. */
static int wanted_elsewhere(const struct slot *slot)
{
    const struct slot *other;
    for (other = slots; other < slots + FM_EXTENSION_COUNT; ++other)
        if (other != slot && !other->safe && other->references &&
            other->status == FM_EXTENSION_UNLOADED)
            return 1;
    return 0;
}

/* Whether an unreferenced trusted image has to go before this one can load. */
static int kept_in_the_way(const struct slot *slot)
{
    const struct slot *other;
    for (other = slots; other < slots + FM_EXTENSION_COUNT; ++other)
        if (other != slot && !other->safe && !other->references &&
            other->status == FM_EXTENSION_LOADED)
            return 1;
    return 0;
}

/* Whether a kept image may be loaded now although nothing references it. */
static int load_ahead(const struct slot *slot)
{
    const struct slot *other;
    if (!slot->kept || slot->safe || !(pack_name[0] || default_name[0])) return 0;
    for (other = slots; other < slots + FM_EXTENSION_COUNT; ++other)
        if (other != slot && !other->safe &&
            (other->references || other->status != FM_EXTENSION_UNLOADED))
            return 0;
    return 1;
}

static void begin(void)
{
    unsigned int index;
    for (index = 0; index < FM_EXTENSION_COUNT; ++index) {
        struct slot *slot = &slots[index];
        /* A load that failed before the pack's path was known, or with another
         * one, starts again: its caller keeps the reference and only asks. */
        if (slot->references && slot->status == FM_EXTENSION_FAILED && slot->pack != pack_changes)
            slot->status = FM_EXTENSION_UNLOADED;
        if (slot->status == FM_EXTENSION_UNLOADED &&
            (slot->references ? slot->safe || !kept_in_the_way(slot) : load_ahead(slot))) {
            current = (int)index;
            slot->status = FM_EXTENSION_LOADING;
            slot->error = 0;
            slot->pack = pack_changes;
            step = HEADER;
            changed();
            return;
        }
        if (!slot->references && slot->status == FM_EXTENSION_LOADED &&
            (!slot->kept || wanted_elsewhere(slot))) {
            current = (int)index;
            slot->exports = 0;
            slot->status = FM_EXTENSION_UNLOADING;
            step = STOP;
            changed();
            return;
        }
        if (!slot->references && slot->status == FM_EXTENSION_FAILED) {
            slot->kept = 0;
            slot->status = FM_EXTENSION_UNLOADED;
            changed();
            /* A kept image earlier in the list waits while any other one is
             * failed (load_ahead): look again. */
            (void)FM_Work_schedule(&loader_work);
        }
    }
}

static void run(void)
{
    struct slot *slot;
    int error = 0;
    if (current < 0) begin();
    if (current < 0) return;
    slot = &slots[current];
    switch (step) {
    case HEADER:
        if (!pack_name[0] && !default_name[0]) { finish(FM_EXTENSION_ERROR_NO_PACK); return; }
        if (!reading) {
            if (!scratch && !(scratch = reserve_scratch())) {
                finish(FM_EXTENSION_ERROR_MEMORY);
                return;
            }
            if (read(scratch, DIRECTORY_BYTES, 0))
                (void)FM_Work_scheduleAfter(&loader_work, RETRY_MS);
            return;
        }
        /* The pack may be shorter than the directory read; accept any length. */
        if (job.state == FM_CARDIO_BUSY) return;
        reading = 0;
        if (job.state != FM_CARDIO_DONE || job.length < (int)sizeof(struct FM_ExtensionPackHeader)) {
            finish(FM_EXTENSION_ERROR_CARD);
            return;
        }
        read_complete(scratch, DIRECTORY_BYTES);
        if ((error = check_pack()) != 0) { finish(error); return; }
        step = IMAGE_HEADER;
        /* fall through */
    case IMAGE_HEADER:
        if (!reading) {
            if (read(scratch, sizeof(struct FM_ExtensionImageHeader), entry.offset))
                (void)FM_Work_scheduleAfter(&loader_work, RETRY_MS);
            return;
        }
        if (!read_finished(sizeof(struct FM_ExtensionImageHeader), &error)) return;
        if (error) { finish(error); return; }
        read_complete(scratch, sizeof(struct FM_ExtensionImageHeader));
        step = RESIDENT;
        /* fall through */
    case RESIDENT:
        if (!resident_step()) { (void)FM_Work_schedule(&loader_work); return; }
        if (resident_crc != pack_resident_crc ||
            resident_size() != pack_resident_bytes) {
            finish(FM_EXTENSION_ERROR_RESIDENT);
            return;
        }
        step = RESERVE;
        /* fall through */
    case RESERVE:
        if ((error = reserve(slot)) != 0) { finish(error); return; }
        read_done = 0;
        step = IMAGE;
        /* fall through */
    case IMAGE:
        while (read_done < entry.size) {
            unsigned int length = entry.size - read_done < CHUNK ? entry.size - read_done : CHUNK;
            if (reading) {
                if (!read_finished(length, &error)) return;
                if (error) { finish(error); return; }
                read_complete(image_buffer(slot) + read_done, length);
                read_done += length;
                continue;
            }
            if (read(image_buffer(slot) + read_done, length, entry.offset + read_done))
                (void)FM_Work_scheduleAfter(&loader_work, RETRY_MS);
            return;
        }
        step = START;
        /* fall through */
    case START:
        if ((error = slot->safe ? start_safe(slot) : start(slot)) != 0) {
            if (error == FM_EXTENSION_ERROR_INIT) {
                /* Init may have registered tasks, timers or lifetime references
                 * before refusing. Drain through STOP like an unload, so fini
                 * runs and nothing refers into the image when it is released;
                 * the FAILED status and its error are kept. */
                slot->error = (signed char)error;
                slot->status = FM_EXTENSION_UNLOADING;
                step = STOP;
                changed();
                (void)FM_Work_schedule(&loader_work);
                return;
            }
            finish(error); return;
        }
        finish(0);
        return;
    case STOP:
        if (!slot->safe && !stopped(slot)) { (void)FM_Work_scheduleAfter(&loader_work, STOP_RETRY_MS); return; }
        FM_Caches_transfer(slot->base, slot->bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_invalidateCode();
        release_memory(slot);
        slot->status = slot->error ? FM_EXTENSION_FAILED : FM_EXTENSION_UNLOADED;
        finish(0);
        return;
    case IDLE:
        return;
    }
}

static void on_job(const struct FM_CardJobCompleted *completed)
{
    if (current >= 0 && (completed->job == &job || !completed->job))
        (void)FM_Work_schedule(&loader_work);
}
FM_ON(FM_CardJobCompleted, on_job);

int FM_Extension_acquire(enum FM_Extension extension)
{
    if ((unsigned int)extension >= FM_EXTENSION_COUNT) return -1;
    if (slots[extension].safe) return FM_EXTENSION_ERROR_UNSAFE;
    __sync_add_and_fetch(&slots[extension].references, 1);
    (void)FM_Work_schedule(&loader_work);
    return 0;
}

void FM_Extension_release(enum FM_Extension extension)
{
    volatile unsigned int *references;
    unsigned int seen;
    if ((unsigned int)extension >= FM_EXTENSION_COUNT) return;
    references = &slots[extension].references;
    seen = *references;
    while (seen && !__sync_bool_compare_and_swap(references, seen, seen - 1)) seen = *references;
    (void)FM_Work_schedule(&loader_work);
}

void FM_Extension_keepLoaded(enum FM_Extension extension)
{
    if ((unsigned int)extension >= FM_EXTENSION_COUNT || slots[extension].safe) return;
    slots[extension].kept = 1;
    (void)FM_Work_schedule(&loader_work);
}

const void *FM_Extension_exports(enum FM_Extension extension)
{
    if ((unsigned int)extension >= FM_EXTENSION_COUNT) return 0;
    return slots[extension].status == FM_EXTENSION_LOADED ? slots[extension].exports : 0;
}

int FM_Extension_acquireSafe(enum FM_Extension extension)
{
    if ((unsigned int)extension >= FM_EXTENSION_COUNT) return -1;
    /* Repeated acquires on the safe path add references just like repeated
     * trusted acquires; otherwise one release could unload an image another
     * caller still holds. */
    if (slots[extension].safe) {
        __sync_add_and_fetch(&slots[extension].references, 1);
        (void)FM_Work_schedule(&loader_work);
        return 0;
    }
    if (slots[extension].status != FM_EXTENSION_UNLOADED || slots[extension].references)
        return FM_EXTENSION_ERROR_UNSAFE;
    slots[extension].safe = 1;
    __sync_add_and_fetch(&slots[extension].references, 1);
    (void)FM_Work_schedule(&loader_work);
    return 0;
}

void FM_Extension_releaseSafe(enum FM_Extension extension)
{
    if ((unsigned int)extension >= FM_EXTENSION_COUNT || !slots[extension].safe)
        return;
    FM_Extension_release(extension);
}

const void *FM_Extension_safeImage(enum FM_Extension extension, unsigned int *bytes)
{
    const struct slot *slot;
    if ((unsigned int)extension >= FM_EXTENSION_COUNT || !bytes)
        return 0;
    slot = &slots[extension];
    if (!slot->safe || slot->status != FM_EXTENSION_LOADED)
        return 0;
    *bytes = slot->bytes;
    return slot->base;
}

FM_ExtensionState FM_extensionState(void)
{
    FM_ExtensionState state;
    unsigned int index;
    state.revision = revision;
    for (index = 0; index < FM_EXTENSION_COUNT; ++index) {
        state.status[index] = slots[index].status;
        state.error[index] = slots[index].error;
    }
    return state;
}

/* "/FUJIMOD/SYSTEM/STORE/0123ABCD.EF0" -> folder "FUJIMOD\SYSTEM\STORE", name "0123ABCD.EF0". */
static int set_path(const char *path, char *folder, char *name)
{
    const char *slash = 0, *cursor;
    unsigned int length;
    if (!path || path[0] != '/') return -1;
    for (cursor = path; *cursor; ++cursor)
        if (*cursor == '/') slash = cursor;
    length = (unsigned int)(slash - path - 1);
    if (slash == path || length >= sizeof pack_folder || strlen(slash + 1) >= sizeof pack_name ||
        !slash[1])
        return -1;
    for (cursor = path + 1; cursor < slash; ++cursor)
        folder[cursor - path - 1] = *cursor == '/' ? '\\' : *cursor;
    folder[length] = 0;
    strcpy(name, slash + 1);
    __sync_add_and_fetch(&pack_changes, 1);
    (void)FM_Work_schedule(&loader_work);
    return 0;
}

int FM_Extension_setPack(const char *path)
{
    int result = set_path(path, pack_folder, pack_name);
#if FM_EXTENSION_BOOT
    unsigned int index;
    if (result == 0)
        for (index = 0; index < FM_EXTENSION_COUNT; ++index)
            if (FM_EXTENSION_BOOT >> index & 1u)
                (void)FM_Extension_acquire((enum FM_Extension)index);
#endif
    return result;
}

int FM_Extension_setDefaultPack(const char *path) { return set_path(path, default_folder, default_name); }
