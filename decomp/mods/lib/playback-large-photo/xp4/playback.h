/* What hooks.c brings in place of four stock functions, all in playback's own task, and stock's own functions behind them. */
#ifndef FM_PLAYBACK_LARGE_PHOTO_XP4_H
#define FM_PLAYBACK_LARGE_PHOTO_XP4_H

#include <stdint.h>

/* Can playback decode this file? 0 when it can. `info` is what stock has read from the file, `caller` where it asks. */
uint32_t FM_PlaybackLargePhoto_check(uint8_t *info, uint32_t caller);
uint32_t FM_PlaybackLargePhoto_stock_check(uint8_t *info);
/* The decoder's job is filled in from playback's; the same task starts it later. */
void FM_PlaybackLargePhoto_job(const uint8_t *job);
void FM_PlaybackLargePhoto_stock_job(const uint8_t *job);
/* A photo's data goes to the screens that print it. */
void FM_PlaybackLargePhoto_describe(uint8_t *photo);
void FM_PlaybackLargePhoto_stock_describe(const uint8_t *photo);
/* Is this one of the sizes the camera saves? Playback asks it of every photo, beside the camera's name in it, and calls only such
 * a file its own (byte 0x36d of a described photo). Its own files can be cropped, resized and converted; RESIZE stops the camera
 * for good at some other shapes, so describe() takes the byte back before stock hears of it. */
uint32_t FM_PlaybackLargePhoto_own(uint32_t width, uint32_t height);
uint32_t FM_PlaybackLargePhoto_stock_own(uint32_t width, uint32_t height);
/* 1: RAW CONVERSION takes the photo on the screen although playback does not call it its own. The other conditions stay stock's. */
extern volatile uint8_t FM_PlaybackLargePhoto_converts;

#endif
