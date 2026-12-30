/* Stock's playback pages (CROP, RESIZE, RAW CONVERSION) with Focal's key caps.
 *
 * Stock draws a page's button hints as one text object: the font's button glyph, its word, then the
 * next pair ("\uf001YES  \uf000CANCEL"), on a plate of filled boxes in the group behind it. A page
 * that refuses OK for now darkens that hint with a box in a group in front. This runs after stock has
 * queued a drawing: it takes those objects out of their lists and queues one picture of the same
 * words as key caps (lib/focal/components/key_cap.h), so stock still decides what a page offers.
 * The sizes are the menu's standard look: APPEARANCE does not change stock's pages.
 * A line it can't read whole, another output than the rear screen, or a busy font leaves stock's own. */
#include "theme.h"
#include "focal_footer.h"
#include "fm_event.h"
#include "x70_glyphs.h"
#include "x70_lifetime.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "x70mod.h"

#include <string.h>

enum { UI_MODE_PLAY = 4, OUTPUT_HDMI = 4, LCD_WIDTH = 720, LCD_HEIGHT = 480 };
extern volatile unsigned char ui_mode, osd_output_format;
extern unsigned int ov48b_display_width(void);

/* The parts of stock's 0xc0-byte object record that this reads (lib/osd-image/xpp/osd_image.c). */
struct stock_object {
    struct stock_object *next;
    unsigned int handle, identifier;
    const unsigned short *text;
    unsigned char state, kind;
    unsigned char reserved_12[0x14];
    unsigned short drawn_width, drawn_height;
    unsigned short reserved_2a;
    short x, y;                          /* on stock's 640 by 480 canvas */
};
#ifdef __arm__
_Static_assert(__builtin_offsetof(struct stock_object, kind) == 0x11, "X-T20 kind");
_Static_assert(__builtin_offsetof(struct stock_object, drawn_width) == 0x26, "X-T20 drawn size");
_Static_assert(__builtin_offsetof(struct stock_object, x) == 0x2c, "X-T20 position");
#endif

struct stock_list { struct stock_object *head, *tail; };
extern struct stock_list ov48b_object_lists[20];

enum {
    KIND_TEXT = 1, KIND_BOX = 5,
    GROUP_SHADE = 14, GROUP_TEXT = 15, GROUP_PLATE = 16,   /* a lower group is in front */
    LINE_TOP = 384, LINE_HEIGHT = 48, LIST_MAX = 128,
    HINTS = 4, CAP_BYTES = 16, WORD_BYTES = 24,
    ROW_WIDTH = 480, ROW_HEIGHT = 36, ROW_BYTES = ROW_WIDTH * ROW_HEIGHT * 4,
};

struct hint { char cap[CAP_BYTES], word[WORD_BYTES]; unsigned char shaded; };
struct hints { struct hint item[HINTS]; unsigned int count; };

/* The picture, and what it shows: stock redraws a page often, and its words change seldom.
 * Borrowed from the heap while a page shows a line this draws. */
static unsigned int *row_pixels;
static struct hints shown;
static unsigned int shown_width;

static const char *key_cap_word(unsigned int code)
{
    switch (code) {
    case 0xf000: return FOCAL_KEY_BACK;
    case 0xf001: return FOCAL_KEY_OK;
    case 0xf004: return FOCAL_KEY_DOWN;
    case 0xf005: return FOCAL_KEY_LEFT;
    case 0xf006: return FOCAL_KEY_RIGHT;
    case 0xf007: return FOCAL_KEY_UP;
    case 0xf008: return FOCAL_KEY_LEFT FOCAL_KEY_RIGHT;
    case 0xf200: return FOCAL_KEY_Q;
    default: return 0;
    }
}

/* Stock's narrow letters are the ASCII ones at 0xe100. */
static unsigned int letter(unsigned int code)
{
    if (code >= 0xe120 && code <= 0xe17e) code -= 0xe100;
    return code >= 0x20 && code <= 0x7e ? code : 0;
}

/* The keys and words of stock's line; 0 when any of it is something else. */
static int read_line(const unsigned short *text, struct hints *out)
{
    unsigned int word = 0;
    *out = (struct hints){0};
    if (!text) return 0;
    for (unsigned int i = 0; text[i]; ++i) {
        struct hint *item = out->count ? &out->item[out->count - 1] : 0;
        const char *cap = key_cap_word(text[i]);
        if (cap) {
            /* Keys that follow each other without a word share one cap. */
            if (!item || word) {
                if (out->count == HINTS) return 0;
                item = &out->item[out->count++];
                word = 0;
            }
            if (strlen(item->cap) + strlen(cap) >= CAP_BYTES) return 0;
            strcpy(item->cap + strlen(item->cap), cap);
            continue;
        }
        const unsigned int c = letter(text[i]);
        if (!c) return 0;
        if (c == ' ' && !word) continue;
        if (!item || word + 1 >= WORD_BYTES) return 0;
        item->word[word++] = (char)c;
    }
    for (unsigned int i = 0; i < out->count; ++i) {
        char *text_end = out->item[i].word + strlen(out->item[i].word);
        while (text_end > out->item[i].word && text_end[-1] == ' ') *--text_end = 0;
        if (!out->item[i].word[0]) return 0;
    }
    return out->count != 0;
}

static int on_line(const struct stock_object *object, const struct stock_object *line)
{
    return object->kind == KIND_BOX && object->y >= line->y && object->y < line->y + LINE_HEIGHT &&
        object->y + object->drawn_height <= line->y + LINE_HEIGHT + 1;
}

/* Takes the line's boxes, or the line itself, out of a group. */
static void take_out(unsigned int group, const struct stock_object *line)
{
    struct stock_list *list = &ov48b_object_lists[group];
    struct stock_object **link = &list->head, *last = 0;
    for (unsigned int i = 0; *link && i < LIST_MAX; ++i) {
        struct stock_object *object = *link;
        if (object == line || on_line(object, line)) {
            *link = object->next;
        } else {
            last = object;
            link = &object->next;
        }
    }
    if (!*link) list->tail = last;
}

/* Where the plate behind the line ends. Stock measures the text itself only when it draws it. */
static int plate_end(const struct stock_object *line)
{
    const struct stock_object *object = ov48b_object_lists[GROUP_PLATE].head;
    int end = 0;
    for (unsigned int i = 0; object && i < LIST_MAX; ++i, object = object->next)
        if (on_line(object, line) && object->x + object->drawn_width > end)
            end = object->x + object->drawn_width;
    return end;
}

/* A box in front of the line darkens every hint, or the one at the end it covers. */
static void read_shade(const struct stock_object *line, struct hints *hints)
{
    const struct stock_object *object = ov48b_object_lists[GROUP_SHADE].head;
    const int middle = plate_end(line) / 2;
    for (unsigned int i = 0; object && i < LIST_MAX; ++i, object = object->next) {
        if (!on_line(object, line)) continue;
        const int first = object->x < middle, last = object->x + object->drawn_width > middle;
        for (unsigned int n = 0; n < hints->count; ++n)
            if ((first && last) || (first && n == 0) || (last && n + 1 == hints->count))
                hints->item[n].shaded = 1;
    }
}

/* Straight-alpha A,B,G,R bytes of a gray. */
static unsigned int gray(unsigned int value, unsigned int alpha)
{
    return alpha | value << 8 | value << 16 | value << 24;
}

/* Adds a text's coverage to the row from `x`; the pen after it, or -1. */
static int cover(const char *text, unsigned int size, int x)
{
    const struct x70_glyph_rasterizer *font = x70_glyphs_rasterizer();
    const unsigned int length = (unsigned int)strlen(text);
    const char *at = text, *const end = text + length;
    void *context;
    if (!font || font->begin(text, length, size, &context)) return -1;
    while (at < end && x >= 0) {
        struct x70_glyph_bitmap *cell;
        const unsigned int code = x70_utf8_next(&at, end);
        if (font->rasterize(code, size, &cell, context) || x + (int)cell->width > ROW_WIDTH ||
            cell->height > ROW_HEIGHT) {
            x = -1;
            break;
        }
        const unsigned int top = (ROW_HEIGHT - cell->height) / 2;
        for (unsigned int row = 0; cell->alpha && row < cell->height; ++row)
            for (unsigned int column = 0; column < cell->width; ++column) {
                unsigned int *pixel = &row_pixels[(top + row) * ROW_WIDTH + (unsigned int)x + column];
                const unsigned int ink = cell->alpha[row * cell->width + column];
                if (ink > *pixel) *pixel = ink;
            }
        x += (int)(cell->advance / X70_GLYPH_SUBPIXEL) + X70_STOCK_FONT_TRACKING + 1;
    }
    return font->end(context) ? -1 : x;
}

/* The row's coverage from `left` to `right` becomes ink on the plate, or on a cap. */
static void color(int left, int right, unsigned int ink, int cap, const struct Focal_KeyActionStyle *style)
{
    const unsigned int plate = (unsigned int)style->background.a;
    const int top = (ROW_HEIGHT - style->cap_height) / 2, bottom = top + style->cap_height;
    for (int y = 0; y < ROW_HEIGHT; ++y)
        for (int x = left; x < right; ++x) {
            unsigned int *pixel = &row_pixels[y * ROW_WIDTH + x];
            const unsigned int coverage = *pixel;
            if (cap && y >= top && y < bottom) {
                *pixel = gray(ink * (255u - coverage) / 255u, 255u);
            } else {
                const unsigned int alpha = plate + (255u - plate) * coverage / 255u;
                *pixel = gray(alpha ? ink * coverage / alpha : 0, alpha);
            }
        }
}

/* The row's picture; its width, or 0 when the font is busy or the row too long. */
static unsigned int paint(const struct hints *hints)
{
    const struct Focal_KeyActionStyle *style = &xpp_focal_theme.key_action;
    int x = style->padding_left, done = 0;
    memset(row_pixels, 0, ROW_BYTES);
    for (unsigned int i = 0; i < hints->count; ++i) {
        const struct hint *item = &hints->item[i];
        const unsigned int ink = item->shaded ? (unsigned int)xpp_focal_theme.text_disabled.r : 255u;
        const int cap = i ? x + style->gap : x;
        int end = cover(item->cap, style->cap_size, cap + style->cap_padding);
        if (end < 0) return 0;
        end += style->cap_padding;
        x = cover(item->word, style->caption_size, end + style->glyph_gap);
        if (x < 0 || x + style->padding_right > ROW_WIDTH) return 0;
        color(done, cap, ink, 0, style);
        color(cap, end, ink, 1, style);
        color(end, x, ink, 0, style);
        done = x;
    }
    color(done, x + style->padding_right, 255u, 0, style);
    return (unsigned int)(x + style->padding_right);
}

static struct stock_object *hint_line(struct hints *hints)
{
    struct stock_object *object = ov48b_object_lists[GROUP_TEXT].head;
    for (unsigned int i = 0; object && i < LIST_MAX; ++i, object = object->next)
        if (object->kind == KIND_TEXT && object->y >= LINE_TOP && read_line(object->text, hints)) return object;
    return 0;
}

static void draw(void)
{
    struct hints hints;
    struct stock_object *line = 0;
    if (ui_mode == UI_MODE_PLAY && osd_output_format != OUTPUT_HDMI && ov48b_display_width() == LCD_WIDTH)
        line = hint_line(&hints);
    if (!line) {
        /* Stock has queued this drawing afresh, so nothing shows the last picture any more. */
        if (row_pixels) x70_free(row_pixels);
        row_pixels = 0;
        shown_width = 0;
        return;
    }
    if (!row_pixels && !(row_pixels = x70_malloc(ROW_BYTES))) return;
    read_shade(line, &hints);
    if (!shown_width || memcmp(&shown, &hints, sizeof shown)) {
        shown_width = paint(&hints);
        shown = hints;
    }
    if (!shown_width) return;
    const struct Focal_KeyActionStyle *style = &xpp_focal_theme.key_action;
    if (!x70_osd_image_in_group(GROUP_TEXT, style->left - style->padding_left,
                                LCD_HEIGHT - style->bottom - ROW_HEIGHT, row_pixels, shown_width,
                                ROW_HEIGHT, ROW_WIDTH, shown_width, ROW_HEIGHT)) return;
    take_out(GROUP_SHADE, line);
    take_out(GROUP_PLATE, line);
    take_out(GROUP_TEXT, line);
}

static void start(void)
{
    (void)x70_screen_overlay_register_feature(draw, 0);
}
FM_ON(FM_BootSettings, start);
