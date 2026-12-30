#include "fm_playback_edit_platform.h"

FM_PlaybackEditResize FM_PlaybackEditOnResize(FM_PlaybackEditResize handler)
{
    return FM_PlaybackEditPlatformOnResize(handler);
}

void FM_PlaybackEdit_finish(enum FM_PlaybackEditEnd end)
{
    FM_PlaybackEditPlatformFinish(end);
}

int FM_PlaybackEdit_play(void (*shown)(void))
{
    return FM_PlaybackEditPlatformPlay(shown);
}

unsigned int FM_PlaybackEdit_playKey(void)
{
    return FM_PlaybackEditPlatformPlayKey();
}

void FM_PlaybackEdit_forgetShown(void)
{
    FM_PlaybackEditPlatformForgetShown();
}

int FM_PlaybackEdit_discardSays(void)
{
    return FM_PlaybackEditPlatformDiscardSays();
}

int FM_PlaybackEdit_showSaved(void)
{
    return FM_PlaybackEditPlatformShowSaved();
}

void (*FM_PlaybackEdit_answered(unsigned int code, unsigned int argument))(void)
{
    return FM_PlaybackEditPlatformAnswered(code, argument);
}

int FM_PlaybackEdit_resizeShown(void (*ended)(void))
{
    return FM_PlaybackEditPlatformResizeShown(ended);
}

int FM_PlaybackEdit_photo(struct FM_PlaybackEditFile *file)
{
    return FM_PlaybackEditPlatformPhoto(file);
}

/* The decoder takes the size from the file and would write past a smaller picture: accept only a baseline 4:2:2 JPEG of
 * this size, by its frame header. */
static int is_photo_of_size(const unsigned char *jpeg, unsigned int bytes, unsigned int width, unsigned int height)
{
    unsigned int at = 2;
    if (bytes < 2u || jpeg[0] != 0xff || jpeg[1] != 0xd8)
        return 0;
    while (bytes - at >= 19u && jpeg[at] == 0xff) {
        const unsigned char *segment = jpeg + at;
        unsigned int length = (unsigned int)segment[2] << 8 | segment[3];
        if (segment[1] == 0xc0)
            return ((unsigned int)segment[5] << 8 | segment[6]) == height &&
                ((unsigned int)segment[7] << 8 | segment[8]) == width && segment[9] == 3 && segment[11] == 0x21;
        if (segment[1] == 0xda || length < 2u || length + 2u > bytes - at)
            return 0;
        at += length + 2u;
    }
    return 0;
}

int FM_PlaybackEdit_decode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture)
{
    if ((unsigned long)jpeg % 32u || (unsigned long)picture->pixels % 32u || !picture->width ||
        picture->width % 16u || !picture->height || picture->height % 8u || picture->stride != picture->width ||
        !is_photo_of_size(jpeg, bytes, picture->width, picture->height))
        return 0;
    return FM_PlaybackEditPlatformDecode(jpeg, bytes, picture);
}
