/* The X-T4's (2.12) memory/xpp: the wiring selects it in place of ../provider.c. Session blocks
 * come from the same arena (../include/fm_xpp_session_arena.h), unchanged; a lease (FM_Memory_reserveLease) takes one slot
 * of the camera's image-buffer pool until FM_Memory_release gives it back.
 *
 * The pool, from the 2.12 image [bin]. The stock allocator (0x0219B208) takes pool 0x53 (6 MB slots), a type, a bank and,
 * last, 4 for "no other bank". It looks for a free slot from the bank's lowest one up; for types from 0x40 on, stock's
 * coded files, from the highest one down. A lease asks for bank 0 from the top, so the next photo's pictures get the
 * places they have without it. With nowait set the call never waits for a free slot and answers 0 at once. Its handle is
 * 8 bytes: u16 slot id, u8 pool, u32 pointer to the slot's entry (+0 bank tag, +4 address, +8 size). The matching give-back is 0x0219A3F0: it takes
 * the pool's counting semaphore with no timeout, so both calls are for task context only. A reservation shows in the
 * stock free-slot count (0x0219AE04) as a taken slot, so the stock gates see it. Bank 0 is
 * 74 whole slots, 0x2023A000..0x3BE3A000, mapped cacheable for the cores from the start; a slot elsewhere (layouts 6 and 7
 * have none there) is handed straight back and the request refused. Nothing here survives a layout switch: callers
 * release before leaving their job.
 *
 * RAW CONVERSION runs in layout 6 (0x0372D4E0). Its 6 MB slots are in banks 1 and 2, which the cores cannot reach: their
 * page table entries are not valid until stock switches them on for a buffer of its own [bin]. What layout 6 has in bank 0 is
 * pool 0x1B, three places of 52.9 MB for the RAFs. All leases of a conversion share the third one:
 * - Playback reads an HDR RAF's three frames into the three places itself and takes them from there again at the next CREATE,
 *   whatever the pool says (0x0392515C is not 0 then) [bin]. So no lease for those.
 * - After a conversion playback stays in layout 6 and has its canvases from 0x17F13000 on, without the allocator [bin, emu].
 *   Two parts of 6 MB in whole MB, 0x16E00000..0x17A00000, are below them.
 * - The full init (0x0219B658) at the next conversion forgets a place that was kept for good because a thread is stuck. So
 *   a place is shared only while the pool's busy list still names it, and given back only in layout 6. */
#include "memory_xpp_xt4_image_pool_target.generated.h"

#define SHARED_BYTES MEMORY_XPP_XT4_IMAGE_POOL_SHARED_SESSION_BYTES
#define FM_Memory_providerReserve arenaReserve
#define FM_Memory_providerRelease arenaRelease
#include "../include/fm_xpp_session_arena.h"
#include "../../include/fm_memory_picture.h"
#undef FM_Memory_providerReserve
#undef FM_Memory_providerRelease
struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share, int lease);
void FM_Memory_providerRelease(struct FM_MemoryBlock block);

#define POOL_ID 0x53u
#define POOL_TYPE 0x40u                 /* from the bank's highest slot down */
#define POOL_BANK 0u
#define POOL_ONLY_BANK 4u
#define POOL_BANK0_START 0x2023A000u
#define POOL_BANK0_END 0x3BE3A000u      /* the last slot's end */
/* Playback draws its frame buffers from inside slot 5 without telling the allocator. */
#define POOL_PLAYBACK_START 0x21EC5000u
#define POOL_PLAYBACK_END 0x21EEE000u
#define POOL_MAX_BYTES 0x600000u
#define POOL_RECORDS 4u
#define POOL_LAYOUT_CONVERSION 6u
#define POOL_RAF_ID 0x1Bu
#define POOL_RAF_THIRD 0x16D0B000u      /* the only one of the three places that is lent */
#define POOL_RAF_BYTES 0x34E5100u
#define POOL_RAF_PARTS 2u
#define POOL_RAF_PART(n) (0x16E00000u + (n) * POOL_MAX_BYTES)   /* whole MB, so that FM_MemoryPicture_open can map them */

struct PoolHandle {
    unsigned short id;
    unsigned char pool;
    unsigned char spare;
    unsigned int entry;
};

#ifdef FM_MEMORY_HOST_TEST
int MEMORY_POOL_ALLOCATE(unsigned char pool, unsigned char type, unsigned char bank, struct PoolHandle *handle,
                         char nowait, char banks);
void MEMORY_POOL_RELEASE(struct PoolHandle *handle);
const unsigned int *MEMORY_POOL_ENTRY(unsigned int pointer);
int MEMORY_POOL_IN_ISR(void);
unsigned int MEMORY_POOL_LAYOUT(void);
int MEMORY_POOL_HDR(void);
int MEMORY_POOL_NAMES(unsigned int address);
#else
#define MEMORY_POOL_HDR() (*(const volatile int *)0x0392515Cu != 0)
/* Is a place of bank 0 at this address on the pool's list of what is taken? Entries of 0x24 bytes: +8 bank, +0xC address. */
static int MEMORY_POOL_NAMES(unsigned int address)
{
    const volatile unsigned int *at = (const volatile unsigned int *)0x037311D8u;
    unsigned int k;
    for (k = 0; k < 0x200u && (at[0] & 0xFFFFu); ++k, at += 9)
        if (!(at[2] & 0xFFu) && at[3] == address) return 1;
    return 0;
}
#define MEMORY_POOL_LAYOUT() ((unsigned int)*(const volatile unsigned char *)0x0372D4E0u)
#define MEMORY_POOL_ALLOCATE ((int (*)(unsigned char, unsigned char, unsigned char, struct PoolHandle *, char, char))0x0219B208u)
#define MEMORY_POOL_RELEASE ((void (*)(struct PoolHandle *))0x0219A3F0u)
#define MEMORY_POOL_ENTRY(pointer) ((const unsigned int *)(uintptr_t)(pointer))
static int MEMORY_POOL_IN_ISR(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    cpsr &= 0x1Fu;
    return cpsr == 0x11u || cpsr == 0x12u;    /* FIQ, IRQ */
}
#endif

/* One record per pool block lent. The handle stays here: the stock release zeroes it. */
enum { RECORD_FREE, RECORD_CLAIMED, RECORD_HELD, RECORD_RELEASING };
static X70_SHARED struct {
    struct PoolHandle handle;
    unsigned int address;
    unsigned int state;
    unsigned int part;                  /* of the conversion's place; the handle is then not used */
} records[POOL_RECORDS];

/* The place all leases of a conversion share. `moving`: a stock call for it is under way. */
static X70_SHARED struct {
    struct PoolHandle handle;
    unsigned int base, users, moving;
} raf;

/* A part of the shared place: record n has the n-th 6 MB. The first lease takes the place, the last gives it back. */
static struct FM_MemoryBlock conversionReserve(unsigned int bytes, unsigned int alignment)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_CACHED};
    unsigned int token, record = 0, take = 0, base = 0;
    const unsigned int *entry;

    if (MEMORY_POOL_HDR()) return block;
    token = FM_Memory_providerEnter();
    while (record < POOL_RAF_PARTS && records[record].state != RECORD_FREE) ++record;
    if (record == POOL_RAF_PARTS || raf.moving || alignment > 0x1000u || (raf.users && !MEMORY_POOL_NAMES(raf.base))) {
        FM_Memory_providerLeave(token);
        return block;
    }
    records[record].state = RECORD_CLAIMED;
    if (raf.users) {
        ++raf.users;
        base = raf.base;
    } else {
        raf.moving = take = 1;
    }
    FM_Memory_providerLeave(token);

    if (take) {
        raf.handle = (struct PoolHandle){0, 0, 0, 0};
        if (MEMORY_POOL_ALLOCATE(POOL_RAF_ID, POOL_TYPE, POOL_BANK, &raf.handle, 1, POOL_ONLY_BANK)) {
            entry = raf.handle.id != 0xFFFFu && raf.handle.entry ? MEMORY_POOL_ENTRY(raf.handle.entry) : 0;
            if (entry && entry[0] == 0 && entry[1] == POOL_RAF_THIRD && entry[2] == POOL_RAF_BYTES)
                base = entry[1];
            else
                MEMORY_POOL_RELEASE(&raf.handle);
        }
    }
    token = FM_Memory_providerEnter();
    if (take) {
        raf.base = base;
        raf.users = base ? 1u : 0u;
        raf.moving = 0;
    }
    records[record].part = base ? 1u : 0u;
    records[record].address = base ? POOL_RAF_PART(record) : 0;
    records[record].state = base ? RECORD_HELD : RECORD_FREE;
    FM_Memory_providerLeave(token);
    if (base) {
        block.address = (void *)(uintptr_t)POOL_RAF_PART(record);
        block.bytes = bytes;
    }
    return block;
}

static void conversionRelease(unsigned int record)
{
    unsigned int token = FM_Memory_providerEnter(), last = --raf.users == 0;
    unsigned int ours = MEMORY_POOL_LAYOUT() == POOL_LAYOUT_CONVERSION && MEMORY_POOL_NAMES(raf.base);
    if (last) {
        raf.moving = 1;
        raf.base = 0;
    }
    FM_Memory_providerLeave(token);
    /* In another layout the handle's number means another slot, and the switch has forgotten ours. */
    if (last && ours) MEMORY_POOL_RELEASE(&raf.handle);
    token = FM_Memory_providerEnter();
    if (last) raf.moving = 0;
    records[record].part = records[record].address = 0;
    records[record].state = RECORD_FREE;
    FM_Memory_providerLeave(token);
}

/* ---- Cached memory for a conversion's passes ----
 * Playback has the image memory mapped without the cores' caches [bin, seen on a camera]: passes took 20 times as long there as on
 * a photo just taken. Stock maps single buffers of its own cached for a job and back again (0x012E8DD8 and 0x012E8DF8, both
 * through 0x01280C14: all four cores' caches cleaned and invalidated, the entries written, the TLBs dropped, under a semaphore) [bin].
 * The same here, for the photo and the parts above, while the passes run. In whole MB, inside the photo, so that no page
 * table is needed and nobody else's memory changes. Everything a pass writes it writes back itself, as for a photo just taken. */
#ifdef FM_MEMORY_HOST_TEST
int MEMORY_MAP(unsigned int address, unsigned int bytes, unsigned int flags);
unsigned int MEMORY_MAP_ENTRY(unsigned int address);
#else
#define MEMORY_MAP ((int (*)(unsigned int, unsigned int, unsigned int))0x01280C14u)
#define MEMORY_MAP_ENTRY(address) (((const volatile unsigned int *)0x0011C000u)[(address) >> 20])
#endif
#define MAP_CACHED 3u                   /* valid, writable */
#define MAP_UNCACHED 0xBu
#define MAP_MB 0x100000u
#define MAP_PLAYBACK 0x10000000u        /* image memory that is never ours: does playback still have it uncached? */

/* For a debugger or a test, since power-on. */
struct FM_MemoryPictureState {
    unsigned int opened, refused, failed, left;     /* left: not mapped back, because playback had ended */
    unsigned int first, bytes, open, parts;
} FM_MemoryPicture_state __attribute__((used));

static int cached(unsigned int address) { return (MEMORY_MAP_ENTRY(address) >> 2 & 3u) != 0; }
static int valid(unsigned int address) { return (MEMORY_MAP_ENTRY(address) & 2u) != 0; }

static int all_uncached(unsigned int at, unsigned int bytes)
{
    for (; bytes; at += MAP_MB, bytes -= MAP_MB)
        if (cached(at) || !valid(at)) return 0;
    return 1;
}

static void map(unsigned int address, unsigned int bytes, unsigned int flags)
{
    if (MEMORY_MAP(address, bytes, flags)) ++FM_MemoryPicture_state.failed;
}

static int part_held(void)
{
    unsigned int k;
    for (k = 0; k < POOL_RAF_PARTS; ++k)
        if (records[k].part) return 1;
    return 0;
}

void FM_MemoryPicture_open(const void *picture, unsigned int bytes)
{
    const unsigned int address = (unsigned int)(uintptr_t)picture;
    struct FM_MemoryPictureState *s = &FM_MemoryPicture_state;
    const unsigned int first = (address + MAP_MB - 1u) & ~(MAP_MB - 1u), end = (address + bytes) & ~(MAP_MB - 1u);
    if (s->open || MEMORY_POOL_LAYOUT() != POOL_LAYOUT_CONVERSION)
        return;
    if (address + bytes < address || address < MAP_PLAYBACK + MAP_MB || address + bytes > 0x40000000u || end <= first ||
        !all_uncached(MAP_PLAYBACK, MAP_MB) || !all_uncached(first, end - first)) {
        ++s->refused;
        return;
    }
    s->first = first;
    s->bytes = end - first;
    s->open = 1;
    ++s->opened;
    map(first, end - first, MAP_CACHED);
    s->parts = !MEMORY_POOL_HDR() && !MEMORY_POOL_NAMES(POOL_RAF_THIRD) && all_uncached(POOL_RAF_PART(0), POOL_RAF_PARTS * POOL_MAX_BYTES);
    if (s->parts) map(POOL_RAF_PART(0), POOL_RAF_PARTS * POOL_MAX_BYTES, MAP_CACHED);
}

void FM_MemoryPicture_close(void)
{
    struct FM_MemoryPictureState *s = &FM_MemoryPicture_state;
    if (!s->open)
        return;
    s->open = 0;
    /* A part that is still held has the stack of a thread that is stuck: it stays as it is. */
    if (part_held()) s->parts = 0;
    if (!cached(MAP_PLAYBACK)) {
        map(s->first, s->bytes, MAP_UNCACHED);
        if (s->parts) map(POOL_RAF_PART(0), POOL_RAF_PARTS * POOL_MAX_BYTES, MAP_UNCACHED);
    }
    /* Playback has ended meanwhile and mapped everything cached for shooting, before our calls or between them. */
    if (cached(MAP_PLAYBACK)) {
        ++s->left;
        map(s->first, s->bytes, MAP_CACHED);
        if (s->parts) map(POOL_RAF_PART(0), POOL_RAF_PARTS * POOL_MAX_BYTES, MAP_CACHED);
    }
    s->parts = 0;
}

static struct FM_MemoryBlock poolReserve(unsigned int bytes, unsigned int alignment)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_CACHED};
    unsigned int token, record = 0, at, ok = 0;
    const unsigned int *entry;

    if (bytes > POOL_MAX_BYTES || MEMORY_POOL_IN_ISR()) return block;
    if (MEMORY_POOL_LAYOUT() == POOL_LAYOUT_CONVERSION) return conversionReserve(bytes, alignment);
    token = FM_Memory_providerEnter();
    while (record < POOL_RECORDS && records[record].state != RECORD_FREE) ++record;
    if (record < POOL_RECORDS) records[record].state = RECORD_CLAIMED;
    FM_Memory_providerLeave(token);
    if (record == POOL_RECORDS) return block;

    /* The stock calls can wait on the pool's semaphore: never inside the provider lock. */
    records[record].handle = (struct PoolHandle){0, 0, 0, 0};
    /* Any slot the allocator reports as taken is either kept or handed back here, whatever its id. */
    if (MEMORY_POOL_ALLOCATE(POOL_ID, POOL_TYPE, POOL_BANK, &records[record].handle, 1, POOL_ONLY_BANK)) {
        entry = records[record].handle.id != 0xFFFFu && records[record].handle.entry
                    ? MEMORY_POOL_ENTRY(records[record].handle.entry) : 0;
        if (entry && entry[0] == 0 && entry[1] >= POOL_BANK0_START && entry[1] < POOL_BANK0_END &&
            entry[2] <= POOL_BANK0_END - entry[1] && entry[2] <= POOL_MAX_BYTES &&
            !(entry[1] < POOL_PLAYBACK_END && entry[1] + entry[2] > POOL_PLAYBACK_START)) {
            at = (entry[1] + alignment - 1u) & ~(alignment - 1u);
            ok = at >= entry[1] && at - entry[1] <= entry[2] && bytes <= entry[2] - (at - entry[1]);
            if (ok) records[record].address = at;
        }
        if (!ok) MEMORY_POOL_RELEASE(&records[record].handle);
    }
    token = FM_Memory_providerEnter();
    records[record].state = ok ? RECORD_HELD : RECORD_FREE;
    FM_Memory_providerLeave(token);
    if (ok) {
        block.address = (void *)(uintptr_t)records[record].address;
        block.bytes = bytes;
    }
    return block;
}

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes,
                                                unsigned int alignment,
                                                enum FM_MemoryShare share,
                                                int lease)
{
    if (!lease) return arenaReserve(bytes, alignment, share, 0);
    /* A slot is lent for the cores' cached use. A borrower that lets a device in between (HALATION's DSP reads its tables and
     * records there, a photo border's resize engine writes) keeps the caches right itself: every line cleaned before, none
     * touched until the device is through. */
    if (!bytes || alignment < 4 || (alignment & (alignment - 1)) || share >= FM_MEMORY_DEVICE)
        return (struct FM_MemoryBlock){0, 0, FM_MEMORY_UNCACHED};
    return poolReserve(bytes, alignment);
}

void FM_Memory_providerRelease(struct FM_MemoryBlock block)
{
    unsigned int token, record = 0;
    if (block.view == FM_MEMORY_CACHED && block.address) {
        token = FM_Memory_providerEnter();
        while (record < POOL_RECORDS &&
               !(records[record].state == RECORD_HELD && records[record].address == (uintptr_t)block.address))
            ++record;
        if (record < POOL_RECORDS) records[record].state = RECORD_RELEASING;
        FM_Memory_providerLeave(token);
        if (record < POOL_RECORDS && records[record].part) {
            conversionRelease(record);
            return;
        }
        if (record < POOL_RECORDS) {
            MEMORY_POOL_RELEASE(&records[record].handle);
            token = FM_Memory_providerEnter();
            records[record].address = 0;
            records[record].state = RECORD_FREE;
            FM_Memory_providerLeave(token);
            return;
        }
    }
    arenaRelease(block);
}
