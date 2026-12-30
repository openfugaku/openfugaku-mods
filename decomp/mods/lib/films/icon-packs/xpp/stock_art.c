/* X100F 2.12 STOCK artwork for Neutral and LEICA X: the planned cut of a MONOCHROME template
 * (stock_art.py), replayed on the camera's own template bytes. The old letters' subpaths are
 * left out, ours are appended to the path the plan names, and a path left empty is dropped,
 * as lib/films/film_icons.py does on the X70. A template whose paths, subpaths or segments
 * differ from the plan is refused (size 0).
 */
#include "film_stock_art.h"

static unsigned int get32(const unsigned char *p)
{
    return p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

static void put32(unsigned char *p, unsigned int value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

/* Floats per segment: CLOSE 0, MOVE 2, LINE 2, CUBIC 6; -1 for anything else. */
static int floats(unsigned int segment)
{
    return segment == 0 ? 0 : segment == 2 || segment == 4 ? 2 : segment == 12 ? 6 : -1;
}

static unsigned int record_size(unsigned int segments, unsigned int coordinate_bytes)
{
    return 52 + segments + 4 - segments % 4 + coordinate_bytes;
}

static int dropped(const struct film_stock_art *art, unsigned int path, int subpath)
{
    unsigned int i;
    for (i = 0; i < art->drops; ++i)
        if (art->drop[i].path == path && (int)art->drop[i].subpath == subpath) return 1;
    return 0;
}

/* One pass: sizes only when out is 0. */
static unsigned int cut(unsigned char *out, const struct film_stock_art *art, const unsigned char *t)
{
    unsigned int at, prefix, src, n, kept = 0, p, i, k;
    if (!t || t[0] != 'G' || t[1] != 'V' || t[2] != 'F' || t[3] != 'F' || get32(t + 0x10) != 56 ||
        get32(t + 0x1c) != 0 || art->paths > FILM_STOCK_ART_PATHS || get32(t + 0x14) != art->paths + 1u)
        return 0;
    at = 56 + 36 * get32(t + 0x18);
    prefix = at + record_size(get32(t + at + 44), get32(t + at + 48));
    if (prefix > 0x400) return 0;
    if (out) for (i = 0; i < prefix; ++i) out[i] = t[i];
    n = prefix;
    src = prefix;
    for (p = 0; p < art->paths; ++p) {
        const unsigned char *segments = t + src + 52;
        unsigned int count = get32(t + src + 44), bytes = get32(t + src + 48);
        const unsigned char *coordinates = segments + count + 4 - count % 4;
        unsigned int out_segments = 0, out_bytes = 0, used = 0, subpaths = 0;
        int subpath = -1;
        unsigned char *record = out ? out + n : 0, *seg_out = 0, *coord_out = 0;
        if (count != art->shape[p].segments || count > 0x1000 || bytes > 0x4000) return 0;
        /* Count first: the record's sizes come before its data. */
        for (i = 0; i < count; ++i) {
            int f = floats(segments[i]);
            if (f < 0) return 0;
            if (segments[i] == 2) { ++subpath; ++subpaths; }
            if (!dropped(art, p, subpath)) { ++out_segments; out_bytes += 4u * (unsigned int)f; }
            used += 4u * (unsigned int)f;
        }
        if (used != bytes || subpaths != art->shape[p].subpaths) return 0;
        for (k = art->ring; k < art->ring + art->rings; ++k)
            if (film_stock_rings[k].path == p) {
                out_segments += film_stock_rings[k].points + 1u;
                out_bytes += 8u * film_stock_rings[k].points;
            }
        if (out_segments) {
            if (out) {
                for (i = 0; i < 52; ++i) record[i] = t[src + i];
                put32(record + 44, out_segments);
                put32(record + 48, out_bytes);
                seg_out = record + 52;
                coord_out = seg_out + out_segments + 4 - out_segments % 4;
                subpath = -1;
                for (i = 0, used = 0; i < count; ++i) {
                    unsigned int f = 4u * (unsigned int)floats(segments[i]), b;
                    if (segments[i] == 2) ++subpath;
                    if (!dropped(art, p, subpath)) {
                        *seg_out++ = segments[i];
                        for (b = 0; b < f; ++b) *coord_out++ = coordinates[used + b];
                    }
                    used += f;
                }
                for (k = art->ring; k < art->ring + art->rings; ++k) {
                    const struct film_stock_ring *ring = &film_stock_rings[k];
                    union { float f; unsigned int u; } v;
                    if (ring->path != p) continue;
                    for (i = 0; i < ring->points; ++i) {
                        *seg_out++ = i ? 4 : 2;
                        v.f = (float)ring->xy[2 * i] * (1.0f / 64.0f);
                        put32(coord_out, v.u);
                        v.f = (float)ring->xy[2 * i + 1] * (-1.0f / 64.0f);
                        put32(coord_out + 4, v.u);
                        coord_out += 8;
                    }
                    *seg_out++ = 0;
                }
                for (i = 4 - out_segments % 4; i; --i) *seg_out++ = 0;
            }
            n += record_size(out_segments, out_bytes);
            ++kept;
        }
        src += record_size(count, bytes);
    }
    if (out) put32(out + 0x14, kept + 1);
    return n;
}

unsigned int film_stock_art_size(const struct film_stock_art *art, const unsigned char *template_blob)
{
    return cut(0, art, template_blob);
}

unsigned int film_stock_art_build(unsigned char *out, const struct film_stock_art *art,
                                  const unsigned char *template_blob)
{
    return cut(out, art, template_blob);
}
