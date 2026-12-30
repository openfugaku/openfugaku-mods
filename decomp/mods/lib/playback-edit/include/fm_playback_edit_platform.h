#ifndef FM_PLAYBACK_EDIT_PLATFORM_H
#define FM_PLAYBACK_EDIT_PLATFORM_H
#include "fm_playback_edit.h"

/* Provided by the body's implementation: route RESIZE to the handler, let a waiting RESIZE go on, name its photo and decode others. */
FM_PlaybackEditResize FM_PlaybackEditPlatformOnResize(FM_PlaybackEditResize handler);
void FM_PlaybackEditPlatformFinish(enum FM_PlaybackEditEnd end);
int FM_PlaybackEditPlatformPhoto(struct FM_PlaybackEditFile *file);
int FM_PlaybackEditPlatformDecode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture);

int FM_PlaybackEditPlatformPlay(void (*shown)(void));
unsigned int FM_PlaybackEditPlatformPlayKey(void);
int FM_PlaybackEditPlatformResizeShown(void (*ended)(void));
int FM_PlaybackEditPlatformShowSaved(void);
void FM_PlaybackEditPlatformForgetShown(void);
int FM_PlaybackEditPlatformDiscardSays(void);
void (*FM_PlaybackEditPlatformAnswered(unsigned int code, unsigned int argument))(void);

#endif
