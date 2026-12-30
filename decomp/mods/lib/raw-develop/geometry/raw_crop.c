#include "fm_raw_crop.h"

int FM_RawDevelop_cropRect(const struct FM_RawDevelopCrop *crop, unsigned int width,
                           unsigned int height, struct FM_RawDevelopCropRect *rect)
{
    unsigned int left, top, w, h;
    if (!crop || !rect || !width || !height || width > 16384u || height > 16384u) return 0;
    if (!crop->w || !crop->h || crop->x >= 10000u || crop->y >= 10000u ||
        (unsigned int)crop->x + crop->w > 10000u ||
        (unsigned int)crop->y + crop->h > 10000u) return 0;
    if (!crop->x && !crop->y && crop->w == 10000u && crop->h == 10000u) return 0;
    left = ((unsigned int)crop->x * width + 5000u) / 10000u;
    top = ((unsigned int)crop->y * height + 5000u) / 10000u;
    w = ((unsigned int)crop->w * width + 5000u) / 10000u;
    h = ((unsigned int)crop->h * height + 5000u) / 10000u;
    w = (w + 8u) / 16u * 16u;
    h = (h + 4u) / 8u * 8u;
    left &= ~7u;
    top &= ~1u;
    if (left >= width || top >= height) return 0;
    if (w > width - left) w = (width - left) & ~15u;
    if (h > height - top) h = (height - top) & ~7u;
    if (!w || !h) return 0;
    if (!left && !top && w == width && h == height) return 0;
    rect->x = (uint16_t)left;
    rect->y = (uint16_t)top;
    rect->w = (uint16_t)w;
    rect->h = (uint16_t)h;
    return 1;
}

int FM_RawDevelop_turnRect(const struct FM_RawDevelopCrop *viewed, unsigned int quarter_turns,
                           struct FM_RawDevelopCrop *source)
{
    unsigned int x, y, w, h, sx, sy, sw, sh;
    if (!viewed || !source) return 0;
    x = viewed->x;
    y = viewed->y;
    w = viewed->w;
    h = viewed->h;
    if (!w || !h || x >= 10000u || y >= 10000u || x + w > 10000u || y + h > 10000u) return 0;
    switch (quarter_turns & 3u) {
    case 1:
        sx = y; sy = 10000u - (x + w); sw = h; sh = w;
        break;
    case 2:
        sx = 10000u - (x + w); sy = 10000u - (y + h); sw = w; sh = h;
        break;
    case 3:
        sx = 10000u - (y + h); sy = x; sw = h; sh = w;
        break;
    default:
        sx = x; sy = y; sw = w; sh = h;
        break;
    }
    source->x = (uint16_t)sx;
    source->y = (uint16_t)sy;
    source->w = (uint16_t)sw;
    source->h = (uint16_t)sh;
    return 1;
}

/* Exif orientation 1..8 = clockwise quarter turns after an optional left-right
 * flip of the stored picture: {mirror, rotation}. */
static const uint8_t TURN_ORIENTATION_ROTATION[9] = {0, 0, 0, 2, 2, 3, 1, 1, 3};
static const uint8_t TURN_ORIENTATION_MIRROR[9] = {0, 0, 1, 0, 1, 1, 0, 1, 0};
static const uint8_t TURN_ORIENTATION_VALUE[2][4] = {
    {1, 6, 3, 8}, /* no stored mirror: rotation 0..3 */
    {2, 7, 4, 5}, /* stored mirror: rotation 0..3 */
};

unsigned int FM_RawDevelop_turnOrientation(unsigned int orientation,
                                           unsigned int quarter_turns_clockwise)
{
    if (orientation < 1u || orientation > 8u) return 0;
    unsigned int rotation = TURN_ORIENTATION_ROTATION[orientation];
    unsigned int mirror = TURN_ORIENTATION_MIRROR[orientation];
    return TURN_ORIENTATION_VALUE[mirror][(rotation + quarter_turns_clockwise) & 3u];
}

int FM_RawDevelop_turnMirrorVertical(unsigned int orientation)
{
    if (orientation < 1u || orientation > 8u) return 0;
    return TURN_ORIENTATION_ROTATION[orientation] & 1u;
}
