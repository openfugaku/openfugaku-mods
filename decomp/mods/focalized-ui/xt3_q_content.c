/* MENU STYLE X100VI's Q: the X-T3's tiles (xt3_quick_screen.c) as the shared Q page draws them
 * (focal_q_menu.h, q_menu_view.c). A value is its stock Q art, the popup record's badge and value
 * GVFF drawn as QUICK-plane glyphs (xt3_film_icons.c), else its caption. Stock's Q is closed while
 * the page is up, so the focus is the tiles' own and a dial step is Focalized_xt3QuickStep.
 *
 * Every stock read runs on the stock UI task (Focalized_xt3QContentOpen and _Sample): the layout
 * reads the content and the focused tile's values from the copies kept here. Both live in one
 * graphics-pool block taken when Q first opens in this look. */
#include "focal_q_menu.h"
#include "q_menu_view.h"
#include "fm_focal_host.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "focal_xt3_quick_model.h"
#include "x70_icons.h"
#include "xt3_film_icons.h"
#include "xt3_look.h"
#include <string.h>

/* The fitted caption size of a value drawn as text (the X-T20's XPP_QUICK_TEXT_SIZE). */
enum { XT3_Q_TEXT_SIZE = 24, XT3_Q_CAPTION = 24 };
/* A caption beside its badge stands as stock's value digits do: ink rows 7..38 of a 47 px piece,
 * in the width the badge leaves of a tile. */
enum { XT3_Q_NUMBER_TOP = 7, XT3_Q_NUMBER_INK = 32, XT3_Q_NUMBER_HEIGHT = 47, XT3_Q_NUMBER_ROOM = 86 };
/* A value in words (S.S., the color temperature) stands under its badge as the ISO tile's digits do: these ink rows of
 * the box q_value.c draws the two in, and that box's width. */
enum { XT3_Q_WORDS_TOP = 22, XT3_Q_WORDS_INK = 28, XT3_Q_WORDS_HEIGHT = 52, XT3_Q_WORDS_ROOM = 98 };

/* A value of the focused tile's strip: its two QUICK glyphs, or its caption. */
struct xt3_q_value {
    unsigned int badge, art;
    char caption[XT3_Q_CAPTION];
};

struct xt3_q_block {
    struct Focalized_QContent content;
    /* The tiles' generation the content was read at. */
    unsigned int generation;
    /* The strip's values: the tile and tile generation they were read for. */
    unsigned int values_slot, values_generation;
    struct Focalized_QValues values;
    unsigned char values_worded;
    struct xt3_q_value value[FOCALIZED_XT3_QUICK_CHOICES];
};
static struct xt3_q_block *xt3_q;

/* The code point of a QUICK glyph's UTF-8 text (4 bytes: the icons' private-use planes), 0 for none. */
static unsigned int glyph_code(const char *text)
{
    const unsigned char *bytes = (const unsigned char *)text;
    if ((bytes[0] & 0xf8u) != 0xf0u) return 0;
    return (bytes[0] & 0x07u) << 18 | (bytes[1] & 0x3fu) << 12 | (bytes[2] & 0x3fu) << 6 |
           (bytes[3] & 0x3fu);
}

static unsigned int icon_code(unsigned int id)
{
    char text[5];
    return Focalized_xt3IconGlyph(id, FOCALIZED_XT3_ICON_QUICK, text) ? glyph_code(text) : 0;
}

/* A value's two pieces: badge and value glyphs side by side, else its caption. With `beside`, the
 * caption stands for the value art, after the badge. */
static void artwork(unsigned int badge, unsigned int art, const char *caption, int beside,
                    struct Focalized_QArtwork out[2])
{
    unsigned int piece = 0;
    memset(out, 0, 2 * sizeof *out);
    if (badge) {
        out[piece].kind = FOCALIZED_Q_VALUE_GLYPH;
        out[piece++].id = badge;
    }
    if (art) {
        out[piece].kind = FOCALIZED_Q_VALUE_GLYPH;
        out[piece++].id = art;
    }
#ifdef FOCAL_XT3_Q_PIECE_GAP
    /* The pieces draw as their ink alone; stock's canvases hold the space between the two. */
    if (piece == 2) {
        out[0].gap = FOCAL_XT3_Q_PIECE_GAP;
        out[0].pieces = FOCALIZED_Q_PIECES_CANVAS;
    }
#endif
    if ((!piece || (beside && !art)) && caption && caption[0]) {
        out[piece].kind = FOCALIZED_Q_VALUE_TEXT;
        Focal_textSet(&out[piece].text, caption);
        if (beside && piece) {
            out[piece].left = XT3_Q_NUMBER_TOP, out[piece].ink = XT3_Q_NUMBER_INK;
            out[piece].height = XT3_Q_NUMBER_HEIGHT, out[piece].room = XT3_Q_NUMBER_ROOM;
#ifdef FOCAL_XT3_Q_PIECE_GAP
            out[0].gap = FOCAL_XT3_Q_PIECE_GAP;
            out[piece].room -= FOCAL_XT3_Q_PIECE_GAP;
#endif
        }
    }
}

static void words_under(const char *words, struct Focalized_QArtwork out[2])
{
    if (out[0].kind != FOCALIZED_Q_VALUE_GLYPH || !words[0]) return;
    out[1].kind = FOCALIZED_Q_VALUE_TEXT;
    out[1].left = XT3_Q_WORDS_TOP;
    out[1].ink = XT3_Q_WORDS_INK;
    out[1].height = XT3_Q_WORDS_HEIGHT;
    out[1].room = XT3_Q_WORDS_ROOM;
    out[0].pieces = FOCALIZED_Q_PIECES_OVER_WORDS;
    Focal_textSet(&out[1].text, words);
}

void Focalized_qTitle(unsigned int tile, struct Focal_Row *out)
{
    const struct Focalized_Xt3QuickCopy *copy = Focalized_xt3QuickCopy(tile);
    if (!out) return;
    memset(out, 0, sizeof *out);
    /* The movie position's title is stock's whole one. */
    if (copy) Focal_textSet(&out->label, copy->custom_set && !Focal_xt3QuickMovieList() ? "SELECT" : copy->title);
}

void Focalized_qRead(struct Focalized_QContent *out)
{
    unsigned int tile;
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->text_size = XT3_Q_TEXT_SIZE;
    out->focused = Focalized_qFocused();
    for (tile = 0; tile < FOCALIZED_XT3_QUICK_TILES && tile < 16u; ++tile) {
        const struct Focalized_Xt3QuickCopy *copy = Focalized_xt3QuickCopy(tile);
        if (!copy) continue;
        artwork(glyph_code(copy->badge_art), glyph_code(copy->value_art), copy->value, copy->mod_value,
                out->tiles[tile]);
        if (copy->worded) words_under(copy->value, out->tiles[tile]);
        /* A tile the dial cannot step (an action, a slider, flash) is dimmed and has no strip. */
        out->held[tile] = (unsigned char)!copy->enumerated;
    }
#ifdef FOCAL_XT3_Q_MIDDLE_STILL
    /* The set's own tiles, about the middle of what is free below the title; the movie picture ends higher. */
    out->count = (unsigned char)Focalized_xt3QuickTileCount();
    out->columns = (unsigned char)Focalized_xt3QuickColumns();
    out->middle = Focal_xt3QuickMovieList() ? FOCAL_XT3_Q_MIDDLE_MOVIE : FOCAL_XT3_Q_MIDDLE_STILL;
#endif
    Focalized_qTitle(out->focused, &out->title);
    out->hints[0] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_INLINE, X70_ICON_DIAL_RIGHT, "SET"};
    out->hints[1] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_CONFIRM, 0, "END"};
}

/* The strip's values: the choices the dial reaches (Focalized_xt3QuickStep skips the others), read
 * again from stock whenever a tile copy changed. */
static void read_values(unsigned int tile)
{
    const struct Focalized_Xt3QuickTile *read;
    unsigned int index, count = 0;
    xt3_q->values_slot = tile;
    xt3_q->values_generation = Focalized_xt3QuickGeneration();
    memset(&xt3_q->values, 0, sizeof xt3_q->values);
    read = Focalized_xt3QuickChoices(tile);
    if (!read) return;
    xt3_q->values.setting = read->choices.property;
    xt3_q->values.current = FOCALIZED_Q_VALUES;
    xt3_q->values_worded = (unsigned char)(read->worded != 0);
    for (index = 0; index < read->choices.count && count < FOCALIZED_XT3_QUICK_CHOICES; ++index) {
        const struct Focalized_XppChoice *choice = &read->choices.choice[index];
        struct xt3_q_value *value = &xt3_q->value[count];
        int mod_value;
        if (!choice->allowed && index != read->choices.current) continue;
        value->badge = icon_code(read->choice_icon[index][0]);
        value->art = icon_code(read->choice_icon[index][1]);
        value->caption[0] = 0;
        /* A mod's value over a stock one with no art of its own keeps only the badge
         * (read_choice_art): its caption stands beside it. */
        mod_value = !read->worded && !value->art &&
            Focalized_xppStockKey(choice->property, choice->key) != choice->key;
        if ((read->worded || (!value->art && (!value->badge || mod_value))) &&
            !Focalized_xt3QuickChoiceText(read, index, value->caption, sizeof value->caption))
            value->caption[0] = 0;
        if (index == read->choices.current) xt3_q->values.current = count;
        xt3_q->values.keys[count++] = choice->key;
    }
    xt3_q->values.count = count;
    if (xt3_q->values.current > count) xt3_q->values.current = count;
}

void Focalized_QValues(unsigned int tile, struct Focalized_QValues *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!xt3_q || tile >= FOCALIZED_XT3_QUICK_TILES) return;
    if (xt3_q->values_slot != tile || xt3_q->values_generation != Focalized_xt3QuickGeneration())
        read_values(tile);
    *out = xt3_q->values;
}

void Focalized_qValueArtwork(unsigned int setting, unsigned int key, struct Focalized_QArtwork out[2])
{
    unsigned int index;
    memset(out, 0, 2 * sizeof *out);
    if (!xt3_q || !setting || setting != xt3_q->values.setting) return;
    for (index = 0; index < xt3_q->values.count; ++index)
        if (xt3_q->values.keys[index] == key) {
            const struct xt3_q_value *value = &xt3_q->value[index];
            artwork(value->badge, value->art, value->caption, !xt3_q->values_worded, out);
            if (xt3_q->values_worded) words_under(value->caption, out);
            return;
        }
}

unsigned int Focalized_qFocused(void) { return Focalized_xt3QuickFocus(); }

void Focalized_qFocus(unsigned int tile)
{
    Focalized_xt3QuickFocusSet(tile);
    FM_FocalHost_redraw();
}

/* One step of the strip's drive or a chevron: refused while a frame is in flight, so the strip steps
 * at most once a frame (the dial's own steps coalesce in Focalized_xt3QuickStep instead). */
int Focalized_qAdjust(int direction)
{
    if (!direction || Focalized_xt3QuickFrameInFlight()) return 0;
    if (!Focalized_xt3QuickStep(direction)) return 0;
    FM_FocalHost_redraw();
    return 1;
}

/* A swipe's step. One made while a frame is in flight is drawn by the frame Focalized_xt3QuickIdle asks for after it. */
void Focalized_qStep(int direction)
{
    if (Focalized_xt3QuickStep(direction)) FM_FocalHost_redraw();
}

/* The values are QUICK glyphs: no Q value or tile hands out vector artwork. */
int Focalized_qArtwork(unsigned int id)
{
    (void)id;
    return 0;
}

/* The X-T3's Q art is ink on the tile face. */
int Focalized_qBodyValueWell(void) { return 0; }

/* A value here is glyphs or its caption, never a label's vector beside its number's. */
int Focalized_qBodyLabelAbove(const struct Focalized_QArtwork *label, const struct Focalized_QArtwork *number)
{
    (void)label;
    (void)number;
    return 0;
}

#ifndef FOCAL_XT3_REDUCED_MOTION
#define FOCAL_XT3_REDUCED_MOTION 0
#endif
#if FOCAL_XT3_REDUCED_MOTION
/* MENU ANIMATIONS, where the mod is linked; without it this body has no motion (xt3_root.c). */
extern int FM_MenuAnimations_reduceMotion(void) __attribute__((weak));
#endif
/* Without motion there is no strip: it cost a key a second frame and the reads of all the tile's values before the
 * first, the icon jumped between the two, and under a finger it trailed (X-T4 camera, 2026-12-25). A swipe steps. */
static enum Focalized_QStripMode strip_mode(int live)
{
    if (!live) return FOCALIZED_Q_STATIC;
#if FOCAL_XT3_REDUCED_MOTION
    if (!FM_MenuAnimations_reduceMotion || FM_MenuAnimations_reduceMotion()) return FOCALIZED_Q_STEPS;
#endif
    return FOCALIZED_Q_STRIP;
}

int Focalized_xt3QContentOpen(void)
{
    if (!xt3_q) {
        xt3_q = FM_FocalHost_allocate(sizeof *xt3_q);
        if (!xt3_q) return 0;
        memset(xt3_q, 0, sizeof *xt3_q);
    }
    Focalized_QViewReset();
    xt3_q->values_slot = FOCALIZED_XT3_QUICK_TILES;
    Focalized_qRead(&xt3_q->content);
    xt3_q->generation = Focalized_xt3QuickGeneration();
    Focalized_QViewSample(&xt3_q->content, strip_mode(1));
    return 1;
}

int Focalized_xt3QContentSample(int live)
{
    int changed = 0;
    if (!xt3_q) return 0;
    if (xt3_q->generation != Focalized_xt3QuickGeneration()) {
        Focalized_qRead(&xt3_q->content);
        xt3_q->generation = Focalized_xt3QuickGeneration();
        changed = 1;
    }
    Focalized_QViewSample(&xt3_q->content, strip_mode(live));
    return changed || Focalized_QViewDriving();
}

const struct Focalized_QContent *Focalized_xt3QContent(void)
{
    return xt3_q ? &xt3_q->content : 0;
}
