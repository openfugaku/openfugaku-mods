#include "q_value.h"

#include "focal_components.h"
#include "focal_layout_text.h"
#include "focal_ui.h"
#include "q_plain_size.h"

#include <stdint.h>
#include <string.h>

#include "x70_glyphs.h"
#include "fm_focal_host_renderer.h"

enum { Q_GLYPH_SIZE = 47 }; /* stock's 80 by 48 canvas on Q's own tiles */

/* The stock font, heavy, at a size whose digits stand `ink` px tall from
 * row `left` of their piece. Measured in the emulator (2026-12-12): a heavy
 * line of size S draws digits 0.727 S tall, their top 0.136 S below its top. */
enum { Q_NUMBER_FONT = 2u /* heavy */ | X70_FONT_FIT };
struct q_number_style { uint16_t size, top; };

static struct q_number_style q_number_style(const struct Focalized_QArtwork *art)
{
    struct q_number_style style;
    unsigned int offset;
    style.size = (uint16_t)((art->ink * 1000u + 363u) / 727u);
    offset = (style.size * 136u + 500u) / 1000u;
    style.top = (uint16_t)(art->left > offset ? art->left - offset : 0u);
    return style;
}

static float q_text_width(const char *chars, unsigned int length, unsigned int size)
{
    Clay_TextElementConfig font = {.fontSize = (uint16_t)size, .fontId = Q_NUMBER_FONT,
                                   .wrapMode = CLAY_TEXT_WRAP_NONE};
    if (!length) return 0.0f;
    return Focal_measureText((Clay_StringSlice){.chars = chars, .baseChars = chars,
                                                .length = (int32_t)length}, &font).width;
}

/* How a text value stands in its piece: one line as stock's digits; past its
 * room (art->room) condensed to 3/4 of its width, then two lines at a space
 * (else after a hyphen) filling the badge's height, else one smaller line.
 * `first` is the first line's length (0: one line), `skip` the characters
 * dropped between the lines (the space); `width` what the value takes. */
struct q_text_fit {
    uint16_t size, top, gap, first, skip;
    unsigned int width;
};

static struct q_text_fit q_text_fit(const struct Focalized_QArtwork *art, const char *chars,
                                    unsigned int length)
{
    const struct q_number_style style = q_number_style(art);
    struct q_text_fit fit = {.size = style.size, .top = style.top};
    const unsigned int room = art->room;
    float width = q_text_width(chars, length, style.size);
    if (room && width * 3.0f > (float)room * 4.0f) {
        /* The badge's height (8 px over the digits), centred on them. */
        const unsigned int block = art->ink + 8u, middle = art->left + art->ink / 2u;
        const unsigned int ink_top = middle > block / 2u ? middle - block / 2u : 0u;
        unsigned int i, split = 0, skip = 1, best = length;
        for (i = 1; i + 1 < length; ++i) {
            const unsigned int off = i * 2u > length ? i * 2u - length : length - i * 2u;
            if (chars[i] == ' ' && off < best) { best = off; split = i; }
        }
        /* No space: break after the hyphen nearest the middle (35-TO-120). */
        if (!split) {
            skip = 0;
            for (i = 1; i + 2 < length; ++i) {
                const unsigned int cut = i + 1u;
                const unsigned int off = cut * 2u > length ? cut * 2u - length : length - cut * 2u;
                /* A tie takes the later hyphen: the longer first line. */
                if (chars[i] == '-' && off <= best) { best = off; split = cut; }
            }
        }
        if (split) {
            const unsigned int cap = (block - 7u) / 2u;
            const unsigned int size = (cap * 1000u + 363u) / 727u;
            const unsigned int offset = (size * 136u + 500u) / 1000u;
            const float a = q_text_width(chars, split, size);
            const float b = q_text_width(chars + split + skip, length - split - skip, size);
            fit.size = (uint16_t)size;
            fit.top = (uint16_t)(ink_top > offset ? ink_top - offset : 0u);
            /* The second line's ink starts 7 px under the first's end. */
            fit.gap = (uint16_t)(ink_top + cap + 7u - offset - (fit.top + size));
            fit.first = (uint16_t)split;
            fit.skip = (uint16_t)skip;
            width = a > b ? a : b;
        } else {
            unsigned int size = (unsigned int)((float)style.size * (float)room * 4.0f /
                                               (width * 3.0f));
            unsigned int ink, offset;
            if (size < 16u) size = 16u;
            ink = (size * 727u + 500u) / 1000u;
            offset = (size * 136u + 500u) / 1000u;
            fit.size = (uint16_t)size;
            fit.top = (uint16_t)(middle > ink / 2u + offset ? middle - ink / 2u - offset : 0u);
            width = q_text_width(chars, length, size);
        }
    }
    fit.width = (unsigned int)(width + 0.999f);
    if (room && fit.width > room) fit.width = room;
    return fit;
}

unsigned int Focalized_qNumberWidth(const struct Focalized_QArtwork *art)
{
    Clay_String text = Focal_modelString(&art->text);
    if (art->kind != FOCALIZED_Q_VALUE_TEXT || !art->ink || !text.length) return 0;
    return q_text_fit(art, text.chars, (unsigned int)text.length).width;
}

/* ---- The tone-curve tile: a small curve, then H and S with their values. ---- */
enum { Q_TONE_BOX = 44, Q_TONE_STEP = 2 };

/* The curve's height at column x of the box, from its bottom: the diagonal,
 * the shadow value bending the lower half (+ darker) and the highlight value
 * the upper half (+ brighter), 2 px per half step at the middle of each half. */
static int q_tone_y(int x, int highlight, int shadow)
{
    const int half = Q_TONE_BOX / 2;
    const int low = x < half ? x * (half - x) : 0, high = x >= half ? (x - half) * (Q_TONE_BOX - x) : 0;
    const int bump = half * half / 4;
    int y = x + 2 * (highlight * high - shadow * low) / bump;
    return y < 0 ? 0 : y > Q_TONE_BOX - Q_TONE_STEP ? Q_TONE_BOX - Q_TONE_STEP : y;
}

/* A value in half steps: "0", "+1", "-0.5". */
static unsigned int q_tone_text(int value, char *out)
{
    char *p = out;
    if (value > 0) *p++ = '+';
    if (value < 0) *p++ = '-', value = -value;
    *p++ = (char)('0' + value / 2);
    if (value & 1) *p++ = '.', *p++ = '5';
    return (unsigned int)(p - out);
}

/* Both rows as one text block: "H" and "S" in the plate's dim ink before
 * each value, the values in the digits' heavy face. */
static void q_tone_rows(int highlight, int shadow, Clay_Color color)
{
    char *text = Focal_layoutText(12);
    unsigned int length;
    if (!text) return;
    text[0] = 'H';
    length = 1 + q_tone_text(highlight, text + 1);
    text[length++] = '\n';
    text[length++] = 'S';
    length += q_tone_text(shadow, text + length);
    CLAY_TEXT(((Clay_String){.chars = text, .length = (int32_t)length}),
        CLAY_TEXT_CONFIG({.fontSize = 26, .lineHeight = 26, .fontId = Q_NUMBER_FONT,
                          .wrapMode = CLAY_TEXT_WRAP_NEWLINES, .textColor = color}));
}

static void q_tone_value(const struct Focalized_QArtwork *art, Clay_Color color, unsigned int index)
{
    const int highlight = art->tone[0], shadow = art->tone[1];
    /* The values right of the curve's box; the curve floats over the box,
     * from the shadows (bottom left) to the highlights (top right), each
     * column spanning from the previous one's height so steep parts stay
     * joined. */
    CLAY(FOCAL_IDI("q-tone", index), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(Q_TONE_BOX)},
                   .padding = {.left = Q_TONE_BOX + 10},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        int previous = q_tone_y(0, highlight, shadow), x;
        for (x = 0; x < Q_TONE_BOX; x += Q_TONE_STEP) {
            const int y = q_tone_y(x + Q_TONE_STEP - 1, highlight, shadow);
            const int low = y < previous ? y : previous, high = y < previous ? previous : y;
            CLAY(FOCAL_IDI("q-tone-dot", index * 32u + (unsigned int)x / Q_TONE_STEP), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(Q_TONE_STEP),
                                      CLAY_SIZING_FIXED((float)(high - low + Q_TONE_STEP))}},
                .backgroundColor = color,
                .floating = {.offset = {(float)x, (float)(Q_TONE_BOX - Q_TONE_STEP - high)},
                             .attachTo = CLAY_ATTACH_TO_PARENT},
            }) {}
            previous = y;
        }
        q_tone_rows(highlight, shadow, color);
    }
}

/* `fit`: the width a text value may take (0: its own). */
static void q_value_piece(const struct Focalized_QArtwork *art,
                          Clay_Color color, unsigned int index, unsigned int fit)
{
    if (art->fixed_ink) color = (Clay_Color){255, 255, 255, color.a};
    switch (art->kind) {
    case FOCALIZED_Q_VALUE_VECTOR:
        if (!art->width || !art->height) break;
        if (art->overlay && art->overlay_ink) {
            /* The overlay's painted columns from the piece's painted left,
             * clipped where the piece is (Q's number window). */
            struct Focalized_QArtwork piece = *art;
            piece.overlay = 0;
            CLAY(FOCAL_IDI("q-value-boxed", index), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
            }) {
                q_value_piece(&piece, color, index, fit);
                CLAY(FOCAL_IDI("q-value-box", index), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(art->overlay_ink),
                                          CLAY_SIZING_FIXED(art->height)}},
                    .clip = {.horizontal = true, .childOffset = {-(float)art->overlay_left, 0}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT},
                }) {
                    CLAY(FOCAL_IDI("q-value-box-art", index), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(art->overlay_width),
                                              CLAY_SIZING_FIXED(art->height)}},
                        .image = {.imageData = (void *)(uintptr_t)art->overlay},
                        .backgroundColor = color,
                        .userData = (void *)(uintptr_t)art->paint_set,
                    }) {}
                }
            }
            break;
        }
        /* Stock's canvas around the painted columns is empty plate: the
         * cell shows the ink, the image keeps its canvas size. */
        if (art->ink && art->ink < art->width) {
            CLAY(FOCAL_IDI("q-value-ink", index), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(art->ink),
                                      CLAY_SIZING_FIXED(art->height)}},
                .clip = {.horizontal = true, .childOffset = {-(float)art->left, 0}},
            }) {
                CLAY(FOCAL_IDI("q-value-artwork", index), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(art->width),
                                          CLAY_SIZING_FIXED(art->height)}},
                    .image = {.imageData = (void *)(uintptr_t)art->id},
                    .backgroundColor = color,
                    .userData = (void *)(uintptr_t)art->paint_set,
                }) {}
            }
            break;
        }
        CLAY(FOCAL_IDI("q-value-artwork", index), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(art->width),
                                  CLAY_SIZING_FIXED(art->height)}},
            .image = {.imageData = (void *)(uintptr_t)art->id},
            .backgroundColor = color,
            .userData = (void *)(uintptr_t)art->paint_set,
        }) {}
        break;
    case FOCALIZED_Q_VALUE_EMPTY:
        /* Dim whatever the tile's state: a free slot to assign. */
        CLAY_TEXT(CLAY_STRING("+"),
            CLAY_TEXT_CONFIG({.fontSize = 48, .fontId = Q_NUMBER_FONT, .wrapMode = CLAY_TEXT_WRAP_NONE,
                              .textColor = Focal_theme()->text_disabled}));
        break;
    case FOCALIZED_Q_VALUE_TONE:
        q_tone_value(art, color, index);
        break;
    case FOCALIZED_Q_VALUE_GLYPH:
        FOCAL_GRID_GLYPH(.index = index, .artwork = art->id,
                         .size = Q_GLYPH_SIZE, .color = color);
        break;
    case FOCALIZED_Q_VALUE_TEXT: {
        /* The pass keeps the string: a strip cell's artwork is its own. */
        Clay_String model = Focal_modelString(&art->text);
        char *text = Focal_layoutText((unsigned int)model.length);
        if (!text) break;
        memcpy(text, model.chars, (size_t)model.length);
        /* Stock's Q tiles in the emulator (2026-11-23) draw GVFF values
         * whose ink is 40-46 px tall, centered in the 68 px tile. The stock
         * font's digit ink is 40 px at a 56 px cell (33 px at 47), so a text
         * value takes 56 to stand the same height as the artwork it
         * replaces. */
        if (art->ink && art->height) {
            /* A value standing as stock's digits do (see Focalized_QArtwork). */
            const struct q_text_fit layout = q_text_fit(art, text, (unsigned int)model.length);
            const unsigned int limit = fit && art->room ? (fit < art->room ? fit : art->room) :
                                       fit ? fit : art->room;
            const Clay_TextElementConfig font = {.fontSize = layout.size,
                .textColor = color, .fontId = Q_NUMBER_FONT, .wrapMode = CLAY_TEXT_WRAP_NONE};
            CLAY(FOCAL_IDI("q-value-number", index), {
                .layout = {.sizing = {limit ? CLAY_SIZING_FIT(0, (float)limit) : CLAY_SIZING_FIT(0),
                                      CLAY_SIZING_FIXED((float)art->height)},
                           .padding = {.top = layout.top},
                           .childGap = layout.gap,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .childAlignment = {.y = CLAY_ALIGN_Y_TOP}},
                .clip = {.horizontal = limit != 0},
            }) {
                if (layout.first) {
                    CLAY_TEXT(((Clay_String){.chars = text, .length = layout.first}), CLAY_TEXT_CONFIG(font));
                    CLAY_TEXT(((Clay_String){.chars = text + layout.first + layout.skip,
                                             .length = model.length - layout.first - layout.skip}),
                              CLAY_TEXT_CONFIG(font));
                } else {
                    CLAY_TEXT(((Clay_String){.chars = text, .length = model.length}), CLAY_TEXT_CONFIG(font));
                }
            }
            break;
        }
        CLAY_TEXT(((Clay_String){.chars = text, .length = model.length}),
            CLAY_TEXT_CONFIG({.fontSize = q_plain_size(text, (unsigned int)model.length, fit),
                              .textColor = color,
                              .wrapMode = CLAY_TEXT_WRAP_NONE}));
        break;
    }
    default:
        break;
    }
}

static void q_text_value(const struct Focalized_QArtwork art[2], struct Focalized_QValueProps props)
{
    Clay_String text = Focal_modelString(&art[0].text);
    text = Focal_text(text.chars, (unsigned int)text.length);
    if (!text.length) return;
    Clay_TextElementConfig font = {
        .fontSize = props.text_size, .textColor = props.color,
        .fontId = X70_FONT_FIT, .wrapMode = CLAY_TEXT_WRAP_NONE,
        .textAlignment = CLAY_TEXT_ALIGN_CENTER,
    };
    float width = Focal_measureText((Clay_StringSlice){.chars = text.chars, .baseChars = text.chars,
                                                         .length = text.length}, &font).width;
    const unsigned int prefix_width = art[1].width + art[1].gap;
    unsigned int limit = props.max_width;
    if (art[1].kind == FOCALIZED_Q_VALUE_VECTOR && width + prefix_width <= limit) {
        q_value_piece(&art[1], props.color, props.index * 2 + 1u, 0);
        limit -= prefix_width;
    }
    CLAY(FOCAL_ID("q-text-fit"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0, limit), CLAY_SIZING_FIXED(props.text_size)}},
        .clip = {.horizontal = true},
    }) {
        CLAY_TEXT(text, CLAY_TEXT_CONFIG(font));
    }
}

/* ---- A badge over its value, as stock's canvas has the two ---- */

enum { Q_WORDS_WIDTH = 98, Q_WORDS_HEIGHT = 52, Q_WORDS_BADGE_SIZE = 38, Q_WORDS_BADGE_RISE = 10 };

static unsigned int q_scaled(unsigned int value, unsigned int scale)
{
    return (value * scale + 50u) / 100u;
}

/* A glyph with its canvas's left edge `x` right of the parent's. */
static void q_canvas_glyph(unsigned int id, unsigned int size, float x, float y, Clay_Color color, unsigned int index)
{
    int left = 0;
    unsigned int width = size;
    (void)FM_FocalRenderer_glyphBounds(id, size, &left, &width);
    CLAY(FOCAL_IDI("q-canvas-glyph", index), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x + (float)left, y}},
    }) {
        FOCAL_GRID_GLYPH(.index = index, .artwork = id, .size = size, .color = color);
    }
}

/* Two glyphs of one canvas: 1 when they are drawn over each other, 0 when their ink stands side by side. */
static int q_stacked_value(const struct Focalized_QArtwork art[2], Clay_Color color, unsigned int index,
                           unsigned int size)
{
    int left[2], from, to;
    unsigned int width[2];
    if (!FM_FocalRenderer_glyphBounds(art[0].id, size, &left[0], &width[0]) ||
        !FM_FocalRenderer_glyphBounds(art[1].id, size, &left[1], &width[1]) ||
        left[0] + (int)width[0] / 2 <= left[1]) return 0;
    from = left[0] < left[1] ? left[0] : left[1];
    to = left[0] + (int)width[0] > left[1] + (int)width[1] ? left[0] + (int)width[0] : left[1] + (int)width[1];
    CLAY(FOCAL_IDI("q-canvas", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(to - from), CLAY_SIZING_FIXED(size)}},
    }) {
        for (unsigned int piece = 0; piece < 2; ++piece)
            q_canvas_glyph(art[piece].id, size, (float)-from, 0, color, index * 2 + piece);
    }
    return 1;
}

static struct Focalized_QArtwork q_scaled_text(const struct Focalized_QArtwork *art, unsigned int scale)
{
    struct Focalized_QArtwork words = *art;
    words.left = q_scaled(words.left, scale);
    words.ink = q_scaled(words.ink, scale);
    words.height = q_scaled(words.height, scale);
    words.room = (unsigned short)q_scaled(words.room, scale);
    return words;
}

static void q_words_value(const struct Focalized_QArtwork art[2], Clay_Color color, unsigned int index,
                          unsigned int scale)
{
    const struct Focalized_QArtwork words = q_scaled_text(&art[1], scale);
    const unsigned int size = q_scaled(Q_WORDS_BADGE_SIZE, scale);
    int left = 0;
    unsigned int width;
    (void)FM_FocalRenderer_glyphBounds(art[0].id, size, &left, &width);
    CLAY(FOCAL_IDI("q-words", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(q_scaled(Q_WORDS_WIDTH, scale)),
                              CLAY_SIZING_FIXED(q_scaled(Q_WORDS_HEIGHT, scale))},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
    }) {
        /* The badge's ink begins at the words' box, whatever its canvas keeps free. */
        q_canvas_glyph(art[0].id, size, (float)-left, -(float)q_scaled(Q_WORDS_BADGE_RISE, scale), color, index * 2);
        q_value_piece(&words, color, index * 2 + 1, 0);
    }
}

void Focalized_QValue(struct Focalized_QValueProps props)
{
    FOCAL_COMPONENT(Focalized_QValue) {
        struct Focalized_QArtwork looked_up[2];
        const struct Focalized_QArtwork *art = props.art;
        if (!art) {
            Focalized_qValueArtwork(props.setting, props.key, looked_up);
            art = looked_up;
        }
        FOCAL_KEYED(props.index) {
            CLAY(FOCAL_ID("value"), {
                .layout = {
                    .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    /* Stock's spacing between a value's two pieces. */
                    .childGap = props.piece ? 0 : (uint16_t)q_scaled(art[0].gap ? art[0].gap : art[1].gap,
                                                                     props.scale ? props.scale : 100u),
                    .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                       .y = CLAY_ALIGN_Y_CENTER},
                },
            }) {
                const unsigned int scale = props.scale ? props.scale : 100u, size = q_scaled(Q_GLYPH_SIZE, scale);
                if (props.text_size && art[0].kind == FOCALIZED_Q_VALUE_TEXT)
                    q_text_value(art, props);
                else if (art[0].pieces == FOCALIZED_Q_PIECES_OVER_WORDS && !props.piece)
                    q_words_value(art, props.color, props.index, scale);
                else if (art[0].pieces == FOCALIZED_Q_PIECES_CANVAS && !props.piece &&
                         q_stacked_value(art, props.color, props.index, size)) {}
                else if (props.scale) {
                    /* Glyphs drawn larger, and a mod's caption beside its badge; a body that scales its tiles has no
                     * other art. */
                    for (unsigned int piece = 0; piece < 2; ++piece)
                        if (art[piece].kind == FOCALIZED_Q_VALUE_GLYPH)
                            FOCAL_GRID_GLYPH(.index = props.index * 2 + piece, .artwork = art[piece].id,
                                             .size = size, .color = props.color);
                        else if (art[piece].kind == FOCALIZED_Q_VALUE_TEXT && art[piece].ink) {
                            const struct Focalized_QArtwork words = q_scaled_text(&art[piece], scale);
                            q_value_piece(&words, props.color, props.index * 2 + piece, 0);
                        }
                } else
                {
                    if (props.piece != 2)
                        q_value_piece(&art[0], props.color, props.index * 2,
                                      art[0].ink || props.piece ? 0 : props.max_width);
                    /* A text number after a label piece (ISO's AUTO<n>, a
                     * mod's value beside its logo) takes the numbers' style:
                     * in Q's window its width, on a tile FOCALIZED_Q_NUMBER_WIDTH. */
                    if (props.piece != 1)
                        q_value_piece(&art[1], props.color, props.index * 2 + 1,
                                      props.piece == 2 ? props.max_width :
                                      art[0].kind != FOCALIZED_Q_VALUE_VECTOR ? 0 :
                                      art[1].room ? art[1].room : FOCALIZED_Q_NUMBER_WIDTH);
                }
            }
        }
    }
}
