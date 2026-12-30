#include "focal_picture_strips.h"

static uint32_t all(const struct Focal_PictureStrips *strips)
{
    return strips->count >= 32 ? 0xffffffffu : (1u << strips->count) - 1u;
}

int Focal_PictureStrips_rows(int width, int height, int wanted_rows, uint32_t pixel_capacity)
{
    int rows = wanted_rows, least;
    if (width <= 0 || height <= 0 || wanted_rows <= 0)
        return 0;
    if (rows > height)
        rows = height;
    if ((uint32_t)rows > pixel_capacity / (uint32_t)width)
        rows = (int)(pixel_capacity / (uint32_t)width);
    least = (height + FOCAL_PICTURE_STRIPS_MAX - 1) / FOCAL_PICTURE_STRIPS_MAX;
    return rows >= least ? rows : 0;
}

int Focal_PictureStrips_init(struct Focal_PictureStrips *strips,
                             const struct Focal_PictureStripsHost *host, uint32_t *pixels,
                             int width, int height, int strip_rows)
{
    int count, index;
    if (!host || !host->paint || !host->put || !host->drop || !pixels || width <= 0 ||
        height <= 0 || strip_rows <= 0 || width > UINT16_MAX || height > UINT16_MAX)
        return -1;
    if (strip_rows > height)
        strip_rows = height;
    count = (height + strip_rows - 1) / strip_rows;
    if (count > FOCAL_PICTURE_STRIPS_MAX)
        return -1;
    strips->host = *host;
    strips->pixels = pixels;
    strips->width = (uint16_t)width;
    strips->height = (uint16_t)height;
    strips->strip_rows = (uint16_t)strip_rows;
    strips->count = (uint16_t)count;
    strips->damaged = 0;
    strips->shown = 0;
    for (index = 0; index < FOCAL_PICTURE_STRIPS_MAX; ++index)
        strips->pictures[index] = 0;
    strips->stats = (struct Focal_PictureStripsStats){0};
    return 0;
}

uint32_t Focal_PictureStrips_touched(const struct Focal_PictureStrips *strips, int top, int bottom)
{
    int first, last;
    uint32_t bits;
    if (top < 0)
        top = 0;
    if (bottom > strips->height)
        bottom = strips->height;
    if (bottom <= top)
        return 0;
    first = top / strips->strip_rows;
    last = (bottom - 1) / strips->strip_rows;
    bits = last >= 31 ? 0xffffffffu : (1u << (last + 1)) - 1u;
    return bits & ~((1u << first) - 1u);
}

int Focal_PictureStrips_top(const struct Focal_PictureStrips *strips, int index)
{
    return index * strips->strip_rows;
}

int Focal_PictureStrips_height(const struct Focal_PictureStrips *strips, int index)
{
    const int left = strips->height - index * strips->strip_rows;
    return left < strips->strip_rows ? left : strips->strip_rows;
}

void Focal_PictureStrips_damage(struct Focal_PictureStrips *strips, struct FM_Rect rectangle)
{
    if (rectangle.right <= rectangle.left || rectangle.right <= 0 || rectangle.left >= strips->width)
        return;
    strips->damaged |= Focal_PictureStrips_touched(strips, rectangle.top, rectangle.bottom);
}

void Focal_PictureStrips_damageAll(struct Focal_PictureStrips *strips)
{
    strips->damaged = all(strips);
}

int Focal_PictureStrips_present(struct Focal_PictureStrips *strips)
{
    const struct Focal_PictureStripsHost *host = &strips->host;
    uint32_t done = 0;
    int index, left = 0;
    if (!strips->shown || !strips->damaged)
        return 0;
    if (host->ready && !host->ready(host->context)) {
        ++strips->stats.deferred;
        return __builtin_popcount(strips->damaged);
    }
    ++strips->stats.presents;
    for (index = 0; index < strips->count; ++index) {
        const uint32_t bit = 1u << index;
        const int top = Focal_PictureStrips_top(strips, index);
        const int rows = Focal_PictureStrips_height(strips, index);
        if (!(strips->damaged & bit))
            continue;
        if (host->paint(host->context, strips->pixels, top, rows)) {
            ++strips->stats.paint_failed;
            ++left;
            continue;
        }
        strips->pictures[index] =
            host->put(host->context, strips->pictures[index], strips->pixels, top, rows);
        if (!strips->pictures[index]) {
            ++strips->stats.refused;
            ++left;
            continue;
        }
        strips->damaged &= ~bit;
        done |= bit;
        ++strips->stats.painted;
    }
    strips->stats.last_strips = done;
    return left;
}

void Focal_PictureStrips_show(struct Focal_PictureStrips *strips)
{
    if (strips->shown)
        return;
    strips->shown = 1;
    Focal_PictureStrips_damageAll(strips);
}

void Focal_PictureStrips_hide(struct Focal_PictureStrips *strips)
{
    const struct Focal_PictureStripsHost *host = &strips->host;
    int index, any = Focal_PictureStrips_pictures(strips);
    strips->shown = 0;
    if (!any)
        return;
    if (host->ready)
        (void)host->ready(host->context);
    for (index = 0; index < strips->count; ++index)
        if (strips->pictures[index]) {
            host->drop(host->context, strips->pictures[index]);
            strips->pictures[index] = 0;
            ++strips->stats.dropped;
        }
}

int Focal_PictureStrips_pictures(const struct Focal_PictureStrips *strips)
{
    int index, found = 0;
    for (index = 0; index < strips->count; ++index)
        found += strips->pictures[index] != 0;
    return found;
}
