#pragma once
/* The rules of the X-Processor 5 folder supply. Pure; host tested. */
#include <stdbool.h>
#include <stdint.h>

#include "../include/fm_picture_naming.h"

/* A folder and the highest file number in it, as stock keeps them. */
struct FM_PictureNamingXp5_Folder {
    uint16_t number, file;                              /* number 0: no folder yet */
    char characters[FM_PICTURE_FOLDER_CHARACTERS];
};

/* Stock's picture numbers: the file it named last and the characters of the next one. */
struct FM_PictureNamingXp5_Numbers {
    struct FM_PictureNamingXp5_Folder last;
    char file_name[6];
    uint32_t continuous;                                /* FRAME NO. */
    uint16_t drives_present, last_drive;                /* bits; last_drive 0: named on no SD card inserted now */
};
_Static_assert(sizeof(struct FM_PictureNamingXp5_Folder) == 10 && sizeof(struct FM_PictureNamingXp5_Numbers) == 24,
               "stock's records");

enum FM_PictureNamingXp5_Change {
    FM_PictureNamingXp5_KEEP,
    FM_PictureNamingXp5_SUPPLY,
    FM_PictureNamingXp5_RESTORE                         /* back to the characters stock had */
};

enum { FM_PictureNamingXp5_LAST_FOLDER = 999, FM_PictureNamingXp5_MOVIE_PREPARING = 2 };

/* Whether the characters may change for the file about to be named. The pictures of one series and the files of one
 * movie stay in one folder, also when midnight falls between them.
 * series: a still's number in its series (0 for a single picture), or negative when no still is being named.
 * movie: the state of stock's movie recorder. It is preparing when it names the first file, and past that until the
 * movie has ended. */
static inline bool FM_PictureNamingXp5_mayChange(int series, unsigned int movie)
{
    if (movie > FM_PictureNamingXp5_MOVIE_PREPARING)
        return false;
    return series >= 0 ? series <= 1 : movie == FM_PictureNamingXp5_MOVIE_PREPARING;
}

/* Stock names a file, takes the name into its numbers and leaves the creating to another task. Until that has happened
 * the new folder counts nowhere else: other characters then would give its number, or the name, a second time.
 * created: the file created last on each drive. */
static inline bool FM_PictureNamingXp5_filePending(const struct FM_PictureNamingXp5_Numbers *numbers,
                                                   const struct FM_PictureNamingXp5_Folder *created)
{
    if (!numbers->last_drive)
        return false;
    const struct FM_PictureNamingXp5_Folder *there = &created[numbers->last_drive >> 1];
    return there->number != numbers->last.number || there->file != numbers->last.file;
}

static inline bool FM_PictureNamingXp5_same(const char *a, const char *b)
{
    bool same = true;
    for (unsigned int i = 0; i < FM_PICTURE_FOLDER_CHARACTERS; ++i)
        same &= a[i] == b[i];
    return same;
}

/* requested: what the feature asks for, null when it asks for nothing. Stock starts a new folder when the characters
 * differ from the newest folder's, and refuses the picture when no number is left. So folder 999 is filled as it is:
 * *characters then points to that folder's own. */
static inline enum FM_PictureNamingXp5_Change
FM_PictureNamingXp5_change(const char *current, const char *requested, const struct FM_PictureNamingXp5_Folder *newest,
                           bool supplied, const char **characters)
{
    /* Stock has counted room and taken the picture: with its own characters back it would find no number for it. */
    const bool filling = newest->number == FM_PictureNamingXp5_LAST_FOLDER &&
                         FM_PictureNamingXp5_same(current, newest->characters);
    const enum FM_PictureNamingXp5_Change none =
        supplied && !filling ? FM_PictureNamingXp5_RESTORE : FM_PictureNamingXp5_KEEP;
    if (!requested)
        return none;
    for (unsigned int i = 0; i < FM_PICTURE_FOLDER_CHARACTERS; ++i) {
        const char value = requested[i];
        if (value != '_' && !(value >= '0' && value <= '9') && !(value >= 'A' && value <= 'Z'))
            return none;
    }
    *characters = newest->number == FM_PictureNamingXp5_LAST_FOLDER ? newest->characters : requested;
    return FM_PictureNamingXp5_same(current, *characters) ? FM_PictureNamingXp5_KEEP : FM_PictureNamingXp5_SUPPLY;
}
