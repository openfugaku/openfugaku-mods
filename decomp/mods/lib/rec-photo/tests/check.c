#include "fm_rec_photo.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    struct FM_RecPhoto photo;
    unsigned char metadata[31], jpeg[128] = {
        0xff,0xd8,0xff,0xe1,0,100,'E','x','i','f',0,0,
        'I','I',42,0,8,0,0,0,
        1,0,0x69,0x87,4,0,1,0,0,0,26,0,0,0,0,0,0,0,
        1,0,3,0x90,2,0,20,0,0,0,44,0,0,0,0,0,0,0
    };
    unsigned int i;
    assert(!FM_RecPhoto_parse(&photo, "X:\\DCIM\\100_FUJI\\DSCF0453.RAF", 3));
    assert(!FM_RecPhoto_parse(&photo, "DCIM\\100_FUJI\\..\\A0453.JPG", 3));
    assert(FM_RecPhoto_parse(&photo, "X:\\DCIM\\100_FUJI\\DSCF0453.JPG", 3));
    assert(photo.epoch == 3 && !strcmp(photo.folder, "DCIM\\100_FUJI"));
    memcpy(jpeg + 56, "2026:12:12 14:25:26", 20);
    for (i = 0; i < 76; ++i) assert(!FM_RecPhoto_metadata(metadata, &photo, 8192, jpeg, i));
    assert(FM_RecPhoto_metadata(metadata, &photo, 8192, jpeg, sizeof jpeg));
    assert(!memcmp(metadata, "DSCF0453.JPG20261212T142526\0\0\x20\0", 31));
    memset(jpeg + 48, 0xff, 4);
    assert(!FM_RecPhoto_metadata(metadata, &photo, 8192, jpeg, sizeof jpeg));
    return 0;
}
