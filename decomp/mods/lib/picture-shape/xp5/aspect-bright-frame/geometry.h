#ifndef FM_XP5_ASPECT_BRIGHT_FRAME_GEOMETRY_H
#define FM_XP5_ASPECT_BRIGHT_FRAME_GEOMETRY_H

#include <stdint.h>

struct FM_FrameRect {
    int x, y, width, height;
};

typedef void (*FM_FramePiece)(void *context, int x, int y, struct FM_FrameRect clip);

/* Sports Finder uses the full stock 3:2 dimensions on this backend. */
static const uint32_t FM_BrightFrame_full[2] = {7728, 5152};

/* The EVF and rear display use different logical widths. */
static inline unsigned int FM_BrightFrame_canvasWidth(unsigned int display)
{
    return display == 1 ? 640 : 720;
}

static inline int FM_BrightFrame_clip(unsigned int left, unsigned int top,
                                     unsigned int width, unsigned int height,
                                     unsigned int canvasWidth, int classic,
                                     struct FM_FrameRect *frame)
{
    if (width < 4 || height < 4)
        return 0;
    unsigned int right = left + width + !classic, bottom = top + height + !classic;
    if (right > canvasWidth)
        right = canvasWidth;
    if (bottom > 480)
        bottom = 480;
    if (!classic) {
        left -= left != 0;
        top -= top != 0;
    }
    if (right <= left || bottom <= top)
        return 0;
    *frame = (struct FM_FrameRect){left, top, right - left, bottom - top};
    return 1;
}

static inline int FM_BrightFrame_edges(struct FM_FrameRect frame, struct FM_FrameRect edges[4])
{
    enum { stroke = 2 };
    if (frame.width <= 2 * stroke || frame.height <= 2 * stroke)
        return 0;
    edges[0] = (struct FM_FrameRect){frame.x, frame.y, frame.width, stroke};
    edges[1] = (struct FM_FrameRect){frame.x, frame.y + frame.height - stroke, frame.width, stroke};
    edges[2] = (struct FM_FrameRect){frame.x, frame.y + stroke, stroke, frame.height - 2 * stroke};
    edges[3] = (struct FM_FrameRect){frame.x + frame.width - stroke, frame.y + stroke,
                                    stroke, frame.height - 2 * stroke};
    return 1;
}

/* Extend a corner's straight section with a translated section of the very
 * same picture. Only its outer bar is admitted to the destination strip. */
static inline void FM_BrightFrame_extend(FM_FramePiece draw, void *context,
                                         int extent, int x, int y,
                                         struct FM_FrameRect clip, int horizontal, int distance,
                                         int sourceLength)
{
    enum { radius = 31 };
    if (horizontal)
        x += distance - radius;
    else
        y += distance - radius;

    while (distance < sourceLength) {
        int remaining = sourceLength - distance;
        int available = extent / 2 - 30 - radius;
        int length = remaining < available ? remaining : available;
        if (horizontal)
            clip.width = length;
        else
            clip.height = length;
        draw(context, x, y, clip);
        distance += length;
        if (horizontal) {
            clip.x += length;
            x += length;
        } else {
            clip.y += length;
            y += length;
        }
    }
}

static inline void FM_BrightFrame_corners(struct FM_FrameRect frame, int width, int height,
                                         FM_FramePiece draw, void *context)
{
    enum { gap = 60, bar = 7 };
    if (frame.width <= gap || frame.height <= gap)
        return;
    const int sourceX = (width - gap) / 2, sourceY = (height - gap) / 2;
    const int targetX = (frame.width - gap) / 2, targetY = (frame.height - gap) / 2;
    const int clipWidth = sourceX < targetX ? sourceX : targetX;
    const int clipHeight = sourceY < targetY ? sourceY : targetY;
    for (unsigned int corner = 0; corner < 4; ++corner) {
        const int right = corner & 1, bottom = corner & 2;
        const int originX = frame.x + (right ? frame.width - width : 0);
        const int originY = frame.y + (bottom ? frame.height - height : 0);
        const struct FM_FrameRect clip = {
            frame.x + (right ? frame.width - clipWidth : 0),
            frame.y + (bottom ? frame.height - clipHeight : 0),
            clipWidth, clipHeight,
        };
        draw(context, originX, originY, clip);

        if (targetX > sourceX) {
            const int offset = right ? frame.width - targetX : sourceX;
            const struct FM_FrameRect strip = {
                frame.x + offset, frame.y + (bottom ? frame.height - bar : 0), 0, bar,
            };
            FM_BrightFrame_extend(draw, context, width, frame.x, originY, strip, 1, offset,
                                   offset + targetX - sourceX);
        }
        if (targetY > sourceY) {
            const int offset = bottom ? frame.height - targetY : sourceY;
            const struct FM_FrameRect strip = {
                frame.x + (right ? frame.width - bar : 0), frame.y + offset, bar, 0,
            };
            FM_BrightFrame_extend(draw, context, height, originX, frame.y, strip, 0, offset,
                                   offset + targetY - sourceY);
        }
    }
}

#endif
