#include "fm_cardio.h"

FM_CardioMedium x70_wifi_fake_sd_card = 1;
FM_CardioMedium FM_CardioCurrentMedium(void) { return x70_wifi_fake_sd_card; }

/* Every load finds no file. */
int FM_Cardio_read(struct FM_CardioJob *job, const char *folder,
                    const char *name, char *buffer, int size)
{
    (void)folder;
    (void)name;
    (void)buffer;
    (void)size;
    job->length = 0;
    job->status = 6;
    job->state = FM_CARDIO_FAILED;
    return 0;
}

/* A write for another SD card ends with -19, as lib/cardio's do. */
int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                     const char *name, char *buffer, int length)
{
    (void)folder;
    (void)name;
    (void)buffer;
    (void)length;
    job->status = medium == x70_wifi_fake_sd_card ? 0 : -19;
    job->state = job->status ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    return 0;
}
