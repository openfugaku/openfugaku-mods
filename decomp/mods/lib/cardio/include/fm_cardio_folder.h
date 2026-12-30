#ifndef FM_CARDIO_FOLDER_H
#define FM_CARDIO_FOLDER_H

#include <stdint.h>

struct FM_CardioJob;

/* What a watched file holds by its owner's knowledge. Normally `data`, once
 * `job` is done. While `job` replaces the file in place, and after stock closed
 * storage during that (FM_CARDIO_INTERRUPTED), the start of `data` followed
 * by the rest of `previous`. lib/cardio reads the file and compares it when
 * its size and write time cannot tell whose write the last one was. Both
 * texts stay unchanged while the record is attached. */
struct FM_CardioFileContent {
    const struct FM_CardioJob *job;
    const char *data, *previous;
    unsigned int length, previous_length;
};

/* Files that mod state in RAM was read from. After stock mounts the same SD
 * card again (the camera slept, or a computer used it over USB), lib/cardio
 * lists every watched folder and compares names, sizes and write times with
 * the last list. A difference makes a new medium, so every loader reads the
 * SD card again. Without a list to compare with, the medium stays, and only
 * this folder's owner reads its files again. Bodies without cardio/exr2/medium
 * ignore the registration: there every closed storage is a new medium. */
struct FM_CardioFolder {
    const char *folder, *pattern;       /* as for FM_Cardio_list; one name watches one file */
    const struct FM_CardioFileContent *volatile content;    /* one file only; may stay 0 */
    struct FM_CardioFolder *next;       /* the rest is lib/cardio's */
    void (*read_again)(struct FM_CardioFolder *folder);
    uint32_t files, sum, writes;
    volatile unsigned char stamp, unproven;
};
/* Before the loader's first read. Shared, permanent memory. Again: ignored.
 * `read_again`: the SD card is the same one, but whether these files still are
 * what RAM holds is not known. Called on the work task before the SD card can
 * be used again; it only asks the loader to read once more. An owner that has
 * read nothing yet has nothing to do. */
void FM_Cardio_watchFolder(struct FM_CardioFolder *folder, void (*read_again)(struct FM_CardioFolder *folder));

#endif
