/* Whether a frame whose images are not all prepared asks for another one.
 *
 * Images are prepared a few per frame, so the frame that leaves some asks for
 * the next while that brings more of them. An image that cannot be prepared
 * stays missing and ends the frames for its set. Later frames, drawn for
 * other reasons, try again.
 *
 * Images drawn blank count before those prepared ahead of their layer: a full
 * atlas is repacked for the visible ones and loses the others, which then
 * count as pending again. */
#ifndef FOCAL_IMAGE_PROGRESS_H
#define FOCAL_IMAGE_PROGRESS_H

struct Focal_ImageProgress { unsigned int blank, pending; };

/* `changed`: the frame's images, their artwork or what is kept of them are
 * not the last frame's. */
static inline int Focal_ImageProgress_ask(struct Focal_ImageProgress *progress,
                                          unsigned int blank, unsigned int pending,
                                          int changed)
{
    const struct Focal_ImageProgress before = *progress;
    *progress = (struct Focal_ImageProgress){blank, pending};
    if (!blank && !pending) return 0;
    if (changed || (!before.blank && !before.pending)) return 1;
    return blank != before.blank ? blank < before.blank : pending < before.pending;
}

#endif
