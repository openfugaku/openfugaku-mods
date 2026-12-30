/* Mod text on the X-Processor 4 (X-T3): the UILIB text resolver answers resource words that name
 * mod text with the mod's string, so the stock menu draws the label in its own font and layout.
 *
 * The stock menu keeps no strings in its resource records: a record word is a message id, and
 * every title, row label, value and hint is fetched through uilib_text_resolve(id, line), which
 * returns a UTF-16LE string (0 for none). The ids of the stock catalog end below 0x1140, 0xfe000000
 * is the dynamic string, and the resolver answers 0 for every other id up to the icon ids from
 * 0xff000000 (target facts: menu_layout.text_words). The mod words of the SD card engine (labels
 * XPP_TEXT_TAG | index and XPP_MENU_TEXT declarations) lie in that gap, so they stay free of stock
 * ids and reach this resolver unchanged.
 *
 * Besides the resolver, four UILIB functions refuse an id from 0x1140 on before they ask for its
 * string, and one gives it a scale of 0. Each is a mid-function site the stock code reaches with the
 * id in a register; the thunks below let the ids of the mod gap pass and leave every other id to
 * the stock test. The sites and the stock words they replace come from the target (symbols
 * uilib_text_*); the builder verifies them against the SD card image. A walkthrough has to show the
 * remaining per-id tables (box width, font size) answer well for a mod id; see the README.
 *
 * The same function finds the pictures of the icon ids. So this hook is also where the X-Processor 4
 * asks for a mod's words or picture in place of a stock one (lib/text-substitutes, lib/art-substitutes). */
#include "x70mod.h"
#include "fm_art_substitutes.h"
#include "fm_text_substitutes.h"

FM_EVENT_DEFINE(FM_StockArtAsked);
FM_EVENT_DEFINE(FM_StockTextAsked);

/* Provided by the SD card engine (lib/menu, xpp_menu_entries.h): the text a resource word names, or 0. */
extern const char *xpp_menu_word_text(unsigned int word);

enum {
    DYNAMIC_ID = 0xfe000000u,   /* stock dynamic string */
    GAP_END = 0xff000000u,      /* the icon ids start here */
    RING = 64,                  /* strings kept for the callers of the resolver */
    UNITS = 64,                 /* UTF-16 units of a string, without the terminator */
};

static unsigned short ring[RING][UNITS + 1] X70_DATA_REGION_LATE(text_ring);
static unsigned int ring_id[RING] X70_DATA_REGION_LATE(text_ring);    /* 0: a free slot */
static unsigned char ring_line[RING] X70_DATA_REGION_LATE(text_ring);
static unsigned int ring_next;

static int in_gap(unsigned int id)
{
    return id > DYNAMIC_ID && id < GAP_END;
}

/* The ring slot of line `line` of id: the slot it had, else the next one. The stock layers keep the
 * pointer the resolver returns and read it again at draw time, and a popup with the page under it
 * resolves each text several times per draw; giving a repeat its old slot keeps the pointer and
 * stops later texts of the same draw from overwriting the earlier rows. */
static unsigned short *ring_slot(unsigned int id, unsigned int line)
{
    unsigned int slot;
    for (slot = 0; slot < RING; ++slot)
        if (ring_id[slot] == id && ring_line[slot] == line) return ring[slot];
    slot = ring_next;
    ring_next = (ring_next + 1) % RING;
    ring_id[slot] = id;
    ring_line[slot] = (unsigned char)line;
    return ring[slot];
}

/* The UTF-16LE form of line `line` of text (lines end at '\n') in the ring slot of (id, line), or 0
 * past the last line. UTF-8 sequences decode to the basic multilingual plane; a malformed or longer
 * sequence becomes '?'; a line longer than UNITS is cut. */
static const unsigned short *utf16_line(unsigned int id, const char *text, unsigned int line)
{
    unsigned short *out;
    unsigned int n = 0, skip = line;
    while (skip--) {
        while (*text && *text != '\n') ++text;
        if (!*text) return 0;
        ++text;
    }
    out = ring_slot(id, line);
    while (*text && *text != '\n' && n < UNITS) {
        unsigned int c = (unsigned char)*text++, extra = 0, unit;
        if (c >= 0xe0 && c < 0xf0) { unit = c & 0xf; extra = 2; }
        else if (c >= 0xc0 && c < 0xe0) { unit = c & 0x1f; extra = 1; }
        else if (c < 0x80) unit = c;
        else unit = '?';
        while (extra && (*text & 0xc0) == 0x80) { unit = unit << 6 | ((unsigned char)*text++ & 0x3f); --extra; }
        out[n++] = extra ? '?' : (unsigned short)unit;
    }
    out[n] = 0;
    return out;
}

/* What a mod has in place of the stock text or picture of an id, or 0. */
static const void *substitute(unsigned int id, unsigned int line)
{
    const void *art = 0;
    const uint16_t *words = 0;
    if (id >= GAP_END) {
        FM_StockArtAsked_emit(&(struct FM_StockArtAsked){id, &art});
        return art;
    }
    FM_StockTextAsked_emit(&(struct FM_StockTextAsked){id, line, &words});
    return words;
}

/* uilib_text_resolve(id, line): the string of a mod id, a substitute, else stock. */
int uilib_text_resolve_hook(unsigned int *args)
{
    const char *text;
    const unsigned short *line;
    if (!in_gap(args[0])) {
        const void *own = substitute(args[0], args[1]);
        if (!own) return 0;
        args[0] = (unsigned int)own;
        return 1;
    }
    text = xpp_menu_word_text(args[0]);
    line = text ? utf16_line(args[0], text, args[1]) : 0;
    if (!line) return 0;
    args[0] = (unsigned int)line;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_text_resolve, uilib_text_resolve_hook);

/* uilib_text_id_kind(value): what the stock UI layers make of a resource word before they pass it
 * on: 1 is a message id (below 0x1140 or the dynamic id), 0 a pointer to a string they store and read
 * themselves. An id of the mod gap is a message id. */
int uilib_text_id_kind_hook(unsigned int *args)
{
    if (!in_gap(args[0])) return 0;
    args[0] = 1;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_text_id_kind, uilib_text_id_kind_hook);

/* The id guards (include/xp4_text_guards.h) are instantiated per body, by its site list: the
 * sub-library menu/xp4-text/<firmware> (sites.c) that lib.json selects for the target. */

/* Per-id layout the stock code reads for ids below 0x1140 and answers 0 for the rest: a table
 * of five halfwords per message id (origin x and y, the glyph cell width and height 30 and 36, and
 * the pitch 48 that every stock id carries, in the image at 0x1e0000), and the bank's box width
 * (stock: 120 to 540, 400 the usual row label). Each getter first answers from the layout of the
 * text being drawn (uilib_text_dynamic_layout) when that names the id: a menu row's label and value
 * get their cell (32 by 32 with a pitch of 32 on the X-T3's lists) there. A mod id named there is
 * left to that stock answer, so it is drawn in the row's own cell like the stock text around it. Any
 * other mod id takes the usual values of a stock row label: no offset from the row, the common cell
 * and pitch, and a box wide enough for a row label. */
enum { ORIGIN_X = 0, ORIGIN_Y = 0, CELL_WIDTH = 30, CELL_HEIGHT = 36, PITCH = 48, BOX_WIDTH = 400 };

/* The stock block: flags, the id it describes, then origin x and y, box width and the cell. */
struct uilib_text_layout { unsigned char flags; unsigned int id; };
extern const volatile struct uilib_text_layout uilib_text_dynamic_layout;

#define LAYOUT_HOOK(site, value) \
    int site##_hook(unsigned int *args) \
    { \
        if (!in_gap(args[0]) || uilib_text_dynamic_layout.id == args[0]) return 0; \
        args[0] = (value); \
        return 1; \
    } \
    FM_ARM32_LONG_ENTRY_ARGS(site, site##_hook)

LAYOUT_HOOK(uilib_text_origin_x, ORIGIN_X);
LAYOUT_HOOK(uilib_text_origin_y, ORIGIN_Y);
LAYOUT_HOOK(uilib_text_cell_width, CELL_WIDTH);
LAYOUT_HOOK(uilib_text_cell_height, CELL_HEIGHT);
LAYOUT_HOOK(uilib_text_pitch, PITCH);
LAYOUT_HOOK(uilib_text_box_width, BOX_WIDTH);
/* The line count reads no layout block: a mod id has the lines of its text ('\n'-separated), one
 * when its word names none. Also the answer of the line count of any word (LINES_GUARD,
 * include/xp4_text_guards.h), which the film description box asks. */
unsigned int xp4_text_lines(unsigned int id)
{
    const char *text;
    unsigned int lines = 1;
    for (text = xpp_menu_word_text(id); text && *text; ++text)
        if (*text == '\n') ++lines;
    return lines;
}

int uilib_text_lines_hook(unsigned int *args)
{
    if (!in_gap(args[0])) return 0;
    args[0] = xp4_text_lines(args[0]);
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_text_lines, uilib_text_lines_hook);
