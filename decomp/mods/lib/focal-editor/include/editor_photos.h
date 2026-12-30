#ifndef FM_EDITOR_PHOTOS_H
#define FM_EDITOR_PHOTOS_H

#include <stdint.h>

struct FM_PlaybackCardIO;               /* fm_playback_card.h; not included, the live editor's host is resident */

/* The strip of recent photos PLAY opens over the live-view editor: the newest photos of the card, their EXIF thumbnails
 * side by side, and the one in focus. One card operation or one decode per step. */
enum {
    FM_ED_PHOTOS_MAX = 60, FM_ED_PHOTOS_FOLDERS = 8, FM_ED_PHOTOS_SHOWN = 4,
    FM_ED_PHOTO_W = 160, FM_ED_PHOTO_H = 106, FM_ED_PHOTO_PITCH = FM_ED_PHOTO_W + 8,
    FM_ED_PHOTOS_W = FM_ED_PHOTOS_SHOWN * FM_ED_PHOTO_PITCH - 8,
    FM_ED_PHOTO_CELL_W = 128,                   /* drawn wider: a texture is a power of two wide, and 256 is too much */
    FM_ED_PHOTO_CELL_BYTES = FM_ED_PHOTO_CELL_W * FM_ED_PHOTO_H * 4,
    FM_ED_PHOTO_TEXTURE_BYTES = 128 * 128 * 4,  /* what the renderer takes for each on top */
    FM_ED_PHOTOS_WORK = 0x18000,                /* a folder of 4096 files; then a photo's header, a thumbnail and its decoder */
};

/* What the host lends, each 64-byte aligned, until FM_EditorPhotos_idle after a close. In pieces: the camera's graphics
 * memory has no large one free. */
struct FM_EditorPhotosMemory {
    uint8_t *work;                              /* FM_ED_PHOTOS_WORK */
    uint32_t *cell[FM_ED_PHOTOS_SHOWN];         /* FM_ED_PHOTO_CELL_BYTES */
};

struct FM_EditorPhoto {
    uint16_t number;
    uint8_t folder, components;                 /* FM_PB_CARD_* bits */
    char prefix[4];
};

enum { FM_ED_PHOTOS_CLOSED, FM_ED_PHOTOS_LISTING, FM_ED_PHOTOS_OPEN, FM_ED_PHOTOS_FAILED };

struct FM_EditorPhotos {
    const struct FM_PlaybackCardIO *io;                 /* the host's, until idle */
    const struct FM_EditorPhotosMemory *memory;
    struct FM_EditorPhoto photo[FM_ED_PHOTOS_MAX];      /* newest first */
    char folder[FM_ED_PHOTOS_FOLDERS][13];              /* highest number first */
    uint8_t folders, listed, count, state;
    uint8_t op, asked;                                  /* the card operation under way, and the photo it is for */
    int16_t at, first;                                  /* in focus; the leftmost one on screen */
    int16_t cell[FM_ED_PHOTOS_SHOWN];                   /* the photo drawn there, or -1; photo n is in cell n % SHOWN */
    uint32_t revision[FM_ED_PHOTOS_SHOWN];              /* of the pictures */
    uint32_t span_at, span_length;                      /* a thumbnail that is read on its own */
    uint8_t orientation;
};

void FM_EditorPhotos_open(struct FM_EditorPhotos *p, const struct FM_PlaybackCardIO *io,
                         const struct FM_EditorPhotosMemory *memory);
/* 1 when the screen has to change. */
int FM_EditorPhotos_step(struct FM_EditorPhotos *p);
void FM_EditorPhotos_move(struct FM_EditorPhotos *p, int by);
void FM_EditorPhotos_close(struct FM_EditorPhotos *p);
/* No card operation writes to the memory any more. */
int FM_EditorPhotos_idle(struct FM_EditorPhotos *p);
/* A picture folder's number (100..999) from its name, which FM_EditorPhotos.folder holds. */
static inline unsigned int FM_EditorPhotos_folderNumber(const char *name)
{
    return (unsigned int)((name[0] - '0') * 100 + (name[1] - '0') * 10 + name[2] - '0');
}

#endif
