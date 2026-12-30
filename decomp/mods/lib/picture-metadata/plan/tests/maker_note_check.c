/* One LONG tag set in a FujiFilm MakerNote: inserted, updated, or refused. */
#include "fm_maker_note.h"
#include <assert.h>
#include <string.h>

/* An IFD of two entries: an ASCII one with its value after the IFD, and a LONG. */
static const unsigned char note[50] = {
    'F', 'U', 'J', 'I', 'F', 'I', 'L', 'M', 12, 0, 0, 0,
    2, 0,
    0x10, 0x00, 2, 0, 8, 0, 0, 0, 42, 0, 0, 0,
    0x10, 0x38, 4, 0, 1, 0, 0, 0, 1, 0, 1, 0,
    0, 0, 0, 0,
    'S', 'E', 'R', 'I', 'A', 'L', '!', '!',
};
static const unsigned char tagged[62] = {
    'F', 'U', 'J', 'I', 'F', 'I', 'L', 'M', 12, 0, 0, 0,
    3, 0,
    0x10, 0x00, 2, 0, 8, 0, 0, 0, 54, 0, 0, 0,
    0x03, 0x38, 4, 0, 1, 0, 0, 0, 0x10, 0, 0, 0,
    0x10, 0x38, 4, 0, 1, 0, 0, 0, 1, 0, 1, 0,
    0, 0, 0, 0,
    'S', 'E', 'R', 'I', 'A', 'L', '!', '!',
};

static void refused(unsigned int at, unsigned char value, unsigned int size)
{
    unsigned char bytes[64], before[64];
    memset(bytes, 0xa5, sizeof bytes);
    memcpy(bytes, note, sizeof note);
    bytes[at] = value;
    memcpy(before, bytes, sizeof bytes);
    assert(FM_MakerNote_setLong(bytes, size, 0x3803, 0x10) == size && !memcmp(bytes, before, sizeof bytes));
}

int main(void)
{
    unsigned char bytes[64];
    memset(bytes, 0xa5, sizeof bytes);
    memcpy(bytes, note, sizeof note);
    assert(FM_MakerNote_setLong(bytes, sizeof note, 0x3803, 0x10) == sizeof tagged);
    assert(!memcmp(bytes, tagged, sizeof tagged) && bytes[62] == 0xa5 && bytes[63] == 0xa5);
    /* An entry already there takes the value in place. */
    assert(FM_MakerNote_setLong(bytes, sizeof tagged, 0x3803, 0) == sizeof tagged && bytes[34] == 0);
    assert(FM_MakerNote_setLong(bytes, sizeof tagged, 0x3803, 0x10) == sizeof tagged && !memcmp(bytes, tagged, sizeof tagged));

    refused(0, 'X', sizeof note);       /* another maker's note */
    refused(8, 49, sizeof note);        /* an IFD past the end */
    refused(12, 200, sizeof note);      /* more entries than fit */
    refused(16, 99, sizeof note);       /* a value of unknown width */
    refused(22, 48, sizeof note);       /* a value past the end */
    refused(0, 'F', 17);                /* too short */
    return 0;
}
