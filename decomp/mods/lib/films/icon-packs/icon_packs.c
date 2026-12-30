/* FILM ICONS packs: build the selected pack's GVFF blobs and answer the film
 * icon resource ids with them (film_icon_packs.h, README.md). */
#ifndef FILM_ICON_PACKS_HOST
#ifdef XPP_TARGET
/* X100F 2.12: stock's own icon data, past the alias (xpp/icons_x100f.c). */
#include "x70_lifetime.h"
const void *film_icon_pack_stock_blob(unsigned int id);
#define ov48b_bitmap_data(id) ((unsigned short *)film_icon_pack_stock_blob(id))
/* lib/lifetime has no heap on this body: stock's malloc (xpp/icons_x100f.c), task context. */
void *film_icon_pack_heap(unsigned int bytes);
void film_icon_pack_heap_free(void *block);
#define x70_malloc film_icon_pack_heap
#define x70_free film_icon_pack_heap_free
#else
#include "api.h"
#include "x70_lifetime.h"
#endif
#else
/* Host tests (test_icon_packs.py) supply these. */
unsigned short *ov48b_bitmap_data(unsigned int resource);
void *x70_malloc(unsigned int bytes);
void x70_free(void *block);
#endif
#include "film_icon_packs.h"
#include "x70_bitmaps.h"
#include "x70_vectors.h"
#include "fm_word_access.h"

#define RECORD_WORDS 13
#define NO_DASH 0x29au
#define EVEN_ODD 0x1900u
#define OUTLINE_075 0x3f400000u   /* 0.75f: stock's outline stroke */
#define ONE 0x3f800000u
#define RED 0u
#define BLACK 1u

static const unsigned int ink_records[2] = {FILM_ICON_PACK_INK_RECORD_PICKER, FILM_ICON_PACK_INK_RECORD_Q};

int film_icon_pack_check_template(const unsigned char *t, unsigned int style)
{
    static const unsigned int paints[2][4] = {{ONE, 0, 0, ONE}, {0, 0, 0, ONE}};
    unsigned int i, ink, end;
    if (!t || style > 1 || t[0] != 'G' || t[1] != 'V' || t[2] != 'F' || t[3] != 'F' ||
        FM_readLe32(t + 0x10) != 56 || FM_readLe32(t + 0x18) != 3 || FM_readLe32(t + 0x1c) != 0 ||
        FM_readLe32(t + 0x14) < 2)
        return FILM_ICON_PACK_TEMPLATE;
    for (i = 0; i < 4; ++i)
        if (FM_readLe32(t + 56 + 36 * RED + 8 + 4 * i) != paints[0][i] ||
            FM_readLe32(t + 56 + 36 * BLACK + 8 + 4 * i) != paints[1][i])
            return FILM_ICON_PACK_TEMPLATE;
    /* Background: one closed rectangle (5 segments, 4 points) ending at PREFIX. */
    if (FM_readLe32(t + 164 + 44) != 5 || FM_readLe32(t + 164 + 48) != 32 ||
        164 + 52 + 8 + 32 != FILM_ICON_PACK_PREFIX)
        return FILM_ICON_PACK_TEMPLATE;
    /* The ink record the builder copies: a filled and stroked path, no dash. */
    ink = ink_records[style];
    for (end = FILM_ICON_PACK_PREFIX, i = 1; i < FM_readLe32(t + 0x14) && end < ink; ++i) {
        unsigned int segments = FM_readLe32(t + end + 44);
        end += 52 + segments + 4 - segments % 4 + FM_readLe32(t + end + 48);
    }
    if (end != ink || FM_readLe32(t + ink + 20) != NO_DASH || (FM_readLe32(t + ink) & 3) != 3)
        return FILM_ICON_PACK_TEMPLATE;
    return 0;
}

unsigned int film_icon_pack_blob_size(const struct film_icon_pack *pack, unsigned int slug)
{
    const unsigned char *s = pack->shapes + pack->icons[slug].shape;
    unsigned int paths = *s++, size = FILM_ICON_PACK_PREFIX;
    while (paths--) {
        unsigned int rings = *s++, segments = 0, points = 0;
        while (rings--) {
            unsigned int count = *s++;
            segments += count + 1;
            points += count;
        }
        size += 52 + segments + 4 - segments % 4 + 8 * points;
    }
    return size;
}

/* One coordinate: an int32 in 2^-FIXED_SHIFT units, rounded to float once,
 * then an exact power-of-two scale (film_icon_packs.py coordinate()). */
static unsigned char *coordinate(unsigned char *out, int point, int scale, int offset, int negate)
{
    union { float f; unsigned int u; } value;
    value.f = (float)(point * scale + offset) * (1.0f / (float)(1 << FILM_ICON_PACK_FIXED_SHIFT));
    if (negate) value.f = -value.f;
    FM_writeLe32(out, value.u);
    return out + 4;
}

static unsigned int build_blob(unsigned char *out, const struct film_icon_pack *pack, unsigned int slug,
                               const unsigned char *t, unsigned int ink_record, int scale, int dx, int dy)
{
    const struct film_icon_pack_icon *icon = &pack->icons[slug];
    const unsigned char *s = pack->shapes + icon->shape;
    const short *p = pack->points + 2 * icon->point;
    unsigned int record[RECORD_WORDS], i, paths = *s++;
    unsigned char *at = out;
    for (i = 0; i < FILM_ICON_PACK_PREFIX; ++i) *at++ = t[i];
    FM_writeLe32(out + 0x14, 1 + paths);
    for (i = 0; i < RECORD_WORDS; ++i) record[i] = FM_readLe32(t + ink_record + 4 * i);
    record[0] = 3;          /* stroke and fill */
    record[3] = RED;        /* outline key */
    record[4] = BLACK;      /* ink key */
    record[6] = EVEN_ODD;
    record[9] = OUTLINE_075;
    while (paths--) {
        const unsigned char *rings = s + 1;
        unsigned int count = *s, segments = 0, points = 0, r, k;
        for (r = 0; r < count; ++r) {
            segments += rings[r] + 1;
            points += rings[r];
        }
        record[11] = segments;
        record[12] = 8 * points;
        for (i = 0; i < RECORD_WORDS; ++i) { FM_writeLe32(at, record[i]); at += 4; }
        for (r = 0; r < count; ++r) {
            *at++ = 2;
            for (k = 1; k < rings[r]; ++k) *at++ = 4;
            *at++ = 0;
        }
        for (i = 4 - segments % 4; i; --i) *at++ = 0;
        for (k = 0; k < points; ++k, p += 2) {
            at = coordinate(at, p[0], scale, dx, 0);
            at = coordinate(at, p[1], scale, dy, 1);
        }
        s = rings + count;
    }
    return (unsigned int)(at - out);
}

unsigned int film_icon_pack_build(unsigned char *out, const struct film_icon_pack *pack,
                                  unsigned int slug, unsigned int style, const unsigned char *t)
{
    const struct film_icon_pack_icon *icon = &pack->icons[slug];
    return build_blob(out, pack, slug, t, ink_records[style], style ? icon->scale : FILM_ICON_PACK_SCALE_ONE,
                      style ? icon->dx : 0, style ? icon->dy : 0);
}

/* Named for walkthroughs: the drawn pack and each built pack's blobs. */
static const unsigned char *templates[2];
const unsigned char *film_icon_pack_blobs[FILM_ICON_PACKS][FILM_ICON_PACK_SLUGS][2];
static unsigned char built[FILM_ICON_PACKS];
#ifdef XPP_TARGET
static void *storage_of[FILM_ICON_PACKS];
static unsigned int storage_bytes[FILM_ICON_PACKS];
/* X100F I.Q. row value strips (150x42): the picker art in the stock strip's container, at
 * the strip's left, centered in its 42 rows (VALUE_DY). */
static const unsigned char *value_template;
const unsigned char *film_icon_pack_value_blobs[FILM_ICON_PACKS][FILM_ICON_PACK_SLUGS];
#define VALUE_DY (3 << FILM_ICON_PACK_FIXED_SHIFT)

static unsigned int value_bytes(const struct film_icon_pack *pack)
{
    unsigned int slug, bytes = 0;
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        if (film_icon_pack_value_ids[slug])
            bytes += (film_icon_pack_blob_size(pack, slug) + FILM_ICON_PACK_ALIGN - 1) & ~(FILM_ICON_PACK_ALIGN - 1);
    return bytes;
}
#endif
volatile unsigned int film_icon_pack_active;
unsigned int film_icon_pack_heap_bytes;
int film_icon_pack_status;

static char monogram_letters[FILM_ICON_MONOGRAM_SLOTS][5];
static unsigned char monogram_generation[FILM_ICON_MONOGRAM_SLOTS];
/* Each generation's letters, so letters that return reuse their blobs. */
static char generation_letters[FILM_ICON_MONOGRAM_GENERATIONS][5];
static struct x70_bitmap_resource monogram_resources[FILM_ICON_MONOGRAM_GENERATIONS][2];
static struct x70_bitmap_resource editor_resources[FILM_ICON_PACK_SLUGS];
static unsigned int monogram_generations;
int film_icon_monogram_status;

static unsigned int bitmap_resource_id(const void *resource)
{ return (unsigned int)(__UINTPTR_TYPE__)resource; }
static int find_templates(void);

static unsigned int monogram_counts(const char *letters, unsigned int *segments, unsigned int *points);

static unsigned char *monogram_point(unsigned char *out, int x64, int y64, unsigned int style)
{
    union { float f; unsigned int u; } value;
    value.f = (float)x64 / 64.0f;
    if (style) value.f = value.f * (4.0f / 3.0f) + 16.0f;
    FM_writeLe32(out, value.u);
    value.f = -(float)y64 / 64.0f;
    if (style) value.f *= 4.0f / 3.0f;
    FM_writeLe32(out + 4, value.u);
    return out + 8;
}

/* Build a single palette-aware outline path. Glyph strokes come from the
 * same authored chamfered alphabet as TILES; lower-case letters are small
 * caps regardless of their position in the name. Segments and points are
 * written straight into `out`: this runs on event callbacks' small stacks. */
static unsigned int build_monogram(unsigned char *out, const char *letters,
                                  unsigned int style, const unsigned char *t)
{
    unsigned char *segments, *sp, *cp;
    unsigned int segment_count = 0, point_count = 0, n, i, j, k, at, rings, count, segment_total, point_total;
    unsigned int record[RECORD_WORDS];
    float advance, total, x, y, sx, sy;
    const short frame[2][20][2] = {
        {{16,6},{56,6},{59,7},{62,9},{63,11},{64,14},{64,58},{63,61},{62,63},{59,65},
         {56,66},{16,66},{13,65},{10,63},{9,61},{8,58},{8,14},{9,11},{10,9},{13,7}},
        {{16,10},{56,10},{58,11},{59,12},{60,14},{60,58},{59,60},{58,61},{56,62},
         {16,62},{14,61},{11,60},{10,58},{10,14},{11,12},{14,11}}
    };
    const unsigned int frame_counts[2] = {20,16};
    n = monogram_counts(letters, &segment_total, &point_total);
    if (!n) return 0;
    segments = sp = out + FILM_ICON_PACK_PREFIX + 4 * RECORD_WORDS;
    cp = segments + segment_total + 4 - segment_total % 4;
    /* The outer contour and inner contour make the rounded-square plate. */
    for (i = 0; i < 2; ++i) {
        *sp++ = 2; ++segment_count;
        for (j = 0; j < frame_counts[i]; ++j) { if (j) { *sp++ = 4; ++segment_count; } cp = monogram_point(cp, frame[i][j][0] * 32, frame[i][j][1] * 32, style); ++point_count; }
        *sp++ = 0; ++segment_count;
    }
    advance = n == 1 ? 9.0f : n == 2 ? 7.0f : n == 3 ? 5.9f : 5.2f;
    total = advance * (n - 1) + 4.0f;
    x = 18.0f - total / 2.0f;
    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)letters[i];
        unsigned int lower = ch >= 'a' && ch <= 'z';
        unsigned int letter;
        const unsigned char *data;
        if (!(lower || (ch >= 'A' && ch <= 'Z'))) return 0;
        letter = lower ? ch - 'a' : ch - 'A';
        data = film_monogram_data + film_monogram_offsets[letter];
        rings = *data++;
        sx = (advance - (n == 1 ? 0.0f : 1.0f)) / 4.0f;
        sy = lower ? 1.35f : 1.8f;
        y = lower ? 18.0f : 15.0f;
        for (j = 0; j < rings; ++j) {
            count = *data++;
            *sp++ = 2; ++segment_count;
            for (k = 0; k < count; ++k) {
                int gx = *data++, gy = *data++;
                if (k) { *sp++ = 4; ++segment_count; }
                cp = monogram_point(cp, (int)((x + gx * sx / 16.0f) * 64.0f), (int)((y + gy * sy / 16.0f) * 64.0f), style);
                ++point_count;
            }
            *sp++ = 0; ++segment_count;
        }
        x += advance;
    }
    if (segment_count != segment_total || point_count != point_total) return 0;
    for (i = 0; i < FILM_ICON_PACK_PREFIX; ++i) out[i] = t[i];
    FM_writeLe32(out + 0x14, 2);
    at = 0;
    for (i = 0; i < RECORD_WORDS; ++i) record[i] = FM_readLe32(t + ink_records[style] + 4 * i);
    record[0] = 2; record[3] = RED; record[4] = BLACK; record[6] = EVEN_ODD;
    record[11] = segment_count; record[12] = point_count * 8;
    for (i = 0; i < RECORD_WORDS; ++i) { FM_writeLe32(out + FILM_ICON_PACK_PREFIX + at, record[i]); at += 4; }
    at += segment_count;
    for (i = 4 - segment_count % 4; i; --i) out[FILM_ICON_PACK_PREFIX + at++] = 0;
    return FILM_ICON_PACK_PREFIX + at + point_count * 8;
}

/* The outline's segment and point counts: the plate's two contours, then
 * each letter's rings, a move, one line per further point and a close. */
static unsigned int monogram_counts(const char *letters, unsigned int *segments, unsigned int *points)
{
    unsigned int n = 0, i, j, rings;
    *points = 36;
    *segments = 38;
    if (!letters || !*letters) return 0;
    while (letters[n] && n < 4) ++n;
    if (!n || letters[n]) return 0;
    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)letters[i];
        unsigned int letter;
        const unsigned char *data;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) return 0;
        letter = ch >= 'a' ? ch - 'a' : ch - 'A';
        data = film_monogram_data + film_monogram_offsets[letter];
        rings = *data++;
        for (j = 0; j < rings; ++j) {
            unsigned int count = *data++;
            *points += count;
            *segments += count + 1;
            data += 2 * count;
        }
    }
    return n;
}

static unsigned int monogram_size(const char *letters)
{
    unsigned int segments, points;
    if (!monogram_counts(letters, &segments, &points)) return 0;
    return FILM_ICON_PACK_PREFIX + 52 + segments + 4 - segments % 4 + 8 * points;
}

unsigned int film_icon_monogram_id(unsigned int slot, unsigned int style)
{
    if (slot >= FILM_ICON_MONOGRAM_SLOTS || style >= 2 || !monogram_letters[slot][0]) return 0;
    return bitmap_resource_id(&monogram_resources[monogram_generation[slot]][style]);
}

int film_icon_monogram_update(unsigned int slot, const char *letters)
{
    unsigned int style, size, stride, i, length;
    unsigned char *storage, *at;
    const unsigned char *new_blobs[2];
    if (slot >= FILM_ICON_MONOGRAM_SLOTS || !letters)
        return film_icon_monogram_status = FILM_ICON_PACK_INVALID;
    for (i = 0; i < 5 && letters[i]; ++i) ;
    if (i > 4) return film_icon_monogram_status = FILM_ICON_PACK_INVALID;
    length = i;
    if (!i) { monogram_letters[slot][0] = 0; return film_icon_monogram_status = 0; }
    if (i < 5 && !letters[i]) {
        unsigned int same = 1;
        for (style = 0; style < 5; ++style)
            if (monogram_letters[slot][style] != (style < length ? letters[style] : 0)) same = 0;
        if (same) return film_icon_monogram_status = 0;
    }
    size = monogram_size(letters);
    if (!size) return film_icon_monogram_status = FILM_ICON_PACK_INVALID;
    /* Letters seen before keep their blobs: reloads that move films between
     * slots, and letters typed again, take no new generation. */
    for (i = 0; i < monogram_generations; ++i) {
        unsigned int same = 1;
        for (style = 0; style < 5; ++style)
            if (generation_letters[i][style] != (style < length ? letters[style] : 0)) same = 0;
        if (same) {
            monogram_generation[slot] = (unsigned char)i;
            for (style = 0; style < 5; ++style) monogram_letters[slot][style] = generation_letters[i][style];
            return film_icon_monogram_status = 0;
        }
    }
    /* Stock objects cache by data pointer. Focal's atlas caches by descriptor
     * ID. Both stay immutable until TEARDOWN, within the generation budget. */
    if (monogram_generations >= FILM_ICON_MONOGRAM_GENERATIONS)
        return film_icon_monogram_status = FILM_ICON_MONOGRAM_LIMIT;
    stride = (size + FILM_ICON_PACK_ALIGN - 1) & ~(FILM_ICON_PACK_ALIGN - 1);
    if (find_templates()) return film_icon_monogram_status = FILM_ICON_PACK_TEMPLATE;
    storage = x70_malloc(2 * stride + FILM_ICON_PACK_ALIGN);
    if (!storage) return film_icon_monogram_status = FILM_ICON_PACK_NO_MEMORY;
    at = storage + ((FILM_ICON_PACK_ALIGN - (__UINTPTR_TYPE__)storage % FILM_ICON_PACK_ALIGN) % FILM_ICON_PACK_ALIGN);
    for (style = 0; style < 2; ++style) {
        if (build_monogram(at + style * stride, letters, style, templates[style]) != size) {
            x70_free(storage);
            return film_icon_monogram_status = FILM_ICON_PACK_INVALID;
        }
        new_blobs[style] = at + style * stride;
    }
    for (style = 0; style < 2; ++style) {
        struct x70_bitmap_resource *resource = &monogram_resources[monogram_generations][style];
        resource->magic = X70_BITMAP_RESOURCE_MAGIC;
        resource->width = style ? 80 : 36;
        resource->height = style ? 48 : 36;
        resource->data = new_blobs[style];
        resource->size = size;
        resource->prepare = 0;
    }
    monogram_generation[slot] = (unsigned char)monogram_generations;
    for (i = 0; i < 5; ++i) monogram_letters[slot][i] = generation_letters[monogram_generations][i] = i < length ? letters[i] : 0;
    ++monogram_generations;
    film_icon_pack_heap_bytes += 2 * stride + FILM_ICON_PACK_ALIGN;
    return film_icon_monogram_status = 0;
}

unsigned int film_icon_pack_current(void) { return film_icon_pack_active; }

static unsigned int stock_only;   /* 1 while the templates are read: alias nothing */

static int find_templates(void)
{
    static const unsigned int ids[2] = {FILM_ICON_PACK_TEMPLATE_PICKER, FILM_ICON_PACK_TEMPLATE_Q};
    unsigned int style;
    if (templates[0] && templates[1]) return 0;
    /* Read before any pack answers: MONOCHROME's own ids are film icons. */
    if (film_icon_pack_active) return FILM_ICON_PACK_TEMPLATE;
    /* MONOCHROME's own ids are restyled STOCK icons now: read the real ones. */
    stock_only = 1;
    for (style = 0; style < 2; ++style) {
        const unsigned char *t = (const unsigned char *)ov48b_bitmap_data(ids[style]);
        if (film_icon_pack_check_template(t, style)) { stock_only = 0; return FILM_ICON_PACK_TEMPLATE; }
        templates[style] = t;
    }
#ifdef XPP_TARGET
    value_template = (const unsigned char *)ov48b_bitmap_data(FILM_ICON_PACK_TEMPLATE_VALUE);
    if (film_icon_pack_check_template(value_template, 0)) value_template = 0;   /* no strips, packs still drawn */
#endif
    stock_only = 0;
    return 0;
}

static int build_pack(unsigned int index)
{
    const struct film_icon_pack *pack = &film_icon_packs[index];
    unsigned char *storage, *at;
    unsigned int slug, style;
    int status = find_templates();
    if (status) return status;
    /* Kept until TEARDOWN: stock's drawn objects key on these addresses, so
     * a pack's blobs never move and never reuse another pack's memory. */
#ifdef XPP_TARGET
    unsigned int bytes = pack->bytes + (value_template ? value_bytes(pack) : 0) + FILM_ICON_PACK_ALIGN;
#else
    unsigned int bytes = pack->bytes + FILM_ICON_PACK_ALIGN;
#endif
    storage = x70_malloc(bytes);
    if (!storage) return FILM_ICON_PACK_NO_MEMORY;
    at = storage + ((FILM_ICON_PACK_ALIGN - (__UINTPTR_TYPE__)storage % FILM_ICON_PACK_ALIGN) % FILM_ICON_PACK_ALIGN);
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        for (style = 0; style < 2; ++style) {
            unsigned int size = film_icon_pack_build(at, pack, slug, style, templates[style]);
            film_icon_pack_blobs[index][slug][style] = at;
            at += (size + FILM_ICON_PACK_ALIGN - 1) & ~(FILM_ICON_PACK_ALIGN - 1);
        }
#ifdef XPP_TARGET
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug) {
        film_icon_pack_value_blobs[index][slug] = 0;
        if (!value_template || !film_icon_pack_value_ids[slug]) continue;
        film_icon_pack_value_blobs[index][slug] = at;
        at += (build_blob(at, pack, slug, value_template, FILM_ICON_PACK_INK_RECORD_PICKER,
                          FILM_ICON_PACK_SCALE_ONE, 0, VALUE_DY) + FILM_ICON_PACK_ALIGN - 1) & ~(FILM_ICON_PACK_ALIGN - 1);
    }
    storage_of[index] = storage;
    storage_bytes[index] = bytes;
#endif
    film_icon_pack_heap_bytes += bytes;
    built[index] = 1;
    return 0;
}

int film_icon_pack_select(unsigned int pack)
{
    int status = 0;
    if (pack > FILM_ICON_PACKS) status = FILM_ICON_PACK_INVALID;
    else if (pack && !built[pack - 1]) status = build_pack(pack - 1);
    film_icon_pack_status = status;
    if (!status && pack != film_icon_pack_active) {
        film_icon_pack_active = pack;
        /* The film icon ids keep their numbers: atlases that rasterized the
         * previous pack (Focal's) must draw them again. */
        FM_Vectors_artworkChanged();
    }
    return status;
}

unsigned int film_icon_editor_art(unsigned int picker)
{
    unsigned int slug;
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        if (film_icon_pack_ids[slug][0] == picker) {
            struct x70_bitmap_resource *resource = &editor_resources[slug];
            if (find_templates()) return picker;
            resource->magic = X70_BITMAP_RESOURCE_MAGIC;
            resource->width = 36;
            resource->height = 36;
            /* Focal assembles this icon in its existing artwork scratch buffer. */
            resource->data = templates[0];
            resource->size = film_icon_pack_blob_size(&film_icon_packs[0], slug);
            resource->prepare = 0;
            return bitmap_resource_id(resource);
        }
    return picker;
}

/* Focal tints image fills, so remove the opaque plate from editor-only art.
 * Return 0 for an unrelated id, 1 when prepared, and -1 for invalid input. */
int film_icon_editor_prepare_vector(unsigned int id, const void *resource,
                                    void *scratch, unsigned int capacity,
                                    const void **prepared)
{
    unsigned int slug, size;
    unsigned char *output = scratch;
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        if (bitmap_resource_id(&editor_resources[slug]) == id) break;
    if (slug == FILM_ICON_PACK_SLUGS) return 0;
    if (!resource || !output || !prepared || resource != templates[0]) return -1;
    size = editor_resources[slug].size;
    if (capacity < size || size < FILM_ICON_PACK_PREFIX ||
        film_icon_pack_build(output, &film_icon_packs[0], slug, 0, templates[0]) != size)
        return -1;
    FM_writeLe32(output + 164, 0);
    *prepared = output;
    return 1;
}

/* A test fixture may define the alias to check the getter's weak hook; the
 * film icon packs answer every other id in the same build. */
__attribute__((weak)) const unsigned short *x70_bitmap_data_alias(unsigned int id)
{
    unsigned int pack = film_icon_pack_active, slug;
    for (slug = 0; slug < monogram_generations; ++slug) {
        unsigned int style;
        for (style = 0; style < 2; ++style)
            if (bitmap_resource_id(&monogram_resources[slug][style]) == id)
                return (const unsigned short *)monogram_resources[slug][style].data;
    }
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        if (bitmap_resource_id(&editor_resources[slug]) == id && editor_resources[slug].data)
            return (const unsigned short *)editor_resources[slug].data;
    if (id < 0xff000000u || stock_only) return 0;
    if (!pack) {
        const struct film_stock_icon *stock;
        for (stock = film_stock_icons; stock->id; ++stock)
            if (stock->id == id) return (const unsigned short *)stock->blob;
        return 0;
    }
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug) {
        if (id == film_icon_pack_ids[slug][0])
            return (const unsigned short *)film_icon_pack_blobs[pack - 1][slug][0];
        if (id == film_icon_pack_ids[slug][1])
            return (const unsigned short *)film_icon_pack_blobs[pack - 1][slug][1];
#ifdef XPP_TARGET
        /* The I.Q. FILM SIMULATION row's value strip (150x42): the picker art. */
        if (id == film_icon_pack_value_ids[slug] && film_icon_pack_value_blobs[pack - 1][slug])
            return (const unsigned short *)film_icon_pack_value_blobs[pack - 1][slug];
#endif
    }
    return 0;
}

#ifdef XPP_TARGET
/* X100F: a pack that is not drawn holds no memory (STOCK: none at all). The heap bytes held
 * by built packs other than the drawn one. */
unsigned int film_icon_pack_spare_bytes(void)
{
    unsigned int i, bytes = 0;
    for (i = 0; i < FILM_ICON_PACKS; ++i)
        if (built[i] && i + 1 != film_icon_pack_active) bytes += storage_bytes[i];
    return bytes;
}

/* Frees every built pack but the drawn one. The caller (the FILM ICONS row) calls it on the
 * ui task once no menu is open, so no drawn object still names one of their blobs (a
 * chooser cursor move builds and draws each pack it passes). A pack chosen again is built
 * again. */
void film_icon_pack_release(void)
{
    unsigned int i, slug;
    for (i = 0; i < FILM_ICON_PACKS; ++i) {
        if (!built[i] || i + 1 == film_icon_pack_active) continue;
        built[i] = 0;
        for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug) {
            film_icon_pack_blobs[i][slug][0] = film_icon_pack_blobs[i][slug][1] = 0;
            film_icon_pack_value_blobs[i][slug] = 0;
        }
        film_icon_pack_heap_free(storage_of[i]);
        storage_of[i] = 0;
        film_icon_pack_heap_bytes -= storage_bytes[i];
    }
}
#endif
