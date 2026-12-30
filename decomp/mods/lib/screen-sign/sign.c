#include "fm_screen_sign.h"

int FM_ScreenSign_valid(const struct FM_ScreenSignPlace *place)
{
    return place && place->sign && place->sign->rows && place->sign->width &&
           place->sign->height && place->sign->width <= FM_SCREEN_SIGN_CELLS &&
           place->sign->height <= FM_SCREEN_SIGN_CELLS && place->scale &&
           place->left >= (int)place->scale && place->top >= (int)place->scale;
}

/* The cells of sign row y in a word with one spare column on each side, so
 * that column x of the sign is bit (width - x) and the edge fits; 0 outside
 * the sign. */
static uint32_t cells(const struct FM_ScreenSign *sign, int y)
{
    if (y < 0 || y >= sign->height)
        return 0;
    return (sign->rows[y] & ((1u << sign->width) - 1u)) << 1;
}

static uint32_t spread(uint32_t row)
{
    return row | row << 1 | row >> 1;
}

unsigned int FM_ScreenSign_row(const struct FM_ScreenSignPlace *place, unsigned int y,
                               struct osd_rle_span *spans)
{
    if (!FM_ScreenSign_valid(place))
        return 0;
    const struct FM_ScreenSign *sign = place->sign;
    unsigned int scale = place->scale;
    unsigned int first = (unsigned int)place->top - scale;
    if (y < first || y >= first + (sign->height + 2u) * scale)
        return 0;
    int row = (int)((y - first) / scale) - 1;
    uint32_t own = cells(sign, row);
    uint32_t edge = place->edge
        ? (spread(own) | spread(cells(sign, row - 1)) | spread(cells(sign, row + 1))) & ~own
        : 0;
    unsigned int columns = sign->width + 2u, count = 0;
    unsigned int x = (unsigned int)place->left - scale;
    for (unsigned int column = 0; column < columns; ++column, x += scale) {
        uint32_t bit = 1u << (columns - 1u - column);
        unsigned int color;
        if (own & bit)
            color = place->color;
        else if (edge & bit)
            color = place->edge;
        else
            continue;
        if (count && spans[count - 1].x1 == x && spans[count - 1].color == color) {
            spans[count - 1].x1 = x + scale;
            continue;
        }
        spans[count].x0 = x;
        spans[count].x1 = x + scale;
        spans[count].color = color;
        ++count;
    }
    return count;
}

unsigned int FM_ScreenSign_color(unsigned int standard, int styled, uint8_t red, uint8_t green,
                                 uint8_t blue)
{
    if (!styled)
        return standard;
    return (unsigned int)red << 24 | (unsigned int)green << 16 | (unsigned int)blue << 8 | 0xffu;
}

void FM_ScreenSign_want(struct FM_ScreenSignSync *sync, unsigned int state)
{
    __atomic_store_n(&sync->wanted, state, __ATOMIC_RELAXED);
}

void FM_ScreenSign_showed(struct FM_ScreenSignSync *sync, unsigned int state)
{
    __atomic_store_n(&sync->shown, state, __ATOMIC_RELAXED);
}

int FM_ScreenSign_stale(struct FM_ScreenSignSync *sync)
{
    if (__atomic_load_n(&sync->wanted, __ATOMIC_RELAXED) ==
        __atomic_load_n(&sync->shown, __ATOMIC_RELAXED))
        return 0;
    ++sync->requests;
    return 1;
}
