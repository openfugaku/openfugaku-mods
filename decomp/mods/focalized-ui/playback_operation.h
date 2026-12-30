#ifndef FOCALIZED_PLAYBACK_OPERATION_H
#define FOCALIZED_PLAYBACK_OPERATION_H

#include "fm_menu.h"

struct Focal_Event;
enum Focalized_PlaybackOperation {
    FOCALIZED_OPERATION_CROP,
    FOCALIZED_OPERATION_RESIZE,
    FOCALIZED_OPERATION_SLIDE_SHOW,
    FOCALIZED_OPERATION_PRINT_ORDER,
    FOCALIZED_OPERATION_DATE_SEARCH,
    FOCALIZED_OPERATION_PHOTOBOOK,
    FOCALIZED_OPERATION_SEARCH_FILTER,
    FOCALIZED_OPERATION_ROTATE,
};

enum {
    FOCALIZED_PHOTOBOOK_LIST_ROLE = 0x3e,
    FOCALIZED_PHOTOBOOK_MAKE_ROLE = 0x3f,
    FOCALIZED_PHOTOBOOK_BY_SEARCH_KEY = 1,
    FOCALIZED_SEARCH_BY_UPLOAD_KEY = 2,
    FOCALIZED_SEARCH_BY_FACE_KEY = 3,
    FOCALIZED_SEARCH_BY_SCENE_KEY = 4,
    FOCALIZED_SEARCH_BY_TYPE_KEY = 5,
    FOCALIZED_SEARCH_BY_FAVORITES_KEY = 6,
};

#ifdef __arm__
extern FM_MenuViewFunction MenuCrop __attribute__((weak));
extern FM_MenuViewFunction MenuRotate __attribute__((weak));
extern FM_MenuViewFunction MenuResize __attribute__((weak));
extern FM_MenuViewFunction MenuSlideShow __attribute__((weak));
extern FM_MenuViewFunction MenuPrintOrder __attribute__((weak));
extern FM_MenuViewFunction MenuDateSearch __attribute__((weak));
extern FM_MenuViewFunction MenuImageSearchFilter __attribute__((weak));
extern FM_MenuViewFunction MenuPhotobook __attribute__((weak));
int Focalized_playbackOperationBegin(enum Focalized_PlaybackOperation edit, FM_MenuId row) __attribute__((weak));
int Focalized_dateSearchBegin(FM_MenuId list, FM_MenuId owner) __attribute__((weak));
int Focalized_photobookSearchContext(FM_MenuId list) __attribute__((weak));
int Focalized_photobookBegin(FM_MenuId book) __attribute__((weak));
/* Zero for a non-book or an empty slot, one for a preview, minus one if busy. */
int Focalized_photobookPreviewBegin(FM_MenuId book) __attribute__((weak));
int Focalized_playbackOperationActive(void) __attribute__((weak));
void Focalized_playbackOperationTick(void) __attribute__((weak));
int Focalized_playbackOperationBack(void) __attribute__((weak));
int Focalized_playbackOperationUsesNativeKey(const struct Focal_Event *event) __attribute__((weak));
int Focalized_playbackOperationConsumesKey(const struct Focal_Event *event) __attribute__((weak));
#else
#define MenuCrop ((FM_MenuViewFunction *)0)
#define MenuRotate ((FM_MenuViewFunction *)0)
#define MenuResize ((FM_MenuViewFunction *)0)
#define MenuSlideShow ((FM_MenuViewFunction *)0)
#define MenuPrintOrder ((FM_MenuViewFunction *)0)
#define MenuDateSearch ((FM_MenuViewFunction *)0)
#define MenuImageSearchFilter ((FM_MenuViewFunction *)0)
#define MenuPhotobook ((FM_MenuViewFunction *)0)
#define Focalized_playbackOperationActive ((int (*)(void))0)
#define Focalized_playbackOperationTick ((void (*)(void))0)
#define Focalized_playbackOperationUsesNativeKey ((int (*)(const struct Focal_Event *))0)
#define Focalized_playbackOperationConsumesKey ((int (*)(const struct Focal_Event *))0)
static inline int Focalized_playbackOperationBegin(enum Focalized_PlaybackOperation edit, FM_MenuId row)
{ (void)edit; (void)row; return 0; }
static inline int Focalized_playbackOperationBack(void) { return 0; }
static inline int Focalized_dateSearchBegin(FM_MenuId list, FM_MenuId owner)
{ (void)list; (void)owner; return 0; }
static inline int Focalized_photobookSearchContext(FM_MenuId list) { (void)list; return 0; }
static inline int Focalized_photobookBegin(FM_MenuId book) { (void)book; return 0; }
#define Focalized_photobookPreviewBegin ((int (*)(FM_MenuId))0)
#endif

#endif
