/* The descriptor's check on the host: what the loader writes is accepted, and every field and
 * every byte of the file is covered. */
#include "fm_xp5_staged_file.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY = 4096, LENGTH = 1001 };

static uint32_t memory[CAPACITY / 4];

/* As the loader does it: the padded last word, the bytes, the sum, the magic last. */
static void stage(uint32_t length)
{
    struct FM_Xp5StagedFile file = {
        .magic = FM_XP5_STAGED_FILE_MAGIC, .version = FM_XP5_STAGED_FILE_VERSION,
        .length = length, .capacity = CAPACITY, .complement = ~length,
    };
    uint8_t *bytes = (uint8_t *)memory + sizeof file;
    memset(memory, 0xee, sizeof memory);
    memset(bytes + ((length + 3) & ~3u) - 4, 0, 4);
    for (uint32_t i = 0; i < length; ++i)
        bytes[i] = (uint8_t)(i * 7 + 1);
    for (uint32_t i = 0; i < (length + 3) / 4; ++i) {
        uint32_t word;
        memcpy(&word, bytes + 4 * i, 4);
        file.sum = FM_Xp5StagedFile_sum(file.sum, word);
    }
    memcpy(memory, &file, sizeof file);
}

static enum FM_Xp5StagedFileResult check(const uint8_t **bytes, uint32_t *length)
{
    return FM_Xp5StagedFile_check(memory, CAPACITY, bytes, length);
}

int main(void)
{
    const uint8_t *bytes = 0;
    uint32_t length = 0;

    stage(LENGTH);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_OK);
    assert(bytes == (const uint8_t *)memory + 32 && length == LENGTH);
    stage(CAPACITY - 32);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_OK && length == CAPACITY - 32);
    stage(1);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_OK && length == 1);

    /* Memory nobody staged into, and memory the firmware cleared. */
    memset(memory, 0, sizeof memory);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_ABSENT);
    memset(memory, 0xff, sizeof memory);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_ABSENT);

    /* Every descriptor field. */
    for (unsigned field = 1; field < 6; ++field) {
        stage(LENGTH);
        memory[field] ^= 0x100;
        assert(check(&bytes, &length) ==
               (field == 3 ? FM_XP5_STAGED_FILE_SUM : FM_XP5_STAGED_FILE_DESCRIPTOR));
    }
    stage(LENGTH);
    memory[2] = 0;
    memory[5] = ~0u;
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_DESCRIPTOR);
    stage(LENGTH);
    memory[2] = CAPACITY - 31;
    memory[5] = ~(uint32_t)(CAPACITY - 31);
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_DESCRIPTOR);
    stage(LENGTH);
    assert(FM_Xp5StagedFile_check(memory, CAPACITY + 64, &bytes, &length) ==
           FM_XP5_STAGED_FILE_DESCRIPTOR);

    /* Every byte of the file, the padding included, and two words exchanged. */
    for (uint32_t i = 0; i < ((LENGTH + 3) & ~3u); ++i) {
        stage(LENGTH);
        ((uint8_t *)memory)[32 + i] ^= 0x40;
        assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_SUM);
    }
    stage(LENGTH);
    uint32_t first = memory[8];
    memory[8] = memory[9];
    memory[9] = first;
    assert(check(&bytes, &length) == FM_XP5_STAGED_FILE_SUM);

    puts("xp5-staged-file: ok");
    return 0;
}
