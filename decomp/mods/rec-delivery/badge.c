#include "badge.h"

#define DARK 0x0b1016d4u
#define CYAN 0x46e2ffffu
#define AMBER 0xffc266ffu

/* Small masks keep the shooting indicator independent of the font worker
 * and the temporarily borrowed text buffer during a capture. */
static void digit(unsigned *pixels, unsigned pitch, unsigned x, unsigned value)
{
    static const unsigned short masks[] = {
        075557, 026227, 071747, 071717, 055711,
        074717, 074757, 071111, 075757, 075717
    };
    for (unsigned y = 0; y < 5; ++y)
        for (unsigned i = 0; i < 3; ++i)
            if (masks[value] & (1u << (14 - 3 * y - i))) {
                unsigned *p = pixels + (6 + 2 * y) * pitch + x + 2 * i;
                p[0] = p[1] = p[pitch] = p[pitch + 1] = ~0u;
            }
}

/* Double the 4x6 letters. W needs a fifth column for its center. */
static void warning(unsigned *pixels, unsigned width, enum FM_RecIndicatorPhase phase)
{
    static const unsigned char letters[][6] = {
        {14,9,9,14,8,8}, /* P */
        {6,9,9,15,9,9},  /* A */
        {15,6,6,6,6,15}, /* I */
        {14,9,9,14,10,9}, /* R */
        {7,8,8,11,9,7},  /* G */
        {9,13,13,11,11,9}, /* N */
        {6,9,9,9,9,6},   /* O */
        {17,17,17,21,21,10}, /* W */
        {0,0,0,15,0,0},  /* - */
        {15,8,14,8,8,8}, /* F */
    };
    static const unsigned char pair_again[] = {0,1,2,3,1,4,1,2,5};
    static const unsigned char no_wifi[] = {5,6,7,2,8,9,2};
    int pair = phase == FM_REC_PAIR_AGAIN;
    const unsigned char *message = pair ? pair_again : no_wifi;
    unsigned count = pair ? sizeof pair_again : sizeof no_wifi;
    for (unsigned i = 0; i < count; ++i) {
        unsigned left = 2 + 10 * i + (i >= (pair ? 4 : 2) ? 4 : 0);
        unsigned columns = !pair && i == 2 ? 5 : 4;
        if (!pair && i > 2) left += 2;
        for (unsigned y = 0; y < 6; ++y)
            for (unsigned x = 0; x < columns; ++x)
                if (letters[message[i]][y] & (1u << (columns - 1 - x))) {
                    unsigned *p = pixels + (1 + 2 * y) * width + left + 2 * x;
                    p[0] = p[1] = p[width] = p[width + 1] = AMBER;
                }
    }
}

unsigned FM_RecBadge_render(unsigned *pixels, enum FM_RecIndicatorPhase phase,
                            unsigned queued, unsigned eighths)
{
    static const unsigned short phone[] = {
        0x1f8,0x3fc,0x30c,0x30c,0x30c,0x30c,0x30c,0x30c,0x30c,0x30c,0x37c,0x30c,0x3fc,0x1f8
    };
    static const unsigned short symbol[][12] = {
        {0,0,0,0,0,0x666,0x666,0,0,0,0,0},
        {0x030,0x078,0x0fc,0x1fe,0x333,0x030,0x030,0x030,0x030,0x030,0x030,0},
        {0x0f0,0x1fa,0x31e,0x60e,0x61e,0x600,0x606,0x30c,0x1f8,0x0f0,0,0}
    };
    if (phase < FM_REC_CONTACTING || phase > FM_REC_PAIR_AGAIN || !queued || queued > 64) return 0;
    unsigned width = queued < 10 ? 46 : FM_REC_BADGE_WIDTH;
    if (phase == FM_REC_PAIR_AGAIN) width = FM_REC_WARNING_WIDTH;
    if (phase == FM_REC_NO_WIFI) width = FM_REC_WARNING_WIDTH - 18;
    unsigned ink = phase == FM_REC_RETRY ? AMBER : phase == FM_REC_SENDING ? CYAN : ~0u;
    if (phase >= FM_REC_NO_WIFI) {
        for (unsigned i = 0; i < width * FM_REC_WARNING_HEIGHT; ++i) pixels[i] = DARK;
        warning(pixels, width, phase);
        return width;
    }
    for (unsigned y = 0; y < FM_REC_BADGE_HEIGHT; ++y) {
        unsigned edge = y < 12 ? y : 23 - y;
        unsigned inset = !edge ? 3 : edge < 3 ? 1 : 0;
        unsigned *row = pixels + width * y;
        for (unsigned x = 0; x < width; ++x)
            row[x] = x < inset || x >= width - inset ? 0 : DARK;
        for (unsigned x = 0; x < 12; ++x) {
            if (y >= 4 && y < 18 && (phone[y - 4] & (0x800u >> x))) row[x + 3] = ~0u;
            if (y >= 5 && y < 17 && (symbol[phase - 1][y - 5] & (0x800u >> x))) row[x + 16] = ink;
        }
        if (phase == FM_REC_SENDING && (y == 20 || y == 21))
            for (unsigned x = 4; x < width - 4; ++x)
                row[x] = (x - 4) * 8 < (width - 8) * eighths ? CYAN : 0x687580ffu;
    }
    if (queued >= 10) digit(pixels, width, 31, queued / 10);
    digit(pixels, width, width - 13, queued % 10);
    return width;
}
