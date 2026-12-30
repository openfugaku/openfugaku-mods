/* The rules of the folder supply: which characters, and when they may change. */
#include "../folder.h"
#include <assert.h>

static struct FM_PictureNamingXp5_Folder folder(unsigned int number, const char *characters)
{
    struct FM_PictureNamingXp5_Folder made = {(uint16_t)number, 1, {0}};
    for (unsigned int i = 0; i < FM_PICTURE_FOLDER_CHARACTERS; ++i)
        made.characters[i] = characters[i];
    return made;
}

int main(void)
{
    const struct FM_PictureNamingXp5_Folder usual = folder(101, "_1231"), last = folder(999, "_1231"), none = {0};
    const char *characters = 0;

    assert(FM_PictureNamingXp5_KEEP == FM_PictureNamingXp5_change("_FUJI", 0, &usual, false, &characters));
    assert(FM_PictureNamingXp5_RESTORE == FM_PictureNamingXp5_change("_0101", 0, &usual, true, &characters));
    assert(FM_PictureNamingXp5_SUPPLY == FM_PictureNamingXp5_change("_FUJI", "_0101", &none, false, &characters));
    assert(FM_PictureNamingXp5_same(characters, "_0101"));
    assert(FM_PictureNamingXp5_SUPPLY == FM_PictureNamingXp5_change("_1231", "_0101", &usual, true, &characters));
    assert(FM_PictureNamingXp5_same(characters, "_0101"));
    assert(FM_PictureNamingXp5_KEEP == FM_PictureNamingXp5_change("_0101", "_0101", &usual, true, &characters));
    /* Characters a folder cannot have. */
    assert(FM_PictureNamingXp5_KEEP == FM_PictureNamingXp5_change("_FUJI", "AB/12", &usual, false, &characters));
    assert(FM_PictureNamingXp5_RESTORE == FM_PictureNamingXp5_change("_1231", "abcde", &usual, true, &characters));
    /* Folder 999 is filled, whatever day it is. */
    assert(FM_PictureNamingXp5_KEEP == FM_PictureNamingXp5_change("_1231", "_0101", &last, true, &characters));
    assert(FM_PictureNamingXp5_SUPPLY == FM_PictureNamingXp5_change("_FUJI", "_0101", &last, false, &characters));
    assert(FM_PictureNamingXp5_same(characters, "_1231"));
    assert(FM_PictureNamingXp5_KEEP == FM_PictureNamingXp5_change("_1231", 0, &last, true, &characters));
    assert(FM_PictureNamingXp5_RESTORE == FM_PictureNamingXp5_change("_0101", 0, &last, true, &characters));

    /* A single still and the first of a series; not the ones after it. */
    assert(FM_PictureNamingXp5_mayChange(0, 0));
    assert(FM_PictureNamingXp5_mayChange(1, 0));
    assert(!FM_PictureNamingXp5_mayChange(2, 0));
    /* The first file of a movie; not a later one, and not a path asked for anything else. */
    assert(FM_PictureNamingXp5_mayChange(-1, 2));
    for (unsigned int state = 0; state < 6; ++state)
        if (state != FM_PictureNamingXp5_MOVIE_PREPARING)
            assert(!FM_PictureNamingXp5_mayChange(-1, state));

    /* A file stock has named but not created yet: 102_0101 is not on the SD card. */
    struct FM_PictureNamingXp5_Numbers numbers = {.last = folder(102, "_0101"), .last_drive = 1};
    struct FM_PictureNamingXp5_Folder created[3] = {folder(101, "_1231"), folder(102, "_0101"), folder(102, "_0101")};
    assert(FM_PictureNamingXp5_filePending(&numbers, created));
    numbers.last_drive = 2;
    assert(!FM_PictureNamingXp5_filePending(&numbers, created));
    numbers.last.file = 2;
    assert(FM_PictureNamingXp5_filePending(&numbers, created));
    created[1].file = 2;
    assert(!FM_PictureNamingXp5_filePending(&numbers, created));
    numbers.last_drive = 0;
    created[0].file = created[1].file = 9;
    assert(!FM_PictureNamingXp5_filePending(&numbers, created));
    return 0;
}
