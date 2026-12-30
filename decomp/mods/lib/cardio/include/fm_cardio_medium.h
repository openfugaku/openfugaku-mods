#ifndef FM_CARDIO_MEDIUM_H
#define FM_CARDIO_MEDIUM_H

/* Identifies the SD card contents that mod state in RAM was read from. Zero:
 * no SD card can be used now. It stays the same while the same SD card is in
 * the camera, also over a sleep on a body with cardio/exr2/medium, and
 * changes when the SD card was taken out, replaced or changed on a computer.
 *
 * Every call that writes or deletes takes the medium its data belongs to:
 * the one in force when the data was read from the SD card, or, for data that
 * did not come from it (a log, a capture), when the operation began. Take it
 * once and pass the same value to every step. Fetching it again for each call
 * would let a file of one SD card be written to another. */
typedef unsigned int FM_CardioMedium;

enum FM_CardioMediumStatus {
    FM_CARDIO_MEDIUM_OK,
    FM_CARDIO_NO_MEDIUM,            /* not usable now; the binding may still hold */
    FM_CARDIO_STALE_MEDIUM,         /* another SD card, or changed contents */
};

FM_CardioMedium FM_CardioCurrentMedium(void);
/* The medium of state that recorded FM_Cardio_mediaEpoch() when it was read. */
static inline FM_CardioMedium FM_CardioEpochMedium(unsigned int epoch) { return epoch + 1; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium);

/* For code that sends its own stock storage requests. A stock file handle ends
 * with the storage session that opened it, even when the same SD card is
 * mounted again: record the mount before the open and use the handle, also to
 * close it, only while FM_CardioCurrentMount() still answers it. Zero: no SD
 * card can be used now. */
typedef unsigned int FM_CardioMount;
FM_CardioMount FM_CardioCurrentMount(void);

#endif
