/* Playback of saved photos in a size the camera itself does not make.
 *
 * Without this playback shows the small thumbnail of a file that is larger than the camera's own, and offers no RAW CONVERSION
 * for one of another size. A feature that writes such files says once, while the camera starts, how large they get.
 *
 * Provider contract:
 * - Until a size is asked for, playback is stock's, whatever the file.
 * - From then on a file of up to that size is decoded whole where the memory of playback allows it, else at half size. The size
 *   the file has is printed with it. What the body cannot decode stays the thumbnail.
 * - RAW CONVERSION opens for the camera's own file of such a size: it works from the RAF beside the JPEG. Its other conditions,
 *   and every other edit of the photo, stay stock's.
 * - The camera's own files are played back as ever. A body without a provider ignores the request. */
#ifndef FM_PLAYBACK_LARGE_PHOTO_H
#define FM_PLAYBACK_LARGE_PHOTO_H

#include <stdint.h>

/* Files of up to width x height pixels, for as long as the camera is on. Of several requests the larger number holds each time. */
void FM_PlaybackLargePhoto_show(uint32_t width, uint32_t height);

/* For the provider: what was asked for; 0 x 0 before. */
struct FM_PlaybackLargePhotoSize { uint32_t width, height; };
extern volatile struct FM_PlaybackLargePhotoSize FM_PlaybackLargePhoto_asked;

#endif
