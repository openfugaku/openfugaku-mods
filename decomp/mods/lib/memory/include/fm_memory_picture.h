/* The picture a job of this body's image memory works on, for the length of that job.
 *
 * Provider contract:
 * - The picture has one address and one set of bytes throughout; only the cores' view of it may change, from uncached to cached.
 * - open is for the task that then works on the picture. Everything that task and its helpers write there they write back out
 *   of the caches themselves, as they do for a picture that is cached anyway.
 * - After close the view is the one stock has for that memory then. A second open without a close does nothing.
 * - Where the view is right already, or cannot be changed safely, nothing happens, and the job only runs slowly.
 *
 * X-T4 2.12 only (memory/xpp/xt4-image-pool): playback has the image memory uncached. */
#ifndef FM_MEMORY_PICTURE_H
#define FM_MEMORY_PICTURE_H

void FM_MemoryPicture_open(const void *picture, unsigned int bytes);
void FM_MemoryPicture_close(void);

#endif
