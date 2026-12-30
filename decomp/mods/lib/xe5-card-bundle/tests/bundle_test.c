#include "fm_xe5_card_bundle.h"
#include "x70_checksum.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The image is code, three subscriber rows, zero-initialized memory and eight bytes of
 * initialized state behind it. The file leaves the zero-initialized memory out. */
enum {
    HEADER = FM_XE5_HEADER_SIZE, CODE = 16, STORED = CODE + 3 * 32, ZERO = 5000, STATE = 8,
    IMAGE = STORED + ZERO + STATE, WORD = 16, COUNT = 4, TABLE = HEADER + STORED + STATE,
    END = TABLE + WORD * COUNT, LOAD = 0x200000, SITE = 0x300000,
    OLD = 0x12345678,
    /* The X-E5's window (its target's mod_load_window_first and _end): an
     * image at LOAD may be LIMIT bytes long. */
    WINDOW_END = 0x3fc000, LIMIT = WINDOW_END - LOAD,
    /* Stock's page-table pool on the X-E5 (stock_page_pool, _bytes, _limit):
     * LOAD is its page 248. The margin is the target's mod_load_margin_pages. */
    POOL = 0x108000, POOL_PAGES = 1024, FIRST_PAGE = (LOAD - POOL) / FM_XE5_PAGE_SIZE, MARGIN = 64,
    SOFT = FIRST_PAGE - MARGIN, HARD = FIRST_PAGE - MARGIN / 2,
};

_Static_assert(sizeof(FM_Xe5Workspace) == 3584, "resident workspace budget");
_Static_assert(HEADER == 512, "the header is one sector of the file");

typedef struct {
    FM_Xe5Status status;
    FM_Xe5Workspace workspace;
    uint8_t file[HEADER + LIMIT + WORD * COUNT + 1];
    uint8_t image[LIMIT];
    uint8_t page[LIMIT];
    uint32_t stock[FM_XE5_MAX_WORDS];
    unsigned cursor, length, max_read, fail_at, fail_apply;
    unsigned image_size, table, records;
    unsigned opens, reads, closes, syncs, matches, writes, restores, destination_size;
    unsigned destinations;
    int open_error;
    unsigned init_calls, deferred, deferred_visits;
    uint32_t count;               /* stock's count of handed-out pool pages */
    unsigned page_reads, drains, ready_after; /* the image is ready at drain call ready_after */
    uintptr_t drain_entry;
    FM_Xe5Guard guard;
} Fixture;

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8 * i));
}

static uint32_t branch(unsigned i)
{
    /* Each branch goes backward to its corresponding word in the image. */
    return (i & 1 ? 0x94000000u : 0x14000000u) | 0x03fc0000u;
}

static void update_table_crc(Fixture *f)
{
    put32(f->file + 28, x70_crc32_update(x70_crc32(f->file + 32, HEADER - 32),
                                        f->file + f->table, f->records * WORD));
}

/* Write the file for the image in the fixture, stored without zero_size bytes at zero_offset. */
static void store(Fixture *f, unsigned zero_offset, unsigned zero_size)
{
    unsigned tail = f->image_size - zero_offset - zero_size;
    f->table = HEADER + zero_offset + tail;
    f->length = f->table + WORD * f->records;
    f->max_read = f->length;
    f->fail_at = f->length + 1;
    put32(f->file + 16, f->image_size);
    put32(f->file + 64, zero_offset);
    put32(f->file + 68, zero_size);
    memcpy(f->file + HEADER, f->image, zero_offset);
    memcpy(f->file + HEADER + zero_offset, f->image + zero_offset + zero_size, tail);
    put32(f->file + 20, x70_crc32(f->file + HEADER, zero_offset + tail));
    for (unsigned i = 0; i < f->records; ++i) {
        uint8_t *record = f->file + f->table + i * WORD;
        put32(record, SITE + i * 4);
        put32(record + 8, OLD + i);
        put32(record + 12, branch(i));
    }
    update_table_crc(f);
}

/* An image of image_size bytes whose last state_size bytes are initialized state. */
static void prepare_image(Fixture *f, unsigned image_size, unsigned state_size,
                          unsigned zero_offset, unsigned zero_size)
{
    memset(f, 0, sizeof *f);
    f->records = COUNT;
    f->image_size = image_size;
    f->destination_size = (image_size + FM_XE5_PAGE_SIZE - 1) & ~(unsigned)(FM_XE5_PAGE_SIZE - 1);
    f->fail_apply = COUNT;
    memcpy(f->file, "XE5M", 4);
    put32(f->file + 4, 3);
    put32(f->file + 8, LOAD);
    put32(f->file + 24, COUNT);
    for (unsigned i = 0; i < CODE; ++i)
        f->image[i] = (uint8_t)(i + 1);
    put32(f->file + 32, 4);
    put32(f->file + 36, CODE);
    for (unsigned i = 0; i < 3; ++i) {
        unsigned offset = CODE + 32 * i;
        uint8_t *row = f->image + offset;
        put32(f->file + 40 + i * 8, offset);
        put32(f->file + 44 + i * 8, 1);
        put32(row, LOAD + 4 * i);
        put32(row + 8, LOAD + image_size - 8);
        put32(row + 16, LOAD + image_size - 4);
        put32(row + 24, i + 1);
    }
    for (unsigned i = 0; i < state_size; ++i)
        f->image[image_size - state_size + i] = (uint8_t)(0xa0 + i);
    for (unsigned i = 0; i < COUNT; ++i)
        f->stock[i] = OLD + i;
    store(f, zero_offset, zero_size);
}

static void prepare(Fixture *f)
{
    prepare_image(f, IMAGE, STATE, STORED, ZERO);
}

static int open_file(void *context, int *fd)
{
    Fixture *f = context;
    assert(f->status.attempted);
    ++f->opens;
    *fd = 7;
    return f->open_error;
}

static int read_file(void *context, int fd, unsigned size, void *buffer, unsigned *done)
{
    Fixture *f = context;
    assert(fd == 7 && f->opens == 1 && !f->closes && size);
    ++f->reads;
    if (f->cursor >= f->fail_at)
        return 0x13;
    unsigned available = f->length - f->cursor;
    *done = available < size ? available : size;
    if (*done > f->max_read)
        *done = f->max_read;
    memcpy(buffer, f->file + f->cursor, *done);
    f->cursor += *done;
    return 0;
}

static int close_file(void *context, int fd)
{
    Fixture *f = context;
    assert(fd == 7);
    ++f->closes;
    return 0;
}

static void *zero_destination(void *context, uintptr_t address, unsigned page_bytes)
{
    Fixture *f = context;
    assert(address == LOAD && page_bytes == f->destination_size && !f->destinations++);
    for (unsigned i = 0; i < page_bytes; ++i)
        if (f->page[i])
            return NULL;
    return f->page;
}

static void sync_code(void *context, uintptr_t address, unsigned size)
{
    Fixture *f = context;
    assert(address == LOAD && size == f->image_size && f->closes == 1);
    /* Memory holds the whole image, the zero-initialized part included. */
    assert(!memcmp(f->page, f->image, f->image_size));
    ++f->syncs;
}

static unsigned word_index(const FM_Xe5Word *word)
{
    assert(word->site >= SITE && (word->site - SITE) % 4 == 0);
    unsigned i = (unsigned)((word->site - SITE) / 4);
    assert(i < FM_XE5_MAX_WORDS && word->target == LOAD + i * 4);
    assert(word->link == (bool)(i & 1));
    assert(word->new_word == branch(i));
    return i;
}

static bool matches(void *context, const FM_Xe5Word *word)
{
    Fixture *f = context;
    unsigned i = word_index(word);
    assert(f->syncs == 1 && !f->writes && f->matches++ == i);
    return f->stock[i] == word->old_word;
}

static bool apply(void *context, const FM_Xe5Word *word)
{
    Fixture *f = context;
    unsigned i = word_index(word);
    assert(f->matches == f->records - f->deferred && f->writes++ == i);
    assert(f->stock[i] == word->old_word);
    f->stock[i] = word->new_word;
    return i != f->fail_apply;
}

static void restore(void *context, const FM_Xe5Word *word)
{
    Fixture *f = context;
    unsigned i = word_index(word);
    if (i >= f->records - f->deferred) {
        assert(i + ++f->deferred_visits == f->records && !f->restores);
        if (f->stock[i] != word->new_word)
            return;
    } else {
        assert(i + ++f->restores == f->writes && f->stock[i] == word->new_word);
    }
    f->stock[i] = word->old_word;
}

static unsigned run_init(void *context, uintptr_t entry)
{
    Fixture *f = context;
    assert(entry == LOAD + 4 && f->writes == f->records - f->deferred && !f->restores);
    ++f->init_calls;
    return 3;
}

static uint32_t pages(void *context)
{
    Fixture *f = context;
    ++f->page_reads;
    return f->count;
}

static int drain(void *context, uintptr_t entry)
{
    Fixture *f = context;
    assert(f->status.step == FM_XE5_INSTALLED && !f->restores);
    f->drain_entry = entry;
    return ++f->drains >= f->ready_after;
}

/* The caller's window; cases narrow it. */
static FM_Xe5Window window = {LOAD, WINDOW_END, POOL, FM_XE5_PAGE_SIZE, POOL_PAGES, MARGIN};

static const FM_Xe5Ops ops = {
    open_file, read_file, close_file, zero_destination, sync_code, matches, apply, restore, run_init,
    pages, drain,
};

static void receive(Fixture *f, uint32_t uilib, uint32_t mount, uint32_t media)
{
    FM_Xe5Bundle_try(&f->status, &f->workspace, &window, uilib, mount, media, &ops, f);
}

/* A receive after the attempt, at tick `now`, with the count at `count`. */
static void watch(Fixture *f, uint32_t count, uint32_t now)
{
    f->count = count;
    FM_Xe5Bundle_watch(&f->status, &f->guard, &f->workspace, &window, &ops, f, now);
}

static bool stock_words(const Fixture *f)
{
    for (unsigned i = 0; i < COUNT; ++i)
        if (f->stock[i] != OLD + i)
            return false;
    return true;
}

static bool hook_words(const Fixture *f)
{
    for (unsigned i = 0; i < COUNT; ++i)
        if (f->stock[i] != branch(i))
            return false;
    return true;
}

static Fixture f;

static void expect_installed(unsigned reads)
{
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INSTALLED && f.syncs == 1 && f.writes == COUNT && f.init_calls == 1);
    assert(f.reads == reads && f.cursor == f.length);
}

int main(void)
{
    assert(END == HEADER + IMAGE - ZERO + WORD * COUNT);
    prepare(&f);
    assert(f.table == TABLE && f.length == END);
    receive(&f, 0, 2, 4);
    receive(&f, 1, UINT32_MAX, 4);
    receive(&f, 1, 2, 3);
    assert(!f.opens && !f.status.attempted && f.status.step == FM_XE5_WAITING);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INSTALLED && f.writes == COUNT && !f.restores);
    for (unsigned i = 0; i < COUNT; ++i)
        assert(f.stock[i] == branch(i));
    receive(&f, 1, 2, 4);
    assert(f.opens == 1 && f.closes == 1 && f.writes == COUNT && f.init_calls == 1);
    assert(f.status.detail == 3);

    /* The first record a loader with the three-sector workspace refuses at
     * the header: taken here, in a table of 216 records. */
    _Static_assert(FM_XE5_MAX_WORDS == 216 && FM_XE5_FIRST_MAX_WORDS == 88, "record bounds");
    _Static_assert(sizeof(FM_Xe5Workspace) + sizeof(FM_Xe5Status) + sizeof(FM_Xe5Times) + sizeof(FM_Xe5Guard) <=
                   FM_XE5_PAGE_SIZE, "the workspace and the loader's records fit one page");
    for (unsigned records = FM_XE5_FIRST_MAX_WORDS; records <= FM_XE5_FIRST_MAX_WORDS + 1; ++records) {
        prepare(&f);
        f.records = records;
        f.deferred = f.records - COUNT;
        put32(f.file + 76, f.deferred);
        store(&f, STORED, ZERO);
        assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_OK);
        receive(&f, 1, 2, 4);
        assert(f.status.step == FM_XE5_INSTALLED && f.writes == COUNT && f.matches == COUNT);
    }

    /* Use every byte of the resident table, then retreat from its last site. */
    prepare(&f);
    f.records = FM_XE5_MAX_WORDS;
    f.deferred = f.records - COUNT;
    put32(f.file + 76, f.deferred);
    store(&f, STORED, ZERO);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INSTALLED && f.writes == COUNT && f.matches == COUNT);
    f.stock[f.records - 1] = branch(f.records - 1);
    watch(&f, HARD, 101);
    assert(f.deferred_visits == f.deferred && f.restores == COUNT);
    assert(f.stock[f.records - 1] == OLD + f.records - 1);

    /* The final two sites belong to a later UILIB mapping. They are not
     * matched or written at install. One is still ours on retreat. */
    prepare(&f);
    f.deferred = 2;
    put32(f.file + 24, COUNT - f.deferred);
    put32(f.file + 76, f.deferred);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INSTALLED && f.writes == 2 && f.matches == 2);
    assert(f.stock[2] == OLD + 2 && f.stock[3] == OLD + 3);
    f.stock[2] = branch(2);
    f.stock[3] = OLD + 99;
    watch(&f, HARD, 101);
    assert(f.deferred_visits == 2 && f.restores == 2);
    assert(f.stock[2] == OLD + 2 && f.stock[3] == OLD + 99);

    prepare(&f);
    put32(f.file + 24, COUNT - 1);
    put32(f.file + 76, 1);
    put32(f.file + TABLE + (COUNT - 1) * WORD, SITE);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_WORD_FORMAT && !f.writes && !f.init_calls);


    prepare(&f);
    f.open_error = 0x13;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_OPEN && f.status.detail == 0x13);
    f.open_error = 0;
    receive(&f, 1, 2, 4);
    assert(f.opens == 1 && !f.reads && !f.closes && !f.writes);

    prepare(&f);
    f.max_read = 3;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INSTALLED && f.reads > 4 && f.writes == COUNT);

    const struct {
        unsigned offset;
        uint32_t value;
        FM_Xe5Step step;
    } malformed[] = {
        {0, 0, FM_XE5_HEADER},
        {4, 1, FM_XE5_HEADER},
        {4, 2, FM_XE5_HEADER},
        {4, 4, FM_XE5_HEADER},
        {64, IMAGE + 1, FM_XE5_HEADER},
        {68, ZERO + STATE + 1, FM_XE5_HEADER},
        {68, 0u - STORED, FM_XE5_HEADER},
        {68, 0xfffffff8u, FM_XE5_HEADER},
        {8, WINDOW_END, FM_XE5_HEADER},
        {8, LOAD - FM_XE5_PAGE_SIZE, FM_XE5_HEADER},
        {8, LOAD + 4, FM_XE5_HEADER},
        {16, LIMIT + 1, FM_XE5_HEADER},
        {24, COUNT + FM_XE5_MAX_WORDS, FM_XE5_HEADER},
        {76, FM_XE5_MAX_WORDS - COUNT + 1, FM_XE5_HEADER},
        {HEADER - 4, 1, FM_XE5_WORDS_CRC},
        {76, UINT32_MAX, FM_XE5_HEADER},
        {32, 1, FM_XE5_WORDS_CRC},
        {HEADER, 1, FM_XE5_IMAGE_CRC},
        {TABLE + 8, 1, FM_XE5_WORDS_CRC},
    };
    for (unsigned i = 0; i < sizeof malformed / sizeof *malformed; ++i) {
        prepare(&f);
        put32(f.file + malformed[i].offset, malformed[i].value);
        receive(&f, 1, 2, 4);
        assert(f.status.step == malformed[i].step && f.closes == 1 && !f.writes);
        if (malformed[i].step == FM_XE5_HEADER)
            assert(f.reads == 1 && !f.destinations);
    }

    /* The version 2 form of the same image: a 64-byte header, then every image byte.
     * A version 2 file shorter than this loader's header ends at the header read. */
    prepare(&f);
    put32(f.file + 4, 2);
    memmove(f.file + 64, f.image, IMAGE);
    f.length = 64 + IMAGE + WORD * COUNT;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_HEADER && f.reads == 1 && !f.destinations && !f.writes);
    prepare(&f);
    put32(f.file + 4, 2);
    f.length = 64 + 120 + WORD * COUNT;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_HEADER_READ && f.closes == 1 && !f.destinations && !f.writes);

    /* A file that stores every byte, and one whose zero-initialized memory ends the image. */
    prepare_image(&f, IMAGE, STATE, IMAGE, 0);
    assert(f.length == HEADER + IMAGE + WORD * COUNT);
    expect_installed(4);
    prepare_image(&f, IMAGE, 0, STORED, ZERO + STATE);
    assert(f.length == HEADER + STORED + WORD * COUNT);
    expect_installed(4);
    prepare(&f);
    expect_installed(5);
    /* The packer's form: both stored parts start on a sector of the file and of the image. */
    prepare_image(&f, 512 + 8192 + STATE, STATE, 512, 8192);
    assert(f.length == 512 + 512 + STATE + WORD * COUNT);
    expect_installed(5);

    /* The limit is on the memory: the whole window (0x1fc000 bytes) from a file of 696 bytes, and one
     * byte more refused. */
    prepare_image(&f, LIMIT, STATE, STORED, LIMIT - STORED - STATE);
    assert(f.length == END && f.destination_size == LIMIT);
    expect_installed(5);
    prepare_image(&f, LIMIT, STATE, STORED, LIMIT - STORED - STATE);
    put32(f.file + 16, LIMIT + 1);
    put32(f.file + 68, LIMIT + 1 - STORED - STATE);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_HEADER && f.reads == 1 && !f.destinations && !f.writes);

    /* The window is the caller's: the same files against a window that ends 1 MiB above LOAD (the
     * loader of pair C), and one that starts a page above LOAD. */
    window.end = LOAD + 0x100000;
    prepare_image(&f, 0x100000, STATE, STORED, 0x100000 - STORED - STATE);
    expect_installed(5);
    prepare_image(&f, 0x100001, STATE, STORED, 0x100001 - STORED - STATE);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_HEADER && f.reads == 1 && !f.destinations && !f.writes);
    window.end = WINDOW_END;
    window.first = LOAD + FM_XE5_PAGE_SIZE;
    prepare(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_HEADER && f.reads == 1 && !f.destinations && !f.writes);
    window.first = LOAD;
    prepare_image(&f, 0x100000 + FM_XE5_PAGE_SIZE, STATE, STORED, 0x100000 + FM_XE5_PAGE_SIZE - STORED - STATE);
    expect_installed(5);

    /* The named run moved by four bytes: same stored bytes and length, another image. */
    prepare(&f);
    put32(f.file + 64, STORED - 4);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_WORDS_CRC && !f.syncs && !f.writes);

    /* Memory that is not zero where the file stores nothing: refused before anything is read into it. */
    const unsigned dirty[] = {STORED, STORED + ZERO / 2, STORED + ZERO - 1, IMAGE, 2 * FM_XE5_PAGE_SIZE - 1};
    for (unsigned i = 0; i < sizeof dirty / sizeof *dirty; ++i) {
        prepare(&f);
        f.page[dirty[i]] = 0x5a;
        receive(&f, 1, 2, 4);
        assert(f.status.step == FM_XE5_DESTINATION && f.reads == 1 && f.closes == 1 && !f.writes);
        for (unsigned j = 0; j < 2 * FM_XE5_PAGE_SIZE; ++j)
            assert(f.page[j] == (j == dirty[i] ? 0x5a : 0));
    }

    prepare(&f);
    memset(f.file + 32, 0, 32);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INIT_FORMAT && !f.writes && !f.init_calls);

    prepare(&f);
    put32(f.file + HEADER + CODE, 0);
    put32(f.file + 20, x70_crc32(f.file + HEADER, STORED + STATE));
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_INIT_FORMAT && !f.writes && !f.init_calls);

    prepare_image(&f, LIMIT, STATE, STORED, LIMIT - STORED - STATE);
    f.page[sizeof f.page - 1] = 1;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_DESTINATION && f.reads == 1 && !f.writes);

    prepare(&f);
    f.stock[2] = 0;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_STOCK_WORD && f.status.detail == 2 && !f.writes);

    prepare(&f);
    f.fail_at = HEADER;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_IMAGE_READ && f.status.detail == 0x13);
    assert(f.closes == 1 && !f.writes);

    prepare(&f);
    f.fail_at = HEADER + STORED;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_IMAGE_READ && f.status.detail == 0x13 && f.reads == 3);
    assert(f.closes == 1 && !f.writes);

    prepare(&f);
    --f.length;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_WORDS_READ && f.closes == 1 && !f.writes);

    prepare(&f);
    ++f.length;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_FILE_END && f.closes == 1 && !f.writes);

    prepare(&f);
    put32(f.file + TABLE + 12, 0xd503201fu);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_WORD_FORMAT && !f.matches && !f.writes);

    prepare(&f);
    put32(f.file + TABLE + WORD, SITE);
    update_table_crc(&f);
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_WORD_FORMAT && f.status.detail == 1 && !f.writes);

    prepare(&f);
    f.fail_apply = 2;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_APPLY && f.status.detail == 2 && f.restores == 3 && !f.init_calls);
    for (unsigned i = 0; i < COUNT; ++i)
        assert(f.stock[i] == OLD + i);

    /* The deferred first attempt: no wait counts before the inputs hold,
     * the wait starts at the first call that sees them, and runs out after
     * exactly the delay, also across the tick counter's wrap. */
    FM_Xe5Times times = {0};
    assert(!FM_Xe5Bundle_due(&times, 0, 2, 4, 100, 10));
    assert(!FM_Xe5Bundle_due(&times, 1, UINT32_MAX, 4, 100, 10));
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 3, 100, 10));
    assert(!times.held && !times.held_tick);
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 4, 200, 10));
    assert(times.held == 1 && times.held_tick == 200);
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 4, 209, 10));
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 3, 300, 10));
    assert(FM_Xe5Bundle_due(&times, 1, 2, 4, 210, 10));
    assert(FM_Xe5Bundle_due(&times, 1, 2, 4, 211, 10) && times.held_tick == 200);
    assert(!times.open_tick && !times.read_tick);
    times = (FM_Xe5Times){0};
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 4, UINT32_MAX - 4, 10));
    assert(!FM_Xe5Bundle_due(&times, 1, 2, 4, 4, 10));
    assert(FM_Xe5Bundle_due(&times, 1, 2, 4, 5, 10));
    times = (FM_Xe5Times){0};
    assert(FM_Xe5Bundle_due(&times, 1, 2, 4, 0, 0) && times.held == 1);

    /* The pool arithmetic. */
    assert(FM_Xe5Bundle_poolPage(&window, LOAD) == 248 && FIRST_PAGE == 248);
    assert(FM_Xe5Bundle_poolPage(&window, POOL) == 0);
    assert(FM_Xe5Bundle_poolPage(&window, POOL - 1) == UINT32_MAX);
    assert(FM_Xe5Bundle_poolPage(&window, POOL + POOL_PAGES * FM_XE5_PAGE_SIZE - 1) == POOL_PAGES - 1);
    assert(FM_Xe5Bundle_poolPage(&window, POOL + POOL_PAGES * FM_XE5_PAGE_SIZE) == UINT32_MAX);
    assert(FM_Xe5Bundle_poolPage(&window, 0x504000) == 1020 && FM_Xe5Bundle_poolPage(&window, 0x390000) == 648);
    assert(!FM_Xe5Bundle_near(SOFT - 1, FIRST_PAGE, MARGIN) && FM_Xe5Bundle_near(SOFT, FIRST_PAGE, MARGIN));
    assert(FM_Xe5Bundle_near(FIRST_PAGE, FIRST_PAGE, MARGIN) && FM_Xe5Bundle_near(UINT32_MAX, FIRST_PAGE, MARGIN));
    assert(FM_Xe5Bundle_near(0, 10, MARGIN) && FM_Xe5Bundle_near(0, 0, 0) && !FM_Xe5Bundle_near(0, 1, 0));
    assert(!FM_Xe5Bundle_near(0, UINT32_MAX, UINT32_MAX - 1) && FM_Xe5Bundle_near(1, UINT32_MAX, UINT32_MAX - 1));

    /* Refused at PAGES when the count is within the margin: after the header, before the
     * destination is looked at; one page below the margin installs. */
    const uint32_t refused[] = {SOFT, SOFT + 1, FIRST_PAGE - 1, FIRST_PAGE, FIRST_PAGE + 100, UINT32_MAX};
    for (unsigned i = 0; i < sizeof refused / sizeof *refused; ++i) {
        prepare(&f);
        f.count = refused[i];
        receive(&f, 1, 2, 4);
        assert(f.status.step == FM_XE5_PAGES && f.status.detail == refused[i] && f.page_reads == 1);
        assert(f.reads == 1 && f.closes == 1 && !f.destinations && !f.writes && stock_words(&f));
    }
    prepare(&f);
    f.count = SOFT - 1;
    expect_installed(5);
    assert(f.page_reads == 1);
    /* An image outside the pool is not checked against it. */
    window.pool = LOAD + 0x10000;
    prepare(&f);
    f.count = UINT32_MAX;
    expect_installed(5);
    assert(!f.page_reads);
    watch(&f, UINT32_MAX, 1);
    assert(f.guard.state == FM_XE5_GUARD_OFF && !f.page_reads && hook_words(&f));
    /* An image that starts below the pool and reaches into it starts at its page 0: refused at any count. */
    window.pool = LOAD + FM_XE5_PAGE_SIZE;
    prepare(&f);
    f.count = 0;
    receive(&f, 1, 2, 4);
    assert(f.status.step == FM_XE5_PAGES && !f.status.detail && !f.destinations && !f.writes);
    window.pool = POOL;

    /* The ready function must be code of the image. */
    const uint32_t bad_ready[] = {2, CODE, CODE - 2, IMAGE};
    for (unsigned i = 0; i < sizeof bad_ready / sizeof *bad_ready; ++i) {
        prepare(&f);
        put32(f.file + FM_XE5_READY_OFFSET, bad_ready[i]);
        update_table_crc(&f);
        receive(&f, 1, 2, 4);
        assert(f.status.step == FM_XE5_INIT_FORMAT && !f.writes && !f.init_calls);
    }

    /* The watch: nothing before the install; then one read per call, the peak and the largest
     * rise; an image without a ready function goes back at the margin. */
    prepare(&f);
    watch(&f, 10, 1);
    assert(f.guard.state == FM_XE5_GUARD_OFF && !f.page_reads);
    f.count = 43;
    expect_installed(5);
    watch(&f, 43, 100);
    assert(f.guard.state == FM_XE5_GUARD_WATCHING && f.guard.first_page == FIRST_PAGE);
    assert(f.guard.soft == SOFT && f.guard.hard == HARD && f.guard.polls == 1 && f.guard.peak == 43);
    watch(&f, 53, 101);
    watch(&f, 50, 102); /* not a stock count; a fall is no rise */
    watch(&f, 57, 103);
    watch(&f, SOFT - 1, 104);
    assert(f.guard.polls == 5 && f.guard.peak == SOFT - 1 && f.guard.last == SOFT - 1);
    assert(f.guard.max_step == SOFT - 1 - 57 && hook_words(&f) && f.status.step == FM_XE5_INSTALLED);
    watch(&f, SOFT, 105);
    assert(f.guard.state == FM_XE5_GUARD_RETREATED && f.status.step == FM_XE5_RETREATED);
    assert(f.status.detail == SOFT && f.guard.start_count == SOFT && f.guard.start_tick == 105);
    assert(f.guard.done_count == SOFT && f.guard.done_tick == 105 && !f.guard.forced && !f.drains);
    assert(f.restores == COUNT && stock_words(&f));
    /* Taken back once: later calls read nothing and write nothing. */
    unsigned reads_before = f.page_reads;
    watch(&f, FIRST_PAGE + 5, 106);
    assert(f.page_reads == reads_before && f.restores == COUNT && f.guard.peak == SOFT);

    /* With a ready function: asked at every call from the margin on, back once it is ready. */
    prepare(&f);
    put32(f.file + FM_XE5_READY_OFFSET, 8);
    update_table_crc(&f);
    f.count = 43;
    expect_installed(5);
    f.ready_after = 3;
    watch(&f, SOFT - 1, 10);
    assert(!f.drains && f.guard.state == FM_XE5_GUARD_WATCHING);
    watch(&f, SOFT + 2, 11);
    assert(f.drains == 1 && f.drain_entry == LOAD + 8 && f.guard.state == FM_XE5_GUARD_DRAINING);
    assert(hook_words(&f) && f.status.step == FM_XE5_INSTALLED && f.guard.start_tick == 11);
    watch(&f, SOFT + 2, 12);
    assert(f.drains == 2 && hook_words(&f));
    watch(&f, SOFT + 3, 13);
    assert(f.drains == 3 && stock_words(&f) && f.status.step == FM_XE5_RETREATED);
    assert(f.guard.start_count == SOFT + 2 && f.guard.done_count == SOFT + 3 && !f.guard.forced);
    assert(f.guard.drains == 3);

    /* Not ready by half the margin: back without asking again. */
    prepare(&f);
    put32(f.file + FM_XE5_READY_OFFSET, 8);
    update_table_crc(&f);
    f.count = 43;
    expect_installed(5);
    f.ready_after = 100;
    watch(&f, SOFT, 1);
    watch(&f, HARD - 1, 2);
    assert(f.drains == 2 && hook_words(&f));
    watch(&f, HARD, 3);
    assert(f.drains == 2 && stock_words(&f) && f.guard.forced == 1 && f.status.detail == HARD);
    assert(f.guard.max_step == HARD - 1 - SOFT && f.guard.polls == 3);

    /* A count that jumps past half the margin between two calls: back at once, the image not asked. */
    prepare(&f);
    put32(f.file + FM_XE5_READY_OFFSET, 8);
    update_table_crc(&f);
    f.count = 43;
    expect_installed(5);
    watch(&f, 43, 1);
    watch(&f, FIRST_PAGE - 1, 2);
    assert(!f.drains && stock_words(&f) && f.guard.forced == 1 && f.guard.max_step == FIRST_PAGE - 44);

    /* A failed install is not watched. */
    prepare(&f);
    f.stock[2] = 0;
    receive(&f, 1, 2, 4);
    watch(&f, FIRST_PAGE, 1);
    assert(f.status.step == FM_XE5_STOCK_WORD && f.guard.state == FM_XE5_GUARD_OFF && !f.restores);

    /* The whole file in memory, before an attempt: what the loader takes
     * passes, with and without the stored zero run and deferred records. */
    prepare(&f);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_OK);
    prepare_image(&f, IMAGE, STATE, 0, 0);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_OK);
    prepare(&f);
    f.records = FM_XE5_MAX_WORDS;
    put32(f.file + 76, f.records - COUNT);
    store(&f, STORED, ZERO);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_OK);
    /* A file cut short, one byte long, and memory that holds no bundle. */
    prepare(&f);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length - 1) == FM_XE5_FILE_LENGTH);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length + 1) == FM_XE5_FILE_LENGTH);
    assert(FM_Xe5Bundle_fileCheck(f.file, HEADER - 1) == FM_XE5_FILE_HEADER);
    assert(FM_Xe5Bundle_fileCheck(f.file, HEADER) == FM_XE5_FILE_LENGTH);
    memset(f.file, 0, 8);
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_HEADER);
    /* Every byte behind the first eight is under one of the two CRC-32 or
     * decides the length: a change of any one is seen, and nothing is
     * opened, read or written to find out. */
    for (unsigned at = 8; at < END; ++at) {
        prepare(&f);
        f.file[at] ^= 0x10;
        assert(FM_Xe5Bundle_fileCheck(f.file, f.length) != FM_XE5_FILE_OK ||
               (at >= 8 && at < 16) /* the load address: the window's check, at the attempt */);
        assert(!f.opens && !f.reads && !f.destinations && !f.writes);
    }
    prepare(&f);
    f.file[HEADER + 3] ^= 1;
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_IMAGE_CRC);
    prepare(&f);
    f.file[f.table + 9] ^= 1;
    assert(FM_Xe5Bundle_fileCheck(f.file, f.length) == FM_XE5_FILE_WORDS_CRC);

    puts("69 bundle scenarios passed");
    return 0;
}
