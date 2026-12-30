#include "fm_playback_edit_platform.h"
#include <assert.h>

static FM_PlaybackEditResize installed;
static int finished = -1;

FM_PlaybackEditResize FM_PlaybackEditPlatformOnResize(FM_PlaybackEditResize handler)
{
    FM_PlaybackEditResize previous = installed;
    installed = handler;
    return previous;
}

void FM_PlaybackEditPlatformFinish(enum FM_PlaybackEditEnd end)
{
    finished = (int)end;
}

int FM_PlaybackEditPlatformPhoto(struct FM_PlaybackEditFile *file)
{
    file->name[0] = 0;
    return 1;
}

int FM_PlaybackEditPlatformDecode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture)
{
    (void)jpeg;
    (void)picture;
    return (int)bytes;
}

int FM_PlaybackEditPlatformPlay(void (*shown)(void)) { return shown ? 2 : 0; }
unsigned int FM_PlaybackEditPlatformPlayKey(void) { return 11; }
int FM_PlaybackEditPlatformResizeShown(void (*ended)(void)) { return ended ? 3 : 0; }
int FM_PlaybackEditPlatformShowSaved(void) { return 4; }
static int forgotten;
void FM_PlaybackEditPlatformForgetShown(void) { forgotten = 1; }
int FM_PlaybackEditPlatformDiscardSays(void) { return 1; }
static void main_ended(void);
void (*FM_PlaybackEditPlatformAnswered(unsigned int code, unsigned int argument))(void) { return code == argument ? main_ended : 0; }

static void main_ended(void) {}

static int keep(const struct FM_PlaybackEditPicture *decoded, const struct FM_PlaybackEditMemory *memory)
{
    (void)decoded;
    (void)memory;
    return 1;
}

int main(void)
{
    assert(FM_PlaybackEdit_play(main_ended) == 2 && FM_PlaybackEdit_resizeShown(main_ended) == 3 && FM_PlaybackEdit_showSaved() == 4);
    assert(FM_PlaybackEdit_playKey() == 11);
    assert(FM_PlaybackEdit_answered(1, 1) == main_ended && !FM_PlaybackEdit_answered(1, 2));
    FM_PlaybackEdit_forgetShown();
    assert(FM_PlaybackEdit_discardSays() == 1);
    assert(forgotten);
    static unsigned char memory[64] __attribute__((aligned(32))) = {0xff, 0xd8, 0xff, 0xe1, 0, 4, 1, 2,
        0xff, 0xc0, 0, 17, 8, 3264 >> 8, 3264 & 255, 4896 >> 8, 4896 & 255, 3, 1, 0x21};
    struct FM_PlaybackEditFile file;
    struct FM_PlaybackEditPicture picture = {memory, 4896, 3264, 4896};

    assert(FM_PlaybackEdit_photo(&file) == 1 && !file.name[0]);
    assert(FM_PlaybackEdit_decode(memory, 64, &picture) == 64);
    assert(!FM_PlaybackEdit_decode(memory, 0, &picture) && !FM_PlaybackEdit_decode(memory, 20, &picture));
    assert(!FM_PlaybackEdit_decode(memory + 8, 56, &picture));
    memory[19] = 0x22;
    assert(!FM_PlaybackEdit_decode(memory, 64, &picture));
    memory[19] = 0x21;
    picture.height = 2176;
    assert(!FM_PlaybackEdit_decode(memory, 64, &picture));
    picture.height = 3264;
    picture.stride = 4912;
    assert(!FM_PlaybackEdit_decode(memory, 64, &picture));
    assert(!FM_PlaybackEditOnResize(keep));
    assert(installed == keep);
    assert(FM_PlaybackEditOnResize(0) == keep);
    assert(installed == 0);
    FM_PlaybackEdit_finish(FM_PLAYBACK_EDIT_DISCARD);
    assert(finished == FM_PLAYBACK_EDIT_DISCARD);
    return 0;
}
