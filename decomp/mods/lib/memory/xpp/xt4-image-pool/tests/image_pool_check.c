#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "target/fm_memory_provider.h"

/* The stock image pool, as a fake: 8 slots whose entries (bank tag, address, size) sit in a table the provider reaches
 * through fake_entry, with a free bit, a call count and a switch that makes the pool refuse. Slots are looked for as stock does:
 * from the lowest up for a type below 0x40, from the highest down for the others. */
struct PoolHandle {
    unsigned short id;
    unsigned char pool;
    unsigned char spare;
    unsigned int entry;
};

#define SLOTS 8
static unsigned int table[SLOTS][3];
static int taken[SLOTS];
static int refuse, allocates, releases, isr;
static unsigned int layout;
static int hdr, forgotten;
static char last_nowait;
static unsigned char last_pool, last_type, last_bank;
static char last_banks;

static void slot(int index, unsigned tag, unsigned address, unsigned size)
{
    table[index][0] = tag;
    table[index][1] = address;
    table[index][2] = size;
}

const unsigned int *fake_entry(unsigned int pointer) { return table[pointer - 1]; }
int fake_isr(void) { return isr; }
unsigned int fake_layout(void) { return layout; }
int fake_hdr(void) { return hdr; }

/* The page table, an entry a MB: valid, writable, and cached or not. */
static unsigned int entries[1024], maps, map_fails, ends_at;
unsigned int fake_entry_of(unsigned int address) { return entries[address >> 20]; }
int fake_map(unsigned int address, unsigned int bytes, unsigned int flags)
{
    unsigned int k;
    assert(!(address & 0xFFFFFu) && !(bytes & 0xFFFFFu) && bytes && (flags == 3 || flags == 0xB));
    ++maps;
    if (map_fails) return -17;
    if (ends_at == maps)                                    /* playback ends while the call waits for its turn */
        for (k = 0; k < 1024; ++k) entries[k] = 0xC16u;
    for (k = address >> 20; k < (address + bytes) >> 20; ++k) entries[k] = flags == 3 ? 0xC16u : 0xC12u;
    return 0;
}

int fake_names(unsigned int address)
{
    int i;
    for (i = 0; i < SLOTS; ++i)
        if (taken[i] && table[i][1] == address) return !forgotten;
    return 0;
}

int fake_allocate(unsigned char pool, unsigned char type, unsigned char bank, struct PoolHandle *handle,
                  char nowait, char banks)
{
    int k, i;
    ++allocates;
    last_pool = pool, last_type = type, last_bank = bank, last_nowait = nowait, last_banks = banks;
    if (refuse || handle->id) return 0;
    for (k = 0; k < SLOTS; ++k)
        if (!taken[i = type < 0x40 ? k : SLOTS - 1 - k]) {
            taken[i] = 1;
            handle->id = (unsigned short)(i + 1);
            handle->pool = pool;
            handle->entry = (unsigned int)(i + 1);
            return 1;
        }
    return 0;
}

void fake_release(struct PoolHandle *handle)
{
    ++releases;
    if (handle->id) taken[handle->id - 1] = 0;
    memset(handle, 0, sizeof *handle);
}

static int free_slots(void)
{
    int i, n = 0;
    for (i = 0; i < SLOTS; ++i) n += !taken[i];
    return n;
}

static void setup(void)
{
    int i;
    memset(taken, 0, sizeof taken);
    refuse = allocates = releases = isr = 0;
    for (i = 0; i < SLOTS; ++i) slot(i, 0, 0x2023A000u + 0x600000u * (unsigned)i, 0x600000u);
    slot(1, 1, 0x47795000u, 0x600000u);                     /* bank 1: unmapped */
    slot(2, 0, 0x3BE3A000u, 0x600000u);                     /* past bank 0 */
    slot(3, 0, 0x21EC5000u - 0x1000u, 0x600000u);           /* overlaps playback's frames */
    slot(4, 0, 0x2023A000u + 0x600000u * 4u, 0x400000u);    /* a short slot */
    slot(5, 0, 0x3B83B000u, 0x600000u);                     /* ends past bank 0 */
    slot(SLOTS - 1, 0, 0x3B83A000u, 0x600000u);             /* bank 0's last */
}

static void pool_blocks(void)
{
    struct FM_MemoryBlock first, second, none;
    struct FM_MemoryAvailability arena;
    int i;
    setup();
    assert(FM_Memory_providerAvailable(&arena));
    /* The highest slot first, and all of it; the next one down that is no good is refused and given back. */
    first = FM_Memory_providerReserve(0x600000u, 64, FM_MEMORY_OTHER_CORE, 1);
    assert(first.address == (void *)0x3B83A000u && first.bytes == 0x600000u && first.view == FM_MEMORY_CACHED);
    assert(last_pool == 0x53 && last_type == 0x40 && last_bank == 0 && last_banks == 4 && last_nowait == 1);
    assert(free_slots() == SLOTS - 1 && releases == 0);
    second = FM_Memory_providerReserve(0x500000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(second.address == (void *)(0x2023A000u + 0x600000u * 6u) && free_slots() == SLOTS - 2);
    for (i = 5; i > 0; --i) {                               /* each of the bad ones */
        struct FM_MemoryBlock bad = FM_Memory_providerReserve(0x500000u, 64, FM_MEMORY_PRIVATE, 1);
        assert(!bad.address && bad.bytes == 0 && !taken[i]);
        assert(allocates == 8 - i && releases == 6 - i && free_slots() == SLOTS - 2 - (5 - i));
        taken[i] = 1;
    }
    for (i = 5; i > 0; --i) taken[i] = 0;
    FM_Memory_providerRelease(second);
    assert(free_slots() == SLOTS - 1 && releases == 6);
    /* The arena was not touched by either. */
    {
        struct FM_MemoryAvailability a;
        assert(FM_Memory_providerAvailable(&a) && a.free_bytes == arena.free_bytes);
    }
    /* Release gives the slot back, and a second release does nothing. */
    FM_Memory_providerRelease(first);
    assert(free_slots() == SLOTS && releases == 7);
    FM_Memory_providerRelease(first);
    assert(releases == 7 && free_slots() == SLOTS);
    /* Another pass after it, with a block of its own size (photo borders: 1.0 to 1.7 MB and four stacks). */
    for (i = 0; i < 2; ++i) {
        unsigned int bytes = (i ? 1700000u : 1000000u) + 4u * 8192u;
        second = FM_Memory_providerReserve((bytes + 63u) & ~63u, 64, FM_MEMORY_OTHER_CORE, 1);
        assert(second.address == first.address && second.bytes == ((bytes + 63u) & ~63u) && free_slots() == SLOTS - 1);
        FM_Memory_providerRelease(second);
        assert(free_slots() == SLOTS);
    }
    assert(releases == 9);
    /* Not a pool block, not an arena block: ignored. */
    none = (struct FM_MemoryBlock){(void *)0x2023A000u, 0x100000u, FM_MEMORY_CACHED};
    FM_Memory_providerRelease(none);
    assert(releases == 9);
}

static void checks(void)
{
    struct FM_MemoryBlock block, other;
    setup();
    slot(1, 0, 0x2023A000u + 0x600000u, 0x600000u);          /* make every slot good again */
    slot(2, 0, 0x2023A000u + 0x600000u * 2u, 0x600000u);
    slot(3, 0, 0x2023A000u + 0x600000u * 3u, 0x600000u);
    slot(4, 0, 0x2023A000u + 0x600000u * 4u, 0x400000u);
    slot(5, 0, 0x2023A000u + 0x600000u * 5u, 0x600000u);
    /* Too big for the pool, device share, bad size or alignment: refused before any stock call. */
    assert(!FM_Memory_providerReserve(0x600001u, 64, FM_MEMORY_PRIVATE, 1).address);
    assert(!FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_DEVICE, 1).address);
    assert(!FM_Memory_providerReserve(0, 64, FM_MEMORY_PRIVATE, 1).address);
    assert(!FM_Memory_providerReserve(0x100000u, 48, FM_MEMORY_PRIVATE, 1).address);
    assert(allocates == 0);
    /* ISR: refused, no stock call. */
    isr = 1;
    assert(!FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 1).address && allocates == 0);
    isr = 0;
    /* Two reserves give two slots, both bank 0. */
    block = FM_Memory_providerReserve(0x500000u, 4096, FM_MEMORY_PRIVATE, 1);
    other = FM_Memory_providerReserve(0x500000u, 4096, FM_MEMORY_PRIVATE, 1);
    assert(block.address && other.address && block.address != other.address);
    assert(free_slots() == SLOTS - 2);
    /* A short slot cannot hold 6 MB; with only it free, the request is refused and the slot is back. */
    FM_Memory_providerRelease(block);
    FM_Memory_providerRelease(other);
    assert(free_slots() == SLOTS);
    {
        int i;
        for (i = 0; i < SLOTS; ++i) if (i != 4) taken[i] = 1;
        assert(!FM_Memory_providerReserve(0x500000u, 64, FM_MEMORY_PRIVATE, 1).address);
        assert(!taken[4] && releases == 2 + 1);
        for (i = 0; i < SLOTS; ++i) taken[i] = 0;
    }
    /* The pool says no: refusal, nothing to release. */
    refuse = 1;
    releases = 0;
    assert(!FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 1).address && releases == 0);
    refuse = 0;
    /* Only four records: a fifth reserve is refused without a stock call, a release frees a record. */
    {
        struct FM_MemoryBlock held[4];
        int i, before;
        for (i = 0; i < 4; ++i) {
            held[i] = FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 1);
            assert(held[i].address);
        }
        before = allocates;
        assert(!FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 1).address && allocates == before);
        FM_Memory_providerRelease(held[2]);
        assert(FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 1).address);
    }
}

#include "../../../include/fm_memory_picture.h"
extern struct { unsigned int opened, refused, failed, left, first, bytes, open, parts; } FM_MemoryPicture_state;

static void open_at(unsigned int address, unsigned int bytes) { FM_MemoryPicture_open((const void *)(uintptr_t)address, bytes); }

static int cached_count(void)
{
    int k, n = 0;
    for (k = 0; k < 1024; ++k) n += entries[k] == 0xC16u;
    return n;
}

/* The photo and the parts are cached while the passes run, whole MB inside them only, and only in a conversion. */
static void picture(void)
{
    const unsigned int at = 0x1A1F1000u, bytes = 0x3180000u;
    unsigned int k;
    for (k = 0; k < 1024; ++k) entries[k] = 0xC12u;
    layout = 0;
    open_at(at, bytes);
    FM_MemoryPicture_close();
    assert(maps == 0 && !FM_MemoryPicture_state.refused);
    layout = 6;
    open_at(at, bytes);
    assert(maps == 2 && FM_MemoryPicture_state.open);
    for (k = 0; k < 1024; ++k)
        assert((entries[k] == 0xC16u) == ((k >= 0x1A2u && k < 0x1D3u) || (k >= 0x16Eu && k < 0x17Au)));
    open_at(at, bytes);                       /* not twice */
    assert(maps == 2);
    FM_MemoryPicture_close();
    assert(maps == 4 && cached_count() == 0);
    FM_MemoryPicture_close();
    assert(maps == 4);
    /* An HDR RAF: its frames' memory is left alone. */
    hdr = 1;
    open_at(at, bytes);
    assert(maps == 5 && entries[0x16E] == 0xC12u && entries[0x1A2] == 0xC16u);
    FM_MemoryPicture_close();
    assert(maps == 6 && cached_count() == 0);
    hdr = 0;
    /* Playback ends while the passes run, or between the checks of close: everything is cached again, and stays so. */
    for (k = 0; k < 3; ++k) {
        unsigned int j, before;
        for (j = 0; j < 1024; ++j) entries[j] = 0xC12u;
        open_at(at, bytes);
        before = maps;
        if (k) ends_at = maps + k;
        else for (j = 0; j < 1024; ++j) entries[j] = 0xC16u;
        FM_MemoryPicture_close();
        assert(cached_count() == 1024 && FM_MemoryPicture_state.left == k + 1 && maps == before + (k ? 4 : 2));
    }
    ends_at = 0;
    /* The third place is in stock's use, or a stuck thread's part is held: the parts are left as they are. */
    for (k = 0; k < 1024; ++k) entries[k] = 0xC12u;
    slot(2, 0, 0x16D0B000u, 0x34E5100u);
    taken[2] = 1;
    open_at(at, bytes);
    assert(cached_count() == 0x1D3 - 0x1A2);
    FM_MemoryPicture_close();
    taken[2] = 0;
    assert(cached_count() == 0);
    {
        struct FM_MemoryBlock stuck;
        open_at(at, bytes);
        stuck = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
        assert(stuck.address);
        FM_MemoryPicture_close();
        assert(cached_count() == 12 && entries[0x16E] == 0xC16u);
        FM_Memory_providerRelease(stuck);
        for (k = 0; k < 1024; ++k) entries[k] = 0xC12u;
    }
    /* Cached already, partly cached, not valid, too small, outside: nothing is done. */
    maps = 0;
    entries[0x100] = 0xC16u;
    open_at(at, bytes);
    entries[0x100] = 0xC12u;
    entries[0x1B0] = 0xC16u;
    open_at(at, bytes);
    entries[0x1B0] = 0;
    open_at(at, bytes);
    entries[0x1B0] = 0xC12u;
    open_at(at, 0x10000u);
    open_at(0x3FF00000u, 0x200000u);
    open_at(0x0FF00000u, 0x200000u);
    open_at(0xFFF00000u, 0x200000u);
    assert(maps == 0 && FM_MemoryPicture_state.refused == 7 && !FM_MemoryPicture_state.open);
    /* Stock refuses: counted, and the passes run as slowly as before. */
    map_fails = 1;
    open_at(at, bytes);
    FM_MemoryPicture_close();
    assert(FM_MemoryPicture_state.failed == 4 && cached_count() == 0);
    map_fails = 0;
    layout = 0;
}

/* RAW CONVERSION: up to two leases share the third of the places for RAFs, a part each. */
static void conversion(void)
{
    struct FM_MemoryBlock held[2], none;
    int i, before;
    setup();
    for (i = 0; i < SLOTS; ++i) taken[i] = i > 2;
    for (i = 0; i < 3; ++i) slot(i, 0, 0x1033F000u + 0x34E6000u * (unsigned)i, 0x34E5100u);
    layout = 6;
    assert(!FM_Memory_providerReserve(0x600001u, 64, FM_MEMORY_PRIVATE, 1).address && allocates == 0);
    assert(!FM_Memory_providerReserve(0x1000u, 0x2000u, FM_MEMORY_PRIVATE, 1).address && allocates == 0);
    /* An HDR RAF: the frames stay in their places although the pool calls them free. */
    hdr = 1;
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && allocates == 0);
    hdr = 0;
    for (i = 0; i < 2; ++i) {
        held[i] = FM_Memory_providerReserve(0x600000u, 4096, FM_MEMORY_OTHER_CORE, 1);
        assert(held[i].address == (void *)(uintptr_t)(0x16E00000u + 0x600000u * (unsigned)i) && held[i].bytes == 0x600000u);
        assert((uintptr_t)held[i].address + held[i].bytes <= 0x17F13000u);     /* playback's canvases */
        assert(held[i].view == FM_MEMORY_CACHED && allocates == 1 && taken[2] && !taken[1]);
    }
    assert(last_pool == 0x1B && last_type == 0x40 && last_bank == 0 && last_banks == 4 && last_nowait == 1);
    none = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(!none.address && allocates == 1);
    /* The place goes back with the last part, whatever the order; a freed part is lent again. */
    FM_Memory_providerRelease(held[0]);
    FM_Memory_providerRelease(held[0]);
    assert(releases == 0 && taken[2]);
    held[0] = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(held[0].address == (void *)0x16E00000u && allocates == 1);
    FM_Memory_providerRelease(held[1]);
    assert(releases == 0);
    FM_Memory_providerRelease(held[0]);
    assert(releases == 1 && !taken[2]);
    /* The third is taken, so stock would give a lower one: refused, and nothing stays taken. */
    taken[2] = 1;
    before = releases;
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && releases == before + 1 && !taken[1]);
    taken[0] = taken[1] = 1;
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && releases == before + 1);
    /* An entry that is none of them. */
    taken[0] = taken[1] = taken[2] = 0;
    slot(2, 1, 0x16D0B000u, 0x34E5100u);
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && releases == before + 2 && !taken[2]);
    slot(2, 0, 0x16D0B000u, 0x600000u);
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && releases == before + 3 && !taken[2]);
    slot(2, 0, 0x16D0B000u, 0x34E5100u);
    /* A part kept over the next conversion's init, which forgets the place: no more parts, and no stock release. */
    held[0] = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(held[0].address);
    before = allocates, i = releases;
    forgotten = 1;
    assert(!FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1).address && allocates == before);
    FM_Memory_providerRelease(held[0]);
    assert(releases == i);
    forgotten = taken[2] = 0;
    /* Given back when the layout has changed: only our record goes. */
    held[0] = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(held[0].address && allocates == before + 1);
    layout = 0;
    FM_Memory_providerRelease(held[0]);
    assert(releases == i);
    layout = 6, taken[2] = 0;
    held[0] = FM_Memory_providerReserve(0x1000u, 64, FM_MEMORY_PRIVATE, 1);
    assert(held[0].address);
    FM_Memory_providerRelease(held[0]);
    assert(releases == i + 1 && !taken[2]);
}

/* Session blocks come from the arena exactly as in the xpp provider, and never from the pool. */
static void arena_routing(void)
{
    struct FM_MemoryBlock a, d;
    struct FM_MemoryAvailability free_now;
    setup();
    a = FM_Memory_providerReserve(100, 16, FM_MEMORY_PRIVATE, 0);
    d = FM_Memory_providerReserve(100, 16, FM_MEMORY_DEVICE, 0);
    assert(a.address && d.address && a.view == FM_MEMORY_CACHED && d.view == FM_MEMORY_UNCACHED);
    assert(allocates == 0);
    assert(FM_Memory_providerHolds(d) && !FM_Memory_providerHolds(a));
    assert(!FM_Memory_providerReserve(4096, 4, FM_MEMORY_PRIVATE, 0).address);   /* arena full: refused, no pool */
    assert(!FM_Memory_providerReserve(0x100000u, 64, FM_MEMORY_PRIVATE, 0).address);
    assert(allocates == 0);
    FM_Memory_providerRelease(a);                           /* arena block: no stock release */
    FM_Memory_providerRelease(d);
    assert(releases == 0 && !FM_Memory_providerHolds(d));
    assert(FM_Memory_providerAvailable(&free_now) && free_now.free_bytes < 4096u);
}

int main(void)
{
    arena_routing();
    pool_blocks();
    conversion();
    picture();
    layout = 0;
    checks();                                               /* keeps its last leases */
    return 0;
}
