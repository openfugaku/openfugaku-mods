#include "x70mod.h"
#include "api.h"
#include "../../../include/fm_cardio_write_now.h"
#include "../../include/fm_cardio_xp5_storage.h"

/* Per drive: 0..3 while mounted, 0xffffffff when empty. */
extern volatile unsigned int fs_drive_mount_kind[4];

int FM_Cardio_writeNow(const char *name, const void *data, unsigned int size)
{
    char path[16] = { (char)('A' + FM_CardioXp5_drive()), ':', '\\' };
    unsigned int done = 0, n = 0;
    int fd = -1, status, closed;

    while (name[n] && n < 12) {
        path[3 + n] = name[n];
        n++;
    }
    if (!n || name[n])
        return FM_CARDIO_WRITE_NOW_BAD_NAME;
    if (fs_drive_mount_kind[FM_CardioXp5_drive()] == 0xffffffffu)
        return FM_CARDIO_WRITE_NOW_NO_SD_CARD;
    status = fs_file_open(path, 1, &fd);   /* 1: create or replace */
    if (status != 0)
        return status;
    status = fs_file_write(fd, size, data, &done);
    closed = fs_file_close(fd);
    if (status == 0)
        status = closed;
    return status ? status : done == size ? 0 : FM_CARDIO_WRITE_NOW_SHORT;
}
