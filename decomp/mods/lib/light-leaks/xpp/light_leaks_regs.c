/* lib/light-leaks's X-Processor Pro body (lib.json "xpp"): the newest lib/light-leaks (origin/main
 * b922f15a47: the RANDOM model, LOW/MID/HIGH, bilinear upsampling; light_leaks_x70.c and include/ here,
 * verbatim but for the node capacity, a 6000 x 4000 frame's), compiled with core registers only, as lib/halation/xpp/halation_regs.c: the pass (light-leaks) runs on the still JPEG begin
 * handler's task (lib/still-passes/xpp), whose VFP/NEON context is unknown. Same integer arithmetic.
 */
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing")      /* lib.json "flags" (XPP builds apply only the fixed list) */
/* No memset/memcpy calls for zeroing loops: lib/libc is built with NEON allowed and its memset uses it. */
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#include "light_leaks_x70.c"

/* Rows are independent. A NULL row buffer counts the tiles from the
 * same node field without evaluating their pixels. */
static int apply_rows(unsigned char *pixels, unsigned int stride, unsigned int width,
                      const struct x70_leak_plan *plan, const struct x70_leak_field *field,
                      u32 first, u32 end)
{
    u32 weights[CELL], i, tiles = 0, tile_columns, tj, expired, y;
    const unsigned char *luma, *cb_map, *cr_map;
    for (i = 0; i < CELL; ++i) {
        u32 n = (2 * i + 1) * 128 / CELL;                 /* Q8 position of the pixel's center */
        weights[i] = plan->random ? n : (n * n * (768 - 2 * n) + 32768) >> 16;
    }
    expired = plan->expired;
    luma = plan->luma; cb_map = plan->cb; cr_map = plan->cr;
    tile_columns = (width + CELL - 1) / CELL;
    for (y = first; y < end; y += pixels ? 1 : CELL) {
        u32 ti = y / CELL, y0 = ti * CELL;
        s32 wy = (s32)weights[y - y0], uy = 256 - wy;
        u32 *row = pixels ? (u32 *)(pixels + (y - first) * stride) : 0;
        u32 hash_y = y * 0x5f356495u;
        for (tj = 0; tj < tile_columns; ++tj) {
            u32 x0 = tj * CELL, x1 = x0 + CELL > width ? width : x0 + CELL, x;
            u32 n00 = ti * X70_LEAK_NODE_COLUMNS + tj, n01 = n00 + 1, n10 = n00 + X70_LEAK_NODE_COLUMNS, n11 = n10 + 1;
            s32 ky[4], kb[4], kr[4], ya, yb, ba, bb, ra, rb, dy, db, dr;
            u32 hash_x = x0 * 0x1f123bb5u;
            ky[0] = field->y[n00]; ky[1] = field->y[n01]; ky[2] = field->y[n10]; ky[3] = field->y[n11];
            kb[0] = field->cb[n00]; kb[1] = field->cb[n01]; kb[2] = field->cb[n10]; kb[3] = field->cb[n11];
            kr[0] = field->cr[n00]; kr[1] = field->cr[n01]; kr[2] = field->cr[n10]; kr[3] = field->cr[n11];
            if (!expired && !(ky[0] | ky[1] | ky[2] | ky[3]) &&
                !(kb[0] | kb[1] | kb[2] | kb[3]) && !(kr[0] | kr[1] | kr[2] | kr[3]))
                continue;
            if (y == y0)
                ++tiles;
            if (!row)
                continue;
            ya = ky[0] * uy + ky[2] * wy; yb = ky[1] * uy + ky[3] * wy;
            ba = kb[0] * uy + kb[2] * wy; bb = kb[1] * uy + kb[3] * wy;
            ra = kr[0] * uy + kr[2] * wy; rb = kr[1] * uy + kr[3] * wy;
            dy = yb - ya; db = bb - ba; dr = rb - ra;
            if (!(ya | yb | ba | bb | ra | rb)) {
                /* A row of the tile with no light: nothing (light only), or the expired maps alone (every la, lb
                 * and lr would be 0, so light_pair would not run): the same bytes without the light arithmetic. */
                if (expired)
                    for (x = x0; x < x1; x += 2) {
                        u32 pixel = row[x >> 1];
                        row[x >> 1] = luma[pixel & 255] | luma[(pixel >> 8) & 255] << 8 |
                                      cb_map[(pixel >> 16) & 255] << 16 | (u32)cr_map[pixel >> 24] << 24;
                    }
                continue;
            }
            if (!expired) {
                for (x = x0; x < x1; x += 2, hash_x += 2 * 0x1f123bb5u) {
                    s32 wx = (s32)weights[x - x0];
                    s32 la0 = ya * 256 + dy * wx, la1 = ya * 256 + dy * (s32)weights[x + 1 - x0];   /* Q16 */
                    s32 lb = ba * 256 + db * wx, lr = ra * 256 + dr * wx;
                    if (la0 | la1 | lb | lr)
                        row[x >> 1] = light_pair(row[x >> 1], la0, la1, lb, lr, hash_x ^ hash_y);
                }
                continue;
            }
            for (x = x0; x < x1; x += 2, hash_x += 2 * 0x1f123bb5u) {
                u32 pixel = row[x >> 1];
                s32 wx = (s32)weights[x - x0];
                s32 la0 = ya * 256 + dy * wx, la1 = ya * 256 + dy * (s32)weights[x + 1 - x0];
                s32 lb = ba * 256 + db * wx, lr = ra * 256 + dr * wx;
                pixel = luma[pixel & 255] | luma[(pixel >> 8) & 255] << 8 | cb_map[(pixel >> 16) & 255] << 16 |
                        (u32)cr_map[pixel >> 24] << 24;
                if (la0 | la1 | lb | lr)
                    pixel = light_pair(pixel, la0, la1, lb, lr, hash_x ^ hash_y);
                row[x >> 1] = pixel;
            }
        }
    }
    return (int)tiles;
}

void x70_leak_rows(const struct x70_leak_plan *plan, const struct x70_leak_field *field,
                   unsigned char *rows, unsigned int stride, unsigned int width,
                   unsigned int first, unsigned int count)
{
    (void)apply_rows(rows, stride, width, plan, field, first, first + count);
}

int x70_leak_tiles(const struct x70_leak_plan *plan, const struct x70_leak_field *field,
                   unsigned int width, unsigned int height)
{
    return apply_rows(0, 0, width, plan, field, 0, height);
}

/* A node map at a preview pixel's center, bilinear, Q16. */
static s32 small_light(const signed char *map, u32 node, s32 wx, s32 wy)
{
    s32 upper = map[node] * (256 - wx) + map[node + 1] * wx;
    s32 lower = map[node + X70_LEAK_NODE_COLUMNS] * (256 - wx) + map[node + X70_LEAK_NODE_COLUMNS + 1] * wx;
    return upper * (256 - wy) + lower * wy;
}

void x70_leak_small_rows(const struct x70_leak_plan *plan, const struct x70_leak_field *field,
                         unsigned char *rows, unsigned int stride, unsigned int width,
                         unsigned int first, unsigned int count)
{
    _Static_assert(CELL % X70_LEAK_SMALL_SCALE == 0, "preview pixels per node");
    for (u32 y = first; y < first + count; ++y) {
        u32 *row = (u32 *)(rows + (y - first) * stride);
        u32 at_y = y * X70_LEAK_SMALL_SCALE + X70_LEAK_SMALL_SCALE / 2;
        s32 wy = (s32)(at_y % CELL * 256u / CELL);
        for (u32 x = 0; x < width; x += 2) {
            s32 luma[2], cb = 0, cr = 0;
            u32 pixel = row[x >> 1];
            for (u32 k = 0; k < 2; ++k) {
                u32 at_x = (x + k) * X70_LEAK_SMALL_SCALE + X70_LEAK_SMALL_SCALE / 2;
                u32 node = at_y / CELL * X70_LEAK_NODE_COLUMNS + at_x / CELL;
                s32 wx = (s32)(at_x % CELL * 256u / CELL);
                const unsigned char *y0 = field->y + node, *y1 = y0 + X70_LEAK_NODE_COLUMNS;
                luma[k] = (y0[0] * (256 - wx) + y0[1] * wx) * (256 - wy) + (y1[0] * (256 - wx) + y1[1] * wx) * wy;
                if (!k) {
                    cb = small_light(field->cb, node, wx, wy);
                    cr = small_light(field->cr, node, wx, wy);
                }
            }
            if (plan->expired)
                pixel = plan->luma[pixel & 255] | plan->luma[(pixel >> 8) & 255] << 8 |
                        plan->cb[(pixel >> 16) & 255] << 16 | (u32)plan->cr[pixel >> 24] << 24;
            if (luma[0] | luma[1] | cb | cr)
                pixel = light_pair(pixel, luma[0], luma[1], cb, cr, x * 0x1f123bb5u ^ y * 0x5f356495u);
            row[x >> 1] = pixel;
        }
    }
}
