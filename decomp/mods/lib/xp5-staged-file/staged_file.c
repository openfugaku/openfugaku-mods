#include "fm_xp5_staged_file.h"

enum FM_Xp5StagedFileResult FM_Xp5StagedFile_check(const void *staged, uint32_t capacity,
                                                   const uint8_t **bytes, uint32_t *length)
{
    const volatile struct FM_Xp5StagedFile *file = staged;
    const uint32_t size = file->length;
    if (file->magic != FM_XP5_STAGED_FILE_MAGIC)
        return FM_XP5_STAGED_FILE_ABSENT;
    if (file->version != FM_XP5_STAGED_FILE_VERSION || file->complement != ~size || !size ||
        capacity < sizeof *file || file->capacity != capacity || size > capacity - sizeof *file)
        return FM_XP5_STAGED_FILE_DESCRIPTOR;
    const volatile uint32_t *words = (const volatile uint32_t *)(file + 1);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < (size + 3) / 4; ++i)
        sum = FM_Xp5StagedFile_sum(sum, words[i]);
    if (sum != file->sum)
        return FM_XP5_STAGED_FILE_SUM;
    *bytes = (const uint8_t *)(file + 1);
    *length = size;
    return FM_XP5_STAGED_FILE_OK;
}
