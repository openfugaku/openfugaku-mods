/* Reading a file in parts decides as reading it in whole sectors: every file
 * of two sectors whose parts are each in both texts, in one, or in none. */
#include <assert.h>
#include <stdio.h>
#include "../../exr2/medium/rules.h"

enum { PART = FM_CARDIO_CONTENT_PART, PARTS = 2 * FM_CARDIO_SECTOR / PART, BYTES = PARTS * PART };
_Static_assert(FM_CARDIO_SECTOR % FM_CARDIO_CONTENT_PART == 0, "a sector is whole parts");
static char file[BYTES], data[BYTES], previous[BYTES];

/* The rule in the comment of rules.h, on the whole file. */
static bool cut_off_save(const struct FM_CardioFileContent *content, unsigned int bytes)
{
    unsigned int from = 0;
    while (from < bytes) {
        const unsigned int count = bytes - from < FM_CARDIO_SECTOR ? bytes - from : FM_CARDIO_SECTOR;
        if (from + count > content->length || memcmp(file + from, data + from, count)) break;
        from += count;
    }
    return from == bytes || (bytes <= content->previous_length && !memcmp(file + from, previous + from, bytes - from));
}

static bool in_parts(const struct FM_CardioFileContent *content, unsigned int bytes)
{
    struct FM_CardioContentScan scan = {0};
    char part[PART];
    while (scan.offset < bytes) {
        const unsigned int left = bytes - scan.offset, count = left < PART ? left : PART;
        memcpy(part, file + scan.offset, count);
        if (!FM_CardioContent_accepts(&scan, content, part, count)) return false;
    }
    return true;
}

int main(void)
{
    static const unsigned int lengths[] = {BYTES, BYTES - 1, BYTES - PART, FM_CARDIO_SECTOR + 5, FM_CARDIO_SECTOR, 7};
    enum { LENGTHS = sizeof lengths / sizeof *lengths, KINDS = 5 };
    unsigned int files = 1, accepted = 0, refused = 0;
    for (int i = 0; i < PARTS; i++) files *= KINDS;
    for (unsigned int n = 0; n < files; n++) {
        for (unsigned int i = 0, rest = n; i < PARTS; i++, rest /= KINDS) {
            static const char kinds[KINDS][4] = {"sss", "nno", "ono", "xno", "xss"};    /* file, data, previous */
            /* Only the last byte of a part differs. */
            const unsigned int last = (i + 1) * PART - 1;
            file[last] = kinds[rest % KINDS][0];
            data[last] = kinds[rest % KINDS][1];
            previous[last] = kinds[rest % KINDS][2];
        }
        for (unsigned int k = 0; k < LENGTHS * LENGTHS * LENGTHS; k++) {
            const struct FM_CardioFileContent content = {
                .data = data, .previous = previous, .length = lengths[k % LENGTHS],
                .previous_length = lengths[k / LENGTHS % LENGTHS]};
            const unsigned int bytes = lengths[k / LENGTHS / LENGTHS];
            const bool expected = cut_off_save(&content, bytes);
            assert(in_parts(&content, bytes) == expected);
            if (expected) accepted++;
            else refused++;
        }
    }
    assert(accepted && refused);
    printf("accepted %u, refused %u\n", accepted, refused);
    return 0;
}
