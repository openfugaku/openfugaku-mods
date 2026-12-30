/* The look at a staged bundle on the host: a copy as the SD boot v2 loader leaves it is taken,
 * read back byte for byte and found only once; every way the copy can be wrong sends the
 * loader to the SD card, with the reason, before a byte is installed. */
#include "fm_xe5_staged_bundle.h"
#include "fm_xe5_card_bundle.h"
#include "fm_xp5_staged_file.h"
#include "x70_checksum.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    CAPACITY = 5 * FM_XE5_PAGE_SIZE, IMAGE = 6000, ZERO_AT = 1024, ZERO = 2048, WORDS = 3,
    FILE_BYTES = FM_XE5_HEADER_SIZE + IMAGE - ZERO + WORDS * FM_XE5_WORD_SIZE,
};

static _Alignas(4096) uint8_t memory[CAPACITY];
static uint8_t file[FILE_BYTES];
static uintptr_t refused = UINTPTR_MAX; /* a page that is not mapped */
static unsigned looks;

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8 * i));
}

static bool page(void *context, uintptr_t at)
{
    (void)context;
    assert(!(at & (FM_XE5_PAGE_SIZE - 1)));
    assert(at >= (uintptr_t)memory && at < (uintptr_t)memory + CAPACITY);
    ++looks;
    return at != refused;
}

/* A bundle file of the loader's version with both CRC-32 right. */
static void bundle(void)
{
    memset(file, 0, sizeof file);
    memcpy(file, "XE5M", 4);
    put32(file + 4, 3);
    put32(file + 8, 0x300000);
    put32(file + 16, IMAGE);
    put32(file + 24, WORDS);
    put32(file + 64, ZERO_AT);
    put32(file + 68, ZERO);
    for (unsigned i = FM_XE5_HEADER_SIZE; i < FILE_BYTES; ++i)
        file[i] = (uint8_t)(i * 13 + 5);
    put32(file + 20, x70_crc32(file + FM_XE5_HEADER_SIZE, IMAGE - ZERO));
    put32(file + 28, x70_crc32_update(x70_crc32(file + 32, FM_XE5_HEADER_SIZE - 32),
                                      file + FM_XE5_HEADER_SIZE + IMAGE - ZERO,
                                      WORDS * FM_XE5_WORD_SIZE));
}

/* As the SD boot v2 loader stages it. */
static void stage(uint32_t length)
{
    struct FM_Xp5StagedFile head = {
        .magic = FM_XP5_STAGED_FILE_MAGIC, .version = FM_XP5_STAGED_FILE_VERSION,
        .length = length, .capacity = CAPACITY, .complement = ~length,
    };
    memset(memory, 0xdd, sizeof memory);
    memset(memory + sizeof head + ((length + 3) & ~3u) - 4, 0, 4);
    memcpy(memory + sizeof head, file, length);
    for (uint32_t i = 0; i < (length + 3) / 4; ++i) {
        uint32_t word;
        memcpy(&word, memory + sizeof head + 4 * i, 4);
        head.sum = FM_Xp5StagedFile_sum(head.sum, word);
    }
    memcpy(memory, &head, sizeof head);
    refused = UINTPTR_MAX;
    looks = 0;
}

static void resum(void)
{
    struct FM_Xp5StagedFile head;
    memcpy(&head, memory, sizeof head);
    head.sum = 0;
    for (uint32_t i = 0; i < (head.length + 3) / 4; ++i) {
        uint32_t word;
        memcpy(&word, memory + sizeof head + 4 * i, 4);
        head.sum = FM_Xp5StagedFile_sum(head.sum, word);
    }
    memcpy(memory, &head, sizeof head);
}

static FM_Xe5StagedState state;
static FM_Xe5StagedBundle taken;

static uint32_t look(void)
{
    memset(&state, 0, sizeof state);
    memset(&taken, 0, sizeof taken);
    FM_Xe5StagedBundle_lookAt(&state, &taken, memory, CAPACITY, page, 0, 77);
    assert(state.tick == 77);
    assert((state.path == FM_XE5_PATH_STAGED) == (state.reason == FM_XE5_STAGED_TAKEN));
    assert(state.path != FM_XE5_PATH_NONE);
    if (state.path == FM_XE5_PATH_CARD)
        assert(!taken.bytes && !taken.length);
    return state.reason;
}

int main(void)
{
    static uint8_t out[FILE_BYTES + 16];
    bundle();
    assert(FM_Xe5Bundle_fileCheck(file, FILE_BYTES) == FM_XE5_FILE_OK);

    /* Taken, read in the loader's pieces, and at its end. */
    stage(FILE_BYTES);
    assert(look() == FM_XE5_STAGED_TAKEN && state.length == FILE_BYTES);
    assert(taken.bytes == memory + 32 && taken.length == FILE_BYTES);
    unsigned at = 0;
    static const unsigned pieces[] = {FM_XE5_HEADER_SIZE, ZERO_AT, 7, IMAGE - ZERO - ZERO_AT - 7,
                                      WORDS * FM_XE5_WORD_SIZE};
    for (unsigned i = 0; i < sizeof pieces / sizeof pieces[0]; ++i) {
        assert(FM_Xe5StagedBundle_read(&taken, out + at, pieces[i]) == pieces[i]);
        at += pieces[i];
    }
    assert(at == FILE_BYTES && !memcmp(out, file, FILE_BYTES));
    assert(FM_Xe5StagedBundle_read(&taken, out, 1) == 0);
    /* A read past the end gives what is left; an unaligned destination gets the same bytes. */
    taken.cursor = FILE_BYTES - 5;
    assert(FM_Xe5StagedBundle_read(&taken, out, 100) == 5 && !memcmp(out, file + FILE_BYTES - 5, 5));
    taken.cursor = 3;
    memset(out, 0, sizeof out);
    assert(FM_Xe5StagedBundle_read(&taken, out + 1, 1000) == 1000 && !memcmp(out + 1, file + 3, 1000));
    assert(!out[0] && !out[1001]);

    /* The copy is found once: the descriptor lost its magic, the bytes are as they were. */
    assert(!memcmp(memory + 32, file, FILE_BYTES));
    assert(look() == FM_XE5_STAGED_ABSENT && state.length == 0);
    /* A record that has looked does not look again. */
    stage(FILE_BYTES);
    state.path = FM_XE5_PATH_CARD;
    state.reason = FM_XE5_STAGED_SUM;
    FM_Xe5StagedBundle_lookAt(&state, &taken, memory, CAPACITY, page, 0, 99);
    assert(!looks && state.tick == 77 && state.reason == FM_XE5_STAGED_SUM);

    /* Nothing staged: memory the firmware cleared, and memory nobody wrote. */
    memset(memory, 0, sizeof memory);
    assert(look() == FM_XE5_STAGED_ABSENT);
    memset(memory, 0xa5, sizeof memory);
    assert(look() == FM_XE5_STAGED_ABSENT);

    /* A page that is not mapped: the descriptor's, or one of the file's. Nothing behind an
     * unmapped first page is read (the magic there would be taken otherwise). */
    stage(FILE_BYTES);
    refused = (uintptr_t)memory;
    assert(look() == FM_XE5_STAGED_UNMAPPED && looks == 1);
    stage(FILE_BYTES);
    refused = (uintptr_t)memory + FM_XE5_PAGE_SIZE;
    assert(look() == FM_XE5_STAGED_UNMAPPED && state.length == FILE_BYTES);
    assert(*(uint32_t *)memory == FM_XP5_STAGED_FILE_MAGIC);
    /* Only the pages the file reaches are asked for. */
    stage(FILE_BYTES);
    refused = (uintptr_t)memory + CAPACITY - FM_XE5_PAGE_SIZE;
    assert(look() == FM_XE5_STAGED_TAKEN);

    /* A length past the capacity is not believed, and no page is asked for it. */
    stage(FILE_BYTES);
    put32(memory + 8, CAPACITY);
    put32(memory + 20, ~(uint32_t)CAPACITY);
    assert(look() == FM_XE5_STAGED_DESCRIPTOR && looks == 1 && state.length == 0);
    stage(FILE_BYTES);
    put32(memory + 4, 2);
    assert(look() == FM_XE5_STAGED_DESCRIPTOR);
    stage(FILE_BYTES);
    put32(memory + 16, CAPACITY + 64);
    assert(look() == FM_XE5_STAGED_DESCRIPTOR);

    /* Stock wrote into the copy: any one byte, anywhere in the file. */
    for (unsigned i = 0; i < FILE_BYTES; i += 97) {
        stage(FILE_BYTES);
        memory[32 + i] ^= 0x04;
        assert(look() == FM_XE5_STAGED_SUM);
        assert(*(uint32_t *)memory == FM_XP5_STAGED_FILE_MAGIC);
    }
    stage(FILE_BYTES);
    memset(memory + 32 + 4096, 0, 4096);
    assert(look() == FM_XE5_STAGED_SUM);

    /* The loader staged a file faithfully that is not a good bundle: the bundle's own checks. */
    bundle();
    file[5] = 9;
    stage(FILE_BYTES);
    assert(look() == FM_XE5_STAGED_HEADER);
    bundle();
    stage(FILE_BYTES - 16);
    assert(look() == FM_XE5_STAGED_LENGTH);
    bundle();
    file[FM_XE5_HEADER_SIZE + 9] ^= 1;
    stage(FILE_BYTES);
    assert(look() == FM_XE5_STAGED_IMAGE_CRC);
    bundle();
    file[FILE_BYTES - 2] ^= 1;
    stage(FILE_BYTES);
    assert(look() == FM_XE5_STAGED_WORDS_CRC);
    /* A change that keeps the sum (two bits moved between words) is still caught by the CRC. */
    bundle();
    stage(FILE_BYTES);
    memory[32 + FM_XE5_HEADER_SIZE + 40] ^= 0x10;
    resum();
    assert(look() == FM_XE5_STAGED_IMAGE_CRC);
    /* A file too short to be a bundle. */
    bundle();
    stage(100);
    assert(look() == FM_XE5_STAGED_HEADER);

    /* After the attempt: an installed bundle stays the staged path's; anything else hands the
     * start to the SD card with the status as before the attempt, and says whether the image
     * had been written. */
    static const struct { FM_Xe5Step step; bool retry, written; } after[] = {
        {FM_XE5_INSTALLED, false, false}, {FM_XE5_HEADER, true, false},
        {FM_XE5_PAGES, true, false},      {FM_XE5_DESTINATION, true, false},
        {FM_XE5_IMAGE_READ, true, true},  {FM_XE5_INIT_FORMAT, true, true},
        {FM_XE5_STOCK_WORD, true, true},  {FM_XE5_APPLY, true, true},
    };
    for (unsigned i = 0; i < sizeof after / sizeof after[0]; ++i) {
        FM_Xe5StagedState s = {.path = FM_XE5_PATH_STAGED, .tick = 5, .length = 9};
        FM_Xe5Status status = {.attempted = 1, .step = after[i].step, .detail = 40 + i};
        assert(FM_Xe5StagedBundle_settle(&s, &status) == after[i].written);
        if (after[i].retry) {
            assert(s.path == FM_XE5_PATH_CARD && s.reason == FM_XE5_STAGED_ATTEMPT);
            assert(s.step == (uint32_t)after[i].step && s.detail == 40 + i && s.length == 9);
            assert(!status.attempted && status.step == FM_XE5_WAITING && !status.detail);
        } else {
            assert(s.path == FM_XE5_PATH_STAGED && !s.step && status.attempted);
            assert(status.step == FM_XE5_INSTALLED && status.detail == 40 + i);
        }
    }
    /* Not for the SD card's own attempt, nor before one. */
    {
        FM_Xe5StagedState s = {.path = FM_XE5_PATH_CARD, .reason = FM_XE5_STAGED_SUM};
        FM_Xe5Status status = {.attempted = 1, .step = FM_XE5_STOCK_WORD, .detail = 3};
        assert(!FM_Xe5StagedBundle_settle(&s, &status));
        assert(status.attempted && s.reason == FM_XE5_STAGED_SUM);
        s = (FM_Xe5StagedState){.path = FM_XE5_PATH_STAGED};
        status = (FM_Xe5Status){0};
        assert(!FM_Xe5StagedBundle_settle(&s, &status) && s.path == FM_XE5_PATH_STAGED);
    }

    puts("xe5-staged-bundle: ok");
    return 0;
}
