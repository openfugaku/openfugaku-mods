/* The X-T3 Q menu's tiles, and MENU STYLE STOCK's Q screen: the stock X-T3 Q layout drawn by FocalUI.
 * The d-pad moves the focus; the rear dial steps the focused enumerated tile through its stock
 * choices, applied by Focalized_xppMenuApplyChoice. MENU STYLE X100VI draws the same tiles with the
 * shared Q page (xt3_q_content.c); the keys of both reach the tiles through xt3_q_page.c.
 *
 * The tiles are read once, when Q opens, on the stock UI task (the stock readers expect it);
 * the layout draws from that copy. Every buffer here is touched only after Q opens, so they are
 * taken from the graphics-pool reservation then. */
#include "focal_components.h"
#include "focal_gesture.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_layout_text.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "focal_xt3_quick_model.h"
#include "xt3_menu_style.h"
#include "x70mod.h"
#include "x70_glyphs.h"
#include "xt3_film_icons.h"
#include "xt3_look.h"
#include "focal_xt3_stock_ids.h"
#include <string.h>

extern unsigned int setp_effective_get(unsigned int property);
#ifdef XP4_TARGET
/* The leading fields of the GL open record (lib/xpp-gl): frames_started counts frame runs. */
extern volatile struct {
    unsigned int show_ms, first_frame_ms, request_calls, run_calls, deferred_runs, deferred_requests,
        holds, frames_started, output_retries, frames, flips;
} xpp_gl_open_record;
#define XT3_Q_FRAMES_STARTED() (xpp_gl_open_record.frames_started)
#define XT3_Q_FLIPS() (xpp_gl_open_record.flips)
#else
#define XT3_Q_FRAMES_STARTED() 0u
#define XT3_Q_FLIPS() 1u
#endif

enum { XT3_Q_LABEL = 48, XT3_Q_COLUMNS = 4, XT3_Q_CUSTOM_BASE = 7 };

/* Where Q is, as tests read it. */
struct Focalized_Xt3QuickState {
    unsigned int focus, tiles, enumerated_mask;
    unsigned int property, value, apply_count, apply_refused; /* the last tile changed */
    char title[XT3_Q_LABEL];
    char titles[FOCALIZED_XT3_QUICK_TILES][XT3_Q_LABEL];
    char values[FOCALIZED_XT3_QUICK_TILES][XT3_Q_LABEL];
    int current; /* the focused tile's value choice index, -1 when it is not enumerated */
    /* Timing of the last step, camera-clock ms: entry, after the stock apply, after the stepped tile
     * is read and published; then the GL frames started since the entry. Read on the camera. */
    unsigned int step_ms[3], step_frames;
    /* Ticks held back for a frame in flight, re-reads done, and the tiles the last re-read changed. */
    unsigned int coalesced, rereads, reread_diff_mask;
};
volatile struct Focalized_Xt3QuickState Focalized_xt3QuickState X70_DATA_REGION_LATE(xt3_quick_state);

/* The tile copies, the tile being read and the title, in the graphics-pool reservation
 * (lib/memory/xp4/graphics), taken when Q first opens; a table is reached by its old name. */
struct xt3_q_tables {
    struct Focalized_Xt3QuickCopy tiles[FOCALIZED_XT3_QUICK_TILES];
    struct Focalized_Xt3QuickTile read;
    struct Focal_Text title;
};
static struct xt3_q_tables *xt3_q_block;
#define xt3_q_tiles (xt3_q_block->tiles)
#define xt3_q_read (xt3_q_block->read)
#define xt3_q_title (xt3_q_block->title)

static unsigned int step_frames_base;
/* Counts every change of a tile copy or the focus: xt3_q_content.c reads the tiles again then. */
static unsigned int generation;
/* Every tile is read again after the last step's frame, the stepped one too: stock's recorder can
 * answer a change with NG (0x8051), and stock then puts the old value back (0xfa4c88). Pending,
 * the frame stamp the step started from and when it applied. */
static unsigned int applied_slot, applied_from = ~0u, applied_to;
static unsigned int reread_pending, applied_ms, tick_ms, frame_dirty;
/* Flash unit state changes counted by xt3_flash_unit.c, on the bodies that hook stock's setter; a
 * flash switched on or off changes the flash tiles without a setparam of ours. */
extern unsigned int Focalized_xt3FlashUnitChanges(void) __attribute__((weak));
#define XT3_Q_FLASH_UNIT_CHANGES() (Focalized_xt3FlashUnitChanges ? Focalized_xt3FlashUnitChanges() : 0u)
static unsigned int flash_unit_seen;
/* The tiles are read once no tick has arrived for XT3_Q_QUIET_MS. */
enum { XT3_Q_FRAME_LIMIT_MS = 600, XT3_Q_SETTLE_MS = 300, XT3_Q_QUIET_MS = 300 };
extern volatile struct { unsigned int start, rendered, published, copied, shown; } xpp_gl_frame_ms_record;

/* A frame is in flight from its start until it is shown (a frame that never shows counts for
 * XT3_Q_FRAME_LIMIT_MS). */
static int frame_in_flight(void)
{
    unsigned int start = xpp_gl_frame_ms_record.start, now = FM_FocalHost_timestampMs();
    if (!start || (int)(xpp_gl_frame_ms_record.shown - start) >= 0) return 0;
    return now - start < XT3_Q_FRAME_LIMIT_MS;
}

/* Every character a tile value can show, at the tile value size, so a dial tick never meets a glyph
 * the atlas lacks (that costs a blank frame, then a second one after the stock-UI glyph job). Queued
 * once per open and warm-up page; the job skips glyphs already cached. Each text fits one prefetch entry. */
static unsigned int charset_queued;
/* Tiles whose neighbor art is read and not yet queued (set by read_slot, so a tick queues the
 * stepped tile's new neighbors on the next layout). */
static unsigned int art_pending;

static void prefetch_value_charset(void)
{
    static const char *const sets[] = {
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ",
        "+-./:%()\xc2\xb1\xc2\xb0\xc3\x97\xc2\xbd\xe2\x85\x93\xe2\x88\x9e\xc6\x92,'\"!?&*=<>#@_~\xe2\x86\x90\xe2\x86\x92\xe2\x86\x91\xe2\x86\x93",
    };
    Clay_TextElementConfig font = {.fontSize = 20};
    unsigned int i;
    Clay_TextElementConfig art = {.fontSize = FOCALIZED_XT3_ICON_QUICK_HEIGHT};
    for (i = 0; i < FOCALIZED_XT3_QUICK_TILES && art_pending; ++i) {
        const struct Focalized_Xt3QuickCopy *tile = &xt3_q_tiles[i];
        if (!(art_pending & (1u << i))) continue;
        art_pending &= ~(1u << i);
        if (tile->neighbor_art[0])
            Focal_prefetchText((Clay_StringSlice){.chars = tile->neighbor_art,
                                                  .length = (int32_t)strlen(tile->neighbor_art)}, &art);
    }
    /* Defer bulk ASCII/symbol prefetch until a Q frame has been presented so it never races q_open. */
    if (charset_queued || !XT3_Q_FLIPS()) return;
    charset_queued = 1;
    for (i = 0; i < sizeof sets / sizeof sets[0]; ++i)
        Focal_prefetchText((Clay_StringSlice){.chars = sets[i], .length = (int32_t)strlen(sets[i])}, &font);
}

static void copy_text_to(char *to, unsigned int capacity, const char *from)
{
    unsigned int i;
    for (i = 0; i + 1 < capacity && from[i]; ++i) to[i] = from[i];
    to[i] = 0;
}

static void copy_text(char *to, const char *from) { copy_text_to(to, XT3_Q_LABEL, from); }

/* U+E000..U+FFFF as UTF-8 (3 bytes). */
static void encode_glyph(char *out, unsigned int code)
{
    out[0] = 0;
    if (code < FOCALIZED_XT3_UTF8_THREE_BYTE_FIRST || code > FOCALIZED_XT3_UTF8_THREE_BYTE_LAST) return;
    out[0] = (char)(0xe0u | (code >> 12));
    out[1] = (char)(0x80u | ((code >> 6) & 0x3fu));
    out[2] = (char)(0x80u | (code & 0x3fu));
    out[3] = 0;
}

static void load_art(struct Focalized_Xt3QuickCopy *tile, const struct Focalized_Xt3QuickTile *read)
{
    tile->badge_art[0] = tile->value_art[0] = 0;
    Focalized_xt3IconGlyph(read->badge_icon, FOCALIZED_XT3_ICON_QUICK, tile->badge_art);
    Focalized_xt3IconGlyph(read->value_icon, FOCALIZED_XT3_ICON_QUICK, tile->value_art);
}

/* The previous and next choice's art as one text per tile, to prefetch: UTF-8 glyphs of a QUICK icon
 * are 3 bytes each. */
static void load_neighbor_art(struct Focalized_Xt3QuickCopy *tile, const struct Focalized_Xt3QuickTile *read)
{
    unsigned int side, kind, length = 0, count = read->choices.count;
    char glyph[5];
    tile->neighbor_art[0] = 0;
    if (count < 2 || read->choices.current >= count) return;
    for (side = 0; side < 2; ++side)
        for (kind = 0; kind < 2; ++kind) {
            unsigned int index = (read->choices.current + (side ? 1u : count - 1u)) % count;
            glyph[0] = 0;
            if (!Focalized_xt3IconGlyph(read->choice_icon[index][kind], FOCALIZED_XT3_ICON_QUICK, glyph)) continue;
            memcpy(tile->neighbor_art + length, glyph, strlen(glyph));
            length += (unsigned int)strlen(glyph);
            tile->neighbor_art[length] = 0;
        }
}

/* Stock's title is its popup's label message, the text the stock menu reads. Replaces the model's
 * title, which comes from the menu row: the message's leading font icon is dropped (the tile's glyph
 * draws it) along with trailing blanks. Left as is when the message has no text. */
static void stock_title_text(struct Focalized_Xt3QuickCopy *tile, unsigned int message)
{
    char text[XT3_Q_LABEL];
    unsigned int skip = 0, length;
    text[0] = 0;
    if (!message || !Focalized_xt3ResourceText(message, text, sizeof text) || !text[0]) return;
    if ((unsigned char)text[0] >= 0xe0u) skip = 3;
    length = (unsigned int)strlen(text);
    while (length > skip && text[length - 1] == ' ') text[--length] = 0;
    if (length > skip) copy_text(tile->title, text + skip);
}

static void publish(void)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    ++generation;
    Focal_textSet(&xt3_q_title, xt3_q_tiles[state->focus].title);
    copy_text((char *)state->title, xt3_q_tiles[state->focus].title);
    state->current = xt3_q_tiles[state->focus].current;
}

/* 1 when the tile just read has a value to change to. Stock dims the tiles of a mode that fixes their settings (an
 * advanced filter: WB, NR, the film, the tones, color and sharpness on the X-T4) and its dial does nothing there. */
static int can_change(const struct Focalized_Xt3QuickTile *read)
{
    unsigned int index;
    for (index = 0; index < read->choices.count; ++index)
        if (read->choices.choice[index].allowed && index != read->choices.current) return 1;
    return 0;
}

/* Reads one tile from the stock tables into its copy and the published mirrors. 1 when the slot has
 * a tile. */
static int read_slot(unsigned int slot, int brief)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    struct Focalized_Xt3QuickCopy *tile = &xt3_q_tiles[slot];
    int found;
    memset(tile, 0, sizeof *tile);
    tile->current = -1;
    ++generation;
    found = brief ? Focalized_xt3QuickTileBrief(slot, &xt3_q_read) : Focalized_xt3QuickTile(slot, &xt3_q_read);
    if (found) {
        tile->enumerated = (unsigned char)(xt3_q_read.enumerated && can_change(&xt3_q_read));
        if (tile->enumerated) tile->current = (int)xt3_q_read.choices.current;
        tile->custom_set = (unsigned char)(xt3_q_read.property == Focal_xt3QuickCustomProperty());
        tile->mod_value = (unsigned char)(xt3_q_read.mod_value != 0);
        tile->worded = (unsigned char)(xt3_q_read.worded != 0);
        encode_glyph(tile->glyph, xt3_q_read.icon);
        load_art(tile, &xt3_q_read);
        load_neighbor_art(tile, &xt3_q_read);
        art_pending |= 1u << slot;
        copy_text_to(tile->title, sizeof tile->title, xt3_q_read.title);
        if (Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_STOCK) stock_title_text(tile, xt3_q_read.label_message);
        copy_text(tile->value, xt3_q_read.value);
    }
    /* The focused tile's choice index goes out before its caption: a reader that sees the
     * caption change finds the index of the same value. */
    if (slot == state->focus) state->current = tile->current;
    copy_text((char *)state->titles[slot], tile->title);
    copy_text((char *)state->values[slot], tile->value);
    return found;
}

/* Called between groups of tiles while Q is prepared out of sight: reading the settings of all sixteen
 * is the longest piece of that work without a sleep. 0 for a page a key opened. */
#define XT3_Q_TILES_IN_ONE_RUN 4u
static void (*between_tiles)(void);

/* Reads every tile from the stock tables, except slot `skip` (FOCALIZED_XT3_QUICK_TILES for none),
 * which the caller has just read and which counts as an enumerated tile. Called when Q opens and
 * after any change: a value change can move other tiles (a custom setting recall rewrites most
 * settings), and stock redraws them all at once. The focus is kept. */
static void read_tiles(unsigned int skip, int brief)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    unsigned int slot, tiles = 0, mask = 0;
    Focalized_xppRowMasksBegin();
    for (slot = 0; slot < FOCALIZED_XT3_QUICK_TILES; ++slot) {
        if (between_tiles && slot && slot % XT3_Q_TILES_IN_ONE_RUN == 0) between_tiles();
        if (slot != skip && !read_slot(slot, brief)) continue;
        ++tiles;
        mask |= (unsigned int)xt3_q_tiles[slot].enumerated << slot;
    }
    Focalized_xppRowMasksEnd();
    /* Published once the tiles are read: a reader never sees a half-counted set. */
    state->tiles = tiles;
    state->enumerated_mask = mask;
}

unsigned int Focalized_xt3QuickFocus(void) { return Focalized_xt3QuickState.focus; }

void Focalized_xt3QuickFocusSet(unsigned int slot)
{
    if (!xt3_q_block || slot >= Focalized_xt3QuickTileCount()) return;
    Focalized_xt3QuickState.focus = slot;
    publish();
}

const struct Focalized_Xt3QuickCopy *Focalized_xt3QuickCopy(unsigned int slot)
{
    return xt3_q_block && slot < FOCALIZED_XT3_QUICK_TILES ? &xt3_q_tiles[slot] : 0;
}

unsigned int Focalized_xt3QuickGeneration(void) { return generation; }

const struct Focalized_Xt3QuickTile *Focalized_xt3QuickChoices(unsigned int slot)
{
    if (!xt3_q_block || !Focalized_xt3QuickTile(slot, &xt3_q_read) || !xt3_q_read.enumerated) return 0;
    return &xt3_q_read;
}

int Focalized_xt3QuickFrameInFlight(void) { return frame_in_flight(); }

/* 1 when stock's Q MENU BACKGROUND asks for the live image behind Q (TRANSPARENT, key 0; BLACK is 1): one setting for
 * the still modes, one for the movie mode. A body whose settings are not located keeps the solid page. */
int Focalized_xt3QuickLive(void)
{
#ifdef FOCAL_XT3_PROPERTY_Q_BACKGROUND_STILL
    extern volatile unsigned char input_record_mode;
    return setp_effective_get(input_record_mode == FOCAL_XT3_RECORD_MODE_MOVIE ? FOCAL_XT3_PROPERTY_Q_BACKGROUND_MOVIE :
                              FOCAL_XT3_PROPERTY_Q_BACKGROUND_STILL) == 0;
#else
    return 0;
#endif
}

void Focalized_xt3QuickReread(void)
{
    if (!xt3_q_block) return;
    read_tiles(FOCALIZED_XT3_QUICK_TILES, 0);
    publish();
}

/* Stock keeps the settings of BASE in RAM while its Q is up: entering its Q state (X-T4 2.12 0x02043b90, operation 1,
 * state 3) selects BASE, whatever custom setting was recalled before, and copies the settings in use aside; every
 * apply updates the applied setting in the copy, and picking BASE again puts the copy back (0x020444c4, slot 7).
 * Stock's Q state is never entered here, so this does it: without the copy, C7 and back to BASE wrote zeros, or the
 * copy of an earlier stock Q, over the user's settings. A body whose stock selection is not located keeps no copy. */
extern void setp_set(unsigned int property, unsigned int value, unsigned int index) __attribute__((weak));
extern unsigned int setp_get(unsigned int property, unsigned int index);
static unsigned int custom_stored; /* the SELECT CUSTOM SETTING the camera held as Q opened */
/* Stock's selection and the last one confirmed, as this Q left them. Stock clears both late in the camera's start; a Q
 * opened before that would go on from C1, with nothing recalled. */
static unsigned char custom_left[2];
static volatile unsigned char *custom_of; /* the position's they are; the switch can turn while Q is up */
static void custom_note(void)
{
    volatile unsigned char *selected = custom_of = Focal_xt3QuickCustomHeld();
    if (selected) custom_left[0] = selected[0], custom_left[1] = selected[1];
}
static void custom_restore(void)
{
    volatile unsigned char *selected = Focal_xt3QuickCustomHeld();
    if (!selected || selected != custom_of) return;
    selected[0] = custom_left[0];
    selected[1] = custom_left[1];
}

/* Focalized_xt3QuickHoldBase has selected BASE and made the copy; the position in use has its selection and the last one
 * confirmed, and the other position's stay. */
static void keep_base(void)
{
    if (!Focal_xt3QuickCustomHeld()) return;
    custom_note();
    custom_stored = setp_get(Focal_xt3QuickCustomProperty(), 0);
}

/* Applies choice `index` of the tile just read. Stock's Q stores its SELECT CUSTOM SETTING only as it closes, and not
 * when it closes on BASE; the apply stores each step, so BASE puts back what the camera held. */
static int apply_choice(unsigned int index)
{
    const struct Focalized_XppChoices *choices = &xt3_q_read.choices;
    if (!Focalized_xppMenuApplyChoice(choices, index)) return 0;
    custom_note();
    if (setp_set && Focal_xt3QuickCustomHeld() &&
            choices->property == Focal_xt3QuickCustomProperty() && choices->choice[index].key == XT3_Q_CUSTOM_BASE)
        setp_set(choices->property, custom_stored, 0);
    return 1;
}

int Focalized_xt3QuickPrepare(void (*between)(void))
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    if (!xt3_q_block) {
        xt3_q_block = FM_FocalHost_allocate(sizeof *xt3_q_block);
        if (!xt3_q_block) return 0;
        memset(xt3_q_block, 0, sizeof *xt3_q_block);
    }
    charset_queued = 0;
    reread_pending = frame_dirty = 0;
    flash_unit_seen = XT3_Q_FLASH_UNIT_CHANGES();
    applied_slot = FOCALIZED_XT3_QUICK_TILES;
    applied_from = ~0u;
    state->property = state->value = state->apply_count = state->apply_refused = 0;
    keep_base();
    /* Q shows with what its tiles hold; they are read whole once it has stood still, as after a step: stock's
     * answers about every value of every tile were two thirds of the time it took to open. */
    between_tiles = between;
    read_tiles(FOCALIZED_XT3_QUICK_TILES, 1);
    between_tiles = 0;
    reread_pending = 1;
    tick_ms = FM_FocalHost_timestampMs();
    state->focus = 0;
    publish();
    return state->tiles != 0;
}

unsigned int Focalized_xt3QuickColumns(void)
{
#ifdef FOCAL_XT3_Q_MIDDLE_STILL
    /* Stock lays a set of four out two by two. */
    if (Focalized_xt3StyleGet() != FOCALIZED_XT3_STYLE_STOCK && Focalized_xt3QuickTileCount() == 4u) return 2u;
#endif
    return XT3_Q_COLUMNS;
}

/* The d-pad: left and right step through a row, up and down through a column, both wrapping within
 * their own row or column (stock: RIGHT on the bar's last tile lands on its first, the SELF-TIMER).
 * The rows are those of the tiles stock's slot set has. */
void Focalized_xt3QuickMove(int columns, int rows)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    int count = (int)Focalized_xt3QuickTileCount();
    int focus = (int)state->focus;
    const int width = (int)Focalized_xt3QuickColumns();
    int column;
    if (count < width || focus >= count) return;
    column = (focus % width + columns + width) % width;
    focus = focus - focus % width + column;
    focus = (focus + rows * width + count) % count;
    state->focus = (unsigned int)focus;
    publish();
}

/* Steps the focused enumerated tile to the next (direction 1) or previous allowed choice, wrapping (a tile with `end_stop` stops at its ends),
 * through the stock apply path, then re-reads the tile for its new value caption. The page keeps
 * no choice tables, so the tile is read again here. 1 when the value changed. */
int Focalized_xt3QuickStep(int direction)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    unsigned int slot = state->focus, next, checked, count, start_key, skip, start_current;
    struct Focalized_Xt3QuickCopy *tile = &xt3_q_tiles[slot];
    state->step_ms[0] = FM_FocalHost_timestampMs();
    step_frames_base = XT3_Q_FRAMES_STARTED();
    state->step_frames = 0;
    custom_restore();
    if (!tile->enumerated || !Focalized_xt3QuickTile(slot, &xt3_q_read) || !xt3_q_read.enumerated)
        return 0;
    count = xt3_q_read.choices.count;
    /* Stock's reaction to our apply (AF MODE re-initializes its area) can show the old value for a
     * moment: a step of the same tile in that window starts from the choice just applied. */
    if (applied_slot == slot && applied_to < count && xt3_q_read.choices.current == applied_from &&
            FM_FocalHost_timestampMs() - applied_ms < XT3_Q_SETTLE_MS)
        xt3_q_read.choices.current = applied_to;
    next = xt3_q_read.choices.current;
    start_current = xt3_q_read.choices.current;
    start_key = xt3_q_read.choices.choice[next].key;
    for (checked = 0; checked < count; ++checked) {
        if (xt3_q_read.end_stop && (direction < 0 ? next == 0 : next + 1u >= count)) return 0;
        next = direction < 0 ? (next + count - 1u) % count : (next + 1u) % count;
        if (!xt3_q_read.choices.choice[next].allowed) continue;
        if (next == xt3_q_read.choices.current) return 0;
        state->property = xt3_q_read.choices.property;
        if (!apply_choice(next)) {
            /* Stock refused this choice (e.g. a size the aspect setting excludes): try the next one. */
            ++state->apply_refused;
            continue;
        }
        /* A choice stock does not take on this body leaves the setting as it was. */
        if (!xt3_q_read.read_back ||
                setp_effective_get(xt3_q_read.choices.property) == xt3_q_read.choices.choice[next].key)
            break;
    }
    if (checked == count) {
        /* No choice took: a refused apply can still have moved the setting, so put it back. */
        if (xt3_q_read.read_back && setp_effective_get(xt3_q_read.choices.property) != start_key)
            (void)Focalized_xppMenuApplyChoice(&xt3_q_read.choices, xt3_q_read.choices.current);
        return 0;
    }
    state->step_ms[1] = FM_FocalHost_timestampMs();
    /* The stepped tile's caption and choice index go out before the count: a reader that sees the
     * count change finds the new value there, before the other tiles are read again. */
    skip = read_slot(slot, 0) && xt3_q_tiles[slot].enumerated ? slot : FOCALIZED_XT3_QUICK_TILES;
    ++state->apply_count;
    state->value = Focalized_xt3QuickHeld(xt3_q_read.choices.property);
    applied_ms = state->step_ms[1];
    applied_slot = slot;
    applied_from = start_current;
    applied_to = next;
    if (xt3_q_read.choices.property == Focal_xt3QuickCustomProperty()) {
        /* A recall rewrites most settings: every tile is read before the frame. */
        read_tiles(skip, 0);
        reread_pending = 0;
    } else {
        reread_pending = 1;
        tick_ms = applied_ms;
    }
    publish();
    state->step_ms[2] = FM_FocalHost_timestampMs();
    /* A tick while a frame is in flight is drawn by the one frame Idle requests when it is shown. */
    if (frame_in_flight()) {
        frame_dirty = 1;
        ++state->coalesced;
        return 0;
    }
    return 1;
}

static unsigned int tile_hash(unsigned int slot)
{
    const unsigned char *byte = (const unsigned char *)&xt3_q_tiles[slot];
    unsigned int i, hash = 2166136261u;
    for (i = 0; i < sizeof xt3_q_tiles[slot]; ++i) hash = (hash ^ byte[i]) * 16777619u;
    return hash;
}

/* Each stock output pass while Q is open, on the UI task. 1 when the page needs another frame. */
int Focalized_xt3QuickIdle(void)
{
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    unsigned int before[FOCALIZED_XT3_QUICK_TILES], slot, mask = 0, changed = 0;
    int in_flight;
    if (state->step_ms[0]) state->step_frames = XT3_Q_FRAMES_STARTED() - step_frames_base;
    in_flight = frame_in_flight();
    /* Behind a live image a new frame can start before the last one shows, each time: the tiles are read all the same
     * once they have waited for a whole frame. */
    if (in_flight && !(reread_pending && FM_FocalHost_timestampMs() - tick_ms >= XT3_Q_FRAME_LIMIT_MS)) return 0;
    if (frame_dirty && !in_flight) {
        /* The frame that was in flight is shown: one more frame draws every tick since it started. */
        frame_dirty = 0;
        changed = 1;
    }
    if (flash_unit_seen != XT3_Q_FLASH_UNIT_CHANGES() && !Focalized_xt3QuickAssignActive()) {
        flash_unit_seen = XT3_Q_FLASH_UNIT_CHANGES();
        reread_pending = 1;
        tick_ms = 0;
    }
    if (!reread_pending || FM_FocalHost_timestampMs() - tick_ms < XT3_Q_QUIET_MS) return (int)changed;
    reread_pending = 0;
    for (slot = 0; slot < FOCALIZED_XT3_QUICK_TILES; ++slot) before[slot] = tile_hash(slot);
    custom_restore();
    read_tiles(FOCALIZED_XT3_QUICK_TILES, 0);
    publish();
    for (slot = 0; slot < FOCALIZED_XT3_QUICK_TILES; ++slot)
        if (before[slot] != tile_hash(slot)) mask |= 1u << slot;
    ++state->rereads;
    state->reread_diff_mask = mask;
    if (in_flight) {
        frame_dirty |= mask != 0;
        return 0;
    }
    return (int)(changed | (mask != 0));
}

/* The stock Q screen (measured on the stock X-T3, 720x480): the title band, then three rows of
 * 180x96 cells holding 130x70 tiles. The bottom bar row and the END/SET guide are drawn below the
 * three rows (stock_quick_bar). */
enum {
    STOCK_Q_TITLE_HEIGHT = 48, STOCK_Q_TITLE_LEFT = 27, STOCK_Q_TITLE_TEXT = 43,
    STOCK_Q_TITLE_TRACKING = 3, STOCK_Q_TITLE_GAP = 8, STOCK_Q_TITLE_LONG = 18, STOCK_Q_TITLE_LONG_PERCENT = 77,
    STOCK_Q_CELL_WIDTH = 180, STOCK_Q_CELL_HEIGHT = 96, STOCK_Q_INSET_X = 25, STOCK_Q_INSET_Y = 13,
    STOCK_Q_TILE_WIDTH = 130, STOCK_Q_TILE_HEIGHT = 70, STOCK_Q_ROWS = 3,
    STOCK_Q_RING = 2, STOCK_Q_ARROW = 13, STOCK_Q_ARROW_STRIPS = 7,
};

#define STOCK_Q_GRAY(v) ((Clay_Color){(v), (v), (v), 255})
static const Clay_Color STOCK_Q_GROUND = STOCK_Q_GRAY(34), STOCK_Q_BLACK = STOCK_Q_GRAY(0),
                        STOCK_Q_RING_COLOR = STOCK_Q_GRAY(24), STOCK_Q_HIGHLIGHT = STOCK_Q_GRAY(75),
                        STOCK_Q_ARROW_COLOR = {128, 176, 217, 255}, STOCK_Q_INK_FOCUSED = STOCK_Q_GRAY(0),
                        STOCK_Q_DIM_FOCUSED = STOCK_Q_GRAY(120);

/* The tile's vertical gradient as flat bands (the runtime has no gradient fill): the 64 rows under the
 * highlight go 48 to 33; a focused tile's 68 rows under its 2 white rows go 193 to 219. */
static const unsigned char stock_q_dark_band[6] = {11, 11, 11, 11, 10, 10};
static const unsigned char stock_q_dark_level[6] = {48, 45, 42, 39, 36, 33};
static const unsigned char stock_q_light_band[5] = {14, 14, 14, 13, 13};
static const unsigned char stock_q_light_level[5] = {194, 200, 206, 212, 218};

/* A triangle of 1 pixel strips, as stock's blue arrows: direction 0 up, 1 down, 2 left, 3 right. */
static void stock_q_arrow(unsigned int direction, float x, float y)
{
    unsigned int i;
    int horizontal = direction >= 2, flip = direction & 1u;
    CLAY(FOCAL_ID("xt3-q-arrow"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(horizontal ? STOCK_Q_ARROW_STRIPS : STOCK_Q_ARROW),
                              CLAY_SIZING_FIXED(horizontal ? STOCK_Q_ARROW : STOCK_Q_ARROW_STRIPS)},
                   .layoutDirection = horizontal ? CLAY_LEFT_TO_RIGHT : CLAY_TOP_TO_BOTTOM,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {x, y}, .zIndex = 3},
    }) {
        for (i = 0; i < STOCK_Q_ARROW_STRIPS; ++i) FOCAL_KEYED(i) {
            float length = (float)(2u * (flip ? STOCK_Q_ARROW_STRIPS - 1u - i : i) + 1u);
            CLAY(FOCAL_ID("xt3-q-arrow-strip"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(horizontal ? 1 : length),
                                      CLAY_SIZING_FIXED(horizontal ? length : 1)}},
                .backgroundColor = STOCK_Q_ARROW_COLOR,
            }) {}
        }
    }
}

/* A tile's art, stacked at one pen position as stock draws the badge under the value: the 80x48
 * box is centered on the tile. A tile with no art shows its value's text. */
static void stock_q_content(const struct Focalized_Xt3QuickCopy *tile, Clay_Color ink)
{
    CLAY(FOCAL_ID("xt3-q-art"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_WIDTH),
                              CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_HEIGHT)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_CENTER_CENTER,
                                      .element = CLAY_ATTACH_POINT_CENTER_CENTER},
                     .zIndex = 2},
    }) {
        if (tile->badge_art[0])
            CLAY_TEXT(Focal_text(tile->badge_art, (unsigned int)strlen(tile->badge_art)), CLAY_TEXT_CONFIG({
                .fontSize = FOCALIZED_XT3_ICON_QUICK_HEIGHT, .textColor = ink,
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
        if (tile->value_art[0])
            CLAY(FOCAL_ID("xt3-q-art-value"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_WIDTH),
                                      CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_HEIGHT)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                              .element = CLAY_ATTACH_POINT_LEFT_TOP},
                             .zIndex = 2},
            }) {
                CLAY_TEXT(Focal_text(tile->value_art, (unsigned int)strlen(tile->value_art)),
                          CLAY_TEXT_CONFIG({.fontSize = FOCALIZED_XT3_ICON_QUICK_HEIGHT, .textColor = ink,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        else if (tile->mod_value && tile->badge_art[0])
            CLAY(FOCAL_ID("xt3-q-art-caption"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_WIDTH / 2),
                                      CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_HEIGHT)},
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .attachPoints = {.parent = CLAY_ATTACH_POINT_RIGHT_TOP,
                                              .element = CLAY_ATTACH_POINT_RIGHT_TOP},
                             .zIndex = 2},
            }) {
                CLAY_TEXT(Focal_text(tile->value, (unsigned int)strlen(tile->value)), CLAY_TEXT_CONFIG({
                    .fontSize = 20, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        else if ((!tile->badge_art[0] || tile->worded) && tile->value[0])
            CLAY_TEXT(Focal_text(tile->value, (unsigned int)strlen(tile->value)), CLAY_TEXT_CONFIG({
                .fontSize = 20, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static void stock_q_band(unsigned int height, unsigned int level)
{
    CLAY(FOCAL_ID("xt3-q-band"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}},
        .backgroundColor = STOCK_Q_GRAY(level),
    }) {}
}

/* The bar's separators at the tile columns' edges (43 / 33 / 38 on the bar, drawn as one 3 pixel line)
 * and the 3 pixel lines' vertical extent: the band's rows. */
enum { STOCK_Q_SEPARATOR_LEFT = 22, STOCK_Q_SEPARATOR_RIGHT = 155, STOCK_Q_SEPARATOR_WIDTH = 3,
       STOCK_Q_BAR_TOP = 10, STOCK_Q_BAR_BAND = 74 };

static void stock_q_separator(float x)
{
    CLAY(FOCAL_ID("xt3-q-separator"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_SEPARATOR_WIDTH), CLAY_SIZING_FIXED(STOCK_Q_BAR_BAND)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {x, STOCK_Q_BAR_TOP}, .zIndex = 1},
        .backgroundColor = STOCK_Q_GRAY(38),
    }) {}
}

/* `bar`: a cell of the bottom function bar, which has no tile box: the band shows through it. */
static void stock_q_tile(unsigned int index, int focused, int bar)
{
    const struct Focalized_Xt3QuickCopy *tile = &xt3_q_tiles[index];
    const struct Focal_Theme *theme = Focal_theme();
    /* A tile with no art and no enumerated choices is dimmed; stock's own tiles all carry art. */
    int dim = !tile->enumerated && !tile->value_art[0] && !tile->badge_art[0];
    Clay_Color ink = focused ? (dim ? STOCK_Q_DIM_FOCUSED : STOCK_Q_INK_FOCUSED)
                             : (dim ? theme->text_disabled : theme->text);
    unsigned int i;
    FOCAL_LAYER(FOCAL_IDI("xt3-q-cell", index),
        .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_CELL_WIDTH), CLAY_SIZING_FIXED(STOCK_Q_CELL_HEIGHT)},
                   .padding = {STOCK_Q_INSET_X, STOCK_Q_INSET_X, STOCK_Q_INSET_Y, STOCK_Q_INSET_Y}},
        .backgroundColor = focused ? STOCK_Q_BLACK : (bar ? (Clay_Color){0, 0, 0, 0} : STOCK_Q_GROUND),
    ) {
        if (!focused && bar) {
            FOCAL_KEYED(0) stock_q_separator(STOCK_Q_SEPARATOR_LEFT);
            FOCAL_KEYED(1) stock_q_separator(STOCK_Q_SEPARATOR_RIGHT);
            CLAY(FOCAL_ID("xt3-q-tile"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_TILE_WIDTH), CLAY_SIZING_FIXED(STOCK_Q_TILE_HEIGHT)}},
            }) {
                stock_q_content(tile, ink);
            }
        } else if (focused) {
            CLAY(FOCAL_ID("xt3-q-tile"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_TILE_WIDTH), CLAY_SIZING_FIXED(STOCK_Q_TILE_HEIGHT)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
            }) {
                CLAY(FOCAL_ID("xt3-q-top"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(2)}},
                    .backgroundColor = STOCK_Q_GRAY(255),
                }) {}
                for (i = 0; i < sizeof stock_q_light_band; ++i) FOCAL_KEYED(i)
                    stock_q_band(stock_q_light_band[i], stock_q_light_level[i]);
                stock_q_content(tile, ink);
            }
            FOCAL_KEYED(0) stock_q_arrow(0, (float)((STOCK_Q_CELL_WIDTH - STOCK_Q_ARROW) / 2), 4);
            FOCAL_KEYED(1) stock_q_arrow(1, (float)((STOCK_Q_CELL_WIDTH - STOCK_Q_ARROW) / 2), 85);
            FOCAL_KEYED(2) stock_q_arrow(2, 5, (float)((STOCK_Q_CELL_HEIGHT - STOCK_Q_ARROW) / 2));
            FOCAL_KEYED(3) stock_q_arrow(3, 168, (float)((STOCK_Q_CELL_HEIGHT - STOCK_Q_ARROW) / 2));
        } else {
            CLAY(FOCAL_ID("xt3-q-tile"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_TILE_WIDTH), CLAY_SIZING_FIXED(STOCK_Q_TILE_HEIGHT)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .padding = {STOCK_Q_RING, STOCK_Q_RING, STOCK_Q_RING, STOCK_Q_RING}},
                .border = {.color = STOCK_Q_RING_COLOR,
                           .width = {STOCK_Q_RING, STOCK_Q_RING, STOCK_Q_RING, STOCK_Q_RING}},
            }) {
                CLAY(FOCAL_ID("xt3-q-highlight"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(2)}},
                    .backgroundColor = STOCK_Q_HIGHLIGHT,
                }) {}
                for (i = 0; i < sizeof stock_q_dark_band; ++i) FOCAL_KEYED(i)
                    stock_q_band(stock_q_dark_band[i], stock_q_dark_level[i]);
                stock_q_content(tile, ink);
            }
        }
    }
}

/* The bar's gradient as flat bands (stock: 100 at y346 falling to 70 at y348, then to 46 at y418, the
 * lower edge lines 16 and 28 above black): its heights and levels, from y346 down. */
static const unsigned char stock_q_bar_band[6] = {2, 14, 14, 14, 14, 16};
static const unsigned char stock_q_bar_level[6] = {100, 70, 64, 58, 52, 46};

/* The END/SET guide: END (measured, ink x450..501, y453..469) with its button's plate to the left.
 * Unverified: the FujiMod banner covers y>=432 in the stock frames, so SET's place (x250, mirrored
 * from END's 55 pixel gap to its plate) and the plates' glyphs are inferred from the stock menu's
 * footer: only the BACK plate (U+F000) is known and it is drawn left of END; SET has no plate. */
enum { STOCK_Q_GUIDE_TOP = 96, STOCK_Q_GUIDE_HEIGHT = 48, STOCK_Q_GUIDE_PAD = 10,
       STOCK_Q_GUIDE_SET = 250, STOCK_Q_GUIDE_PLATE = 365, STOCK_Q_GUIDE_END = 450,
       STOCK_Q_GUIDE_SIZE = 25, STOCK_Q_GUIDE_TRACKING = 5 };
static const Clay_Color STOCK_Q_GUIDE_INK = STOCK_Q_GRAY(140);

static void stock_q_guide_text(const char *text, unsigned int length, float x, unsigned int size)
{
    CLAY(FOCAL_ID("xt3-q-guide-item"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(STOCK_Q_GUIDE_HEIGHT)},
                   .padding = {0, 0, STOCK_Q_GUIDE_PAD, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {x, STOCK_Q_GUIDE_TOP}, .zIndex = 1},
    }) {
        CLAY_TEXT(Focal_text(text, length), CLAY_TEXT_CONFIG({
            .fontSize = (uint16_t)size, .textColor = STOCK_Q_GUIDE_INK,
            .letterSpacing = size == STOCK_Q_GUIDE_SIZE ? STOCK_Q_GUIDE_TRACKING : 0,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* Stock's bottom bar, from the grid's last row down (y336): the band and its lower edge lines behind
 * the four function tiles (slots 12..15), then the guide, on black. */
static void stock_quick_bar(const struct Focal_Theme *theme)
{
    unsigned int i;
    CLAY(FOCAL_ID("xt3-q-bar"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = STOCK_Q_BLACK,
    }) {
        /* One identity per band: the loop's keys 0..5, then these. */
        FOCAL_KEYED(10) stock_q_band(STOCK_Q_BAR_TOP, 34);
        for (i = 0; i < sizeof stock_q_bar_band; ++i) FOCAL_KEYED(i)
            stock_q_band(stock_q_bar_band[i], stock_q_bar_level[i]);
        FOCAL_KEYED(11) stock_q_band(2, 16);
        FOCAL_KEYED(12) stock_q_band(5, 0);
        FOCAL_KEYED(13) stock_q_band(2, 28);
        CLAY(FOCAL_ID("xt3-q-bar-row"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(STOCK_Q_CELL_WIDTH * XT3_Q_COLUMNS),
                                  CLAY_SIZING_FIXED(STOCK_Q_CELL_HEIGHT)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                         .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                          .element = CLAY_ATTACH_POINT_LEFT_TOP},
                         .zIndex = 1},
        }) {
            for (i = 0; i < XT3_Q_COLUMNS; ++i) FOCAL_KEYED(i)
                stock_q_tile(STOCK_Q_ROWS * XT3_Q_COLUMNS + i,
                             Focalized_xt3QuickState.focus == STOCK_Q_ROWS * XT3_Q_COLUMNS + i, 1);
        }
        FOCAL_KEYED(0) stock_q_guide_text("SET", 3, STOCK_Q_GUIDE_SET, STOCK_Q_GUIDE_SIZE);
        FOCAL_KEYED(1) stock_q_guide_text("\xef\x80\x80", 3, STOCK_Q_GUIDE_PLATE, theme->guide_height);
        FOCAL_KEYED(2) stock_q_guide_text("END", 3, STOCK_Q_GUIDE_END, STOCK_Q_GUIDE_SIZE);
    }
}



volatile struct Focalized_Xt3QuickAssignState Focalized_xt3QuickAssignState;
enum { XT3_Q_POPUP_CELLS = 5 };
static char xt3_q_assign_vis[XT3_Q_POPUP_CELLS][FOCAL_TEXT_BYTES];
static unsigned int xt3_q_assign_vis_count;

static char xt3_q_list_art[XT3_Q_POPUP_CELLS][2][5]; /* a cell's badge and value art, empty for none */
static unsigned char xt3_q_list_solid[XT3_Q_POPUP_CELLS]; /* 1: FujiMod's own art, drawn plain white */

static void q_assign_refresh(void)
{
    volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    unsigned int per = XT3_Q_POPUP_CELLS, i;
    unsigned int avail = st->count > st->top ? st->count - st->top : 0;
    if (avail > per) avail = per;
    xt3_q_assign_vis_count = avail;
    /* The values are read again: the read buffer is shared with the dial and the re-reads. */
    if (!Focalized_xt3QuickTile(st->slot, &xt3_q_read) || !xt3_q_read.enumerated) {
        xt3_q_assign_vis_count = 0;
        return;
    }
    for (i = 0; i < avail; ++i) {
        xt3_q_assign_vis[i][0] = 0;
        xt3_q_list_art[i][0][0] = xt3_q_list_art[i][1][0] = 0;
        xt3_q_list_solid[i] = 0;
        if (xt3_q_tiles[st->slot].custom_set) {
            char name[FOCAL_TEXT_BYTES];
            char *text = xt3_q_assign_vis[i];
            const unsigned int key = xt3_q_read.choices.choice[st->top + i].key;
            if (key >= 7u) { /* the key past C7 is BASE (no custom setting) */
                copy_text(text, "BASE");
                continue;
            }
            text[0] = 'C';
            text[1] = (char)('1' + key);
            text[2] = 0;
            if (Focalized_xt3MenuCustomName(key, name, sizeof name)) {
                text[2] = ' ';
                copy_text(text + 3, name);
            }
        } else {
            (void)Focalized_xt3QuickChoiceText(&xt3_q_read, st->top + i, xt3_q_assign_vis[i], FOCAL_TEXT_BYTES);
            if (xt3_q_read.worded) continue;
            /* A value without a caption draws stock's popup art for it, as its tile does. */
            Focalized_xt3IconGlyph(xt3_q_read.choice_icon[st->top + i][0], FOCALIZED_XT3_ICON_QUICK, xt3_q_list_art[i][0]);
            Focalized_xt3IconGlyph(xt3_q_read.choice_icon[st->top + i][1], FOCALIZED_XT3_ICON_QUICK, xt3_q_list_art[i][1]);
            xt3_q_list_solid[i] = (xt3_q_read.choice_icon[st->top + i][1] & 0xffffffu) >= 0xcdcu; /* xpp_icon_table ids */
        }
    }
}

int Focalized_xt3QuickAssignActive(void)
{
    return Focalized_xt3QuickAssignState.open != 0;
}

int Focalized_xt3QuickValuesOpen(unsigned int slot)
{
    volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    unsigned int row;
    if (!xt3_q_block || slot >= FOCALIZED_XT3_QUICK_TILES || !xt3_q_tiles[slot].enumerated ||
        !Focalized_xt3QuickTile(slot, &xt3_q_read) || !xt3_q_read.enumerated || !xt3_q_read.choices.count)
        return 0;
    st->dimmed = 0;
    for (row = 0; row < xt3_q_read.choices.count && row < 32u; ++row)
        if (!xt3_q_read.choices.choice[row].allowed) st->dimmed |= 1u << row;
    st->slot = slot;
    st->count = xt3_q_read.choices.count;
    st->row = xt3_q_read.choices.current < st->count ? xt3_q_read.choices.current : 0;
    st->top = st->row < XT3_Q_POPUP_CELLS ? 0 : st->row - XT3_Q_POPUP_CELLS + 1u;
    st->open = 1u;
    q_assign_refresh();
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
    return 1;
}

void Focalized_xt3QuickAssignClose(void)
{
    if (!Focalized_xt3QuickAssignState.open) return;
    Focalized_xt3QuickAssignState.open = 0;
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
}

void Focalized_xt3QuickAssignMove(int delta)
{
    volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    if (!st->open || !st->count || !delta) return;
    st->row = delta < 0 ? (st->row + st->count - 1u) % st->count : (st->row + 1u) % st->count;
    if (st->row < st->top) st->top = st->row;
    else if (st->row >= st->top + XT3_Q_POPUP_CELLS) st->top = st->row - XT3_Q_POPUP_CELLS + 1u;
    q_assign_refresh();
    FM_FocalHost_redraw();
}

int Focalized_xt3QuickAssignSelect(void)
{
    volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    if (!st->open) return 0;
    /* Read again just before the apply: the list may be stale after a re-read. */
    if (Focalized_xt3QuickTile(st->slot, &xt3_q_read) && xt3_q_read.enumerated &&
        st->row < xt3_q_read.choices.count && st->row != xt3_q_read.choices.current &&
        apply_choice(st->row)) {
        ++st->apply_count;
        read_tiles(FOCALIZED_XT3_QUICK_TILES, 0);
        publish();
    }
    st->open = 0;
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
    return 1;
}

/* ---- Touch gestures for Q-menu ------------------------------------------------------------- */

struct xt3_q_touch {
    float cell_w;
    float cell_h;
    float top_offset;
    unsigned int rows;
    unsigned int down_slot;
};

static struct xt3_q_touch xt3_q_touch;

static int xt3_q_slot_at(const struct xt3_q_touch *t, float local_x, float local_y,
                         unsigned int *slot)
{
    float y = local_y - t->top_offset;
    unsigned int col, row, index;
    if (!t || t->cell_w <= 0.0f || t->cell_h <= 0.0f || local_x < 0.0f || y < 0.0f) return 0;
    col = (unsigned int)(local_x / t->cell_w);
    row = (unsigned int)(y / t->cell_h);
    if (col >= XT3_Q_COLUMNS || row >= t->rows) return 0;
    index = row * XT3_Q_COLUMNS + col;
    if (index >= Focalized_xt3QuickTileCount()) return 0;
    *slot = index;
    return 1;
}

static int xt3_q_grid_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_q_touch *t = context;
    volatile struct Focalized_Xt3QuickState *state = &Focalized_xt3QuickState;
    unsigned int slot;
    if (!t || !xt3_q_block) return 0;
    if (Focalized_xt3QuickAssignState.open) {
        if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) Focalized_xt3QuickAssignClose();
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        if (!xt3_q_slot_at(t, gesture->local_x, gesture->local_y, &slot)) return 0;
        t->down_slot = slot;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        float dx = gesture->x - gesture->start_x;
        float dy = gesture->y - gesture->start_y;
        if (dx < 0.0f) dx = -dx;
        if (dy < 0.0f) dy = -dy;
        if (dx > 36.0f || dy > 36.0f) return 1;
        if (!xt3_q_slot_at(t, gesture->local_x, gesture->local_y, &slot) || slot != t->down_slot)
            return 1;
        state->focus = slot;
        publish();
        {
            (void)Focalized_xt3QuickValuesOpen(slot);
        }
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}


static int xt3_q_grid_long_press(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_q_touch *t = context;
    unsigned int slot;
    if (!t || !xt3_q_block) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE)
        return xt3_q_slot_at(t, gesture->local_x, gesture->local_y, &slot);
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        if (xt3_q_slot_at(t, gesture->local_x, gesture->local_y, &slot)) {
            Focalized_xt3QuickState.focus = slot;
            publish();
            if (Focalized_xt3QuickEditOpen(slot))
                Focalized_xt3QuickAssignState.open = 0; /* the page replaces the tile's values */
        }
        return 1;
    }
    return 1;
}

/* A tap on the title does nothing (stock's does not close Q): the first tap after boot landed there
 * and closed the page. */
static int xt3_q_title_tap(void *context, const struct Focal_Gesture *gesture)
{
    (void)context;
    (void)gesture;
    return 1;
}

static void stock_quick_title(const struct Focal_Theme *theme)
{
    Clay_String name = Focal_modelString(&xt3_q_title);
    const struct Focalized_Xt3QuickCopy *tile = &xt3_q_tiles[Focalized_xt3QuickState.focus];
    /* SELECT CUSTOM SETTING is titled SELECT with the back plate (U+F000), as stock. */
    const char *glyph = tile->glyph;
    if (tile->custom_set) {
        /* SELECT and the custom setting's number and name, as stock: the one the popup's cursor is
         * on while it is open, otherwise the one selected (key 7 is BASE). */
        static char custom_title[16 + FOCAL_TEXT_BYTES];
        const volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
        unsigned int key = st->open && &xt3_q_tiles[st->slot] == tile &&
            st->row < xt3_q_read.choices.count ? xt3_q_read.choices.choice[st->row].key :
            Focalized_xt3QuickHeld(Focal_xt3QuickCustomProperty());
        glyph = "\xef\x80\x80";
        copy_text(custom_title, "SELECT ");
        if (key < 7u) {
            custom_title[7] = 'C';
            custom_title[8] = (char)('1' + key);
            custom_title[9] = 0;
            if (Focalized_xt3MenuCustomName(key, custom_title + 10, FOCAL_TEXT_BYTES)) custom_title[9] = ' ';
        } else copy_text(custom_title + 7, "BASE");
        name = Focal_text(custom_title, (unsigned int)strlen(custom_title));
    } else
        name = Focal_text(name.chars, (unsigned int)name.length);
    {
        const Clay_ElementId title_id = FOCAL_ID("xt3-q-title");
        FOCAL_LAYER(title_id,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(STOCK_Q_TITLE_HEIGHT)},
                       .padding = {STOCK_Q_TITLE_LEFT, 0, 0, 0},
                       .childGap = STOCK_Q_TITLE_GAP, /* the icon must not touch the name */
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = STOCK_Q_GROUND,
            .interactive = true,
        ) {
            if (Focal_hasContext())
                (void)Focal_Gesture_attach(title_id.id, FOCAL_GESTURE_TAP, 0, xt3_q_title_tap, 0);
        CLAY(FOCAL_ID("xt3-q-title-glyph"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(STOCK_Q_TITLE_TEXT), CLAY_SIZING_FIT(0)}},
        }) {
            if (glyph[0])
                CLAY_TEXT(Focal_text(glyph, 3), CLAY_TEXT_CONFIG({
                    .fontSize = theme->tab_camera_size, .textColor = theme->title_text,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        /* A long title is drawn condensed, as stock narrows it to fit its band. */
        if (name.length)
            CLAY_TEXT(name, CLAY_TEXT_CONFIG({
                .fontSize = theme->title_text_size, .textColor = theme->title_text,
                .fontId = name.length >= STOCK_Q_TITLE_LONG ?
                    (uint16_t)X70_FONT_CONDENSED(0, X70_FONT_CONDENSE_PERCENT(STOCK_Q_TITLE_LONG_PERCENT)) : 0,
                .letterSpacing = STOCK_Q_TITLE_TRACKING, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/* Stock's Q popup: a light band over the grid beside the tile's row (below the top row's tiles,
 * above the others'), five values as their popup art with the focused one boxed in white, and blue
 * arrows at its ends. Placement and sizes measured on the X-T3's screen. */
enum { XT3_Q_POPUP_X = 20, XT3_Q_POPUP_W = 600, XT3_Q_POPUP_H = 88, XT3_Q_POPUP_CELL = 108,
       XT3_Q_POPUP_TOP_ROW_Y = 90, XT3_Q_POPUP_OVERLAP = 8, XT3_Q_POPUP_BOX = 3 };
/* The band is the bottom bar's top band (stock_q_bar_level[1]), as stock's popup. */
static const Clay_Color XT3_Q_POPUP_BAND = STOCK_Q_GRAY(70), XT3_Q_POPUP_INK = {40, 40, 40, 255};
static float xt3_q_popup_left;

static int xt3_q_popup_tap(void *context, const struct Focal_Gesture *gesture)
{
    volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    float x = gesture->local_x - xt3_q_popup_left;
    unsigned int idx;
    (void)context;
    if (!st->open) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        idx = x < 0.0f ? ~0u : (unsigned int)(x / (float)XT3_Q_POPUP_CELL);
        if (idx < xt3_q_assign_vis_count) {
            st->row = st->top + idx;
            (void)Focalized_xt3QuickAssignSelect();
        } else if (gesture->local_x < xt3_q_popup_left) {
            Focalized_xt3QuickAssignMove(-1);
        } else {
            Focalized_xt3QuickAssignMove(1);
        }
    }
    return 1;
}

/* A blue triangle pointing left (dir < 0) or right, as stock's ends; none when show is 0. */
static void q_popup_arrow(int dir, int show)
{
    unsigned int i;
    /* Each end is its own scope: the two ends declared the same element ids, which Clay
     * rejects (a duplicate id), so every frame with the band failed and closed the Q page. */
    FOCAL_KEYED(dir < 0 ? 0u : 1u)
    CLAY(FOCAL_ID("xt3-qp-arrow"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        if (show)
            for (i = 0; i < 7u; ++i) FOCAL_KEYED(i) {
                const unsigned int h = 2u + 2u * (dir < 0 ? i : 6u - i);
                CLAY(FOCAL_ID("xt3-qp-arrow-strip"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(2), CLAY_SIZING_FIXED(h)}},
                    .backgroundColor = STOCK_Q_ARROW_COLOR,
                }) {}
            }
    }
}

static void q_values_popup(void)
{
    const volatile struct Focalized_Xt3QuickAssignState *st = &Focalized_xt3QuickAssignState;
    const Clay_ElementId band_id = FOCAL_ID("xt3-qp-band");
    const unsigned int row = st->slot / XT3_Q_COLUMNS;
    const float y = row == 0 ? (float)XT3_Q_POPUP_TOP_ROW_Y :
        (float)(STOCK_Q_TITLE_HEIGHT + row * STOCK_Q_CELL_HEIGHT + XT3_Q_POPUP_OVERLAP - XT3_Q_POPUP_H);
    unsigned int i;
    xt3_q_popup_left = (float)(XT3_Q_POPUP_W - XT3_Q_POPUP_CELL * XT3_Q_POPUP_CELLS) / 2.0f;
    CLAY(band_id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_Q_POPUP_W), CLAY_SIZING_FIXED(XT3_Q_POPUP_H)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = XT3_Q_POPUP_BAND,
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {(float)XT3_Q_POPUP_X, y},
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .zIndex = 10},
        .interactive = true,
    }) {
        if (Focal_hasContext())
            (void)Focal_Gesture_attach(band_id.id, FOCAL_GESTURE_TAP, 0, xt3_q_popup_tap, 0);
        q_popup_arrow(-1, st->top != 0);
        for (i = 0; i < xt3_q_assign_vis_count; ++i) FOCAL_KEYED(i) {
            const int focused = st->top + i == st->row;
            const int dim = !xt3_q_read.choices.choice[st->top + i].allowed;
            /* A mod's value standing on a stock one (a tone half step). */
            const int mod_value = Focalized_xppStockKey(xt3_q_read.choices.choice[st->top + i].property,
                xt3_q_read.choices.choice[st->top + i].key) != xt3_q_read.choices.choice[st->top + i].key;
            const Clay_Color ink = dim ? STOCK_Q_DIM_FOCUSED : (Clay_Color){255, 255, 255, 255}; /* white on the dark band, as its art */
            CLAY(FOCAL_ID("xt3-qp-cell"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_Q_POPUP_CELL), CLAY_SIZING_FIXED(XT3_Q_POPUP_H - 12)},
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = focused ? STOCK_Q_BLACK : XT3_Q_POPUP_BAND,
                .border = {.color = (Clay_Color){255, 255, 255, 255},
                           .width = {.left = focused ? XT3_Q_POPUP_BOX : 0, .right = focused ? XT3_Q_POPUP_BOX : 0,
                                     .top = focused ? XT3_Q_POPUP_BOX : 0, .bottom = focused ? XT3_Q_POPUP_BOX : 0}},
                /* No clip: a clip in the floating band drew the art first drawn there (the added
                 * films') from other cached glyphs (photos IMG_0689/0690); names wrap instead. */
            }) {
                /* A mod's value has at most the badge, which never stands alone: it is drawn by name. */
                if (xt3_q_list_art[i][1][0] || (xt3_q_list_art[i][0][0] && !mod_value))
                    CLAY(FOCAL_ID("xt3-qp-art"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_WIDTH),
                                              CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_HEIGHT)}},
                    }) {
                        /* The art is one colour: on the light band the stock look (white with a dark
                         * edge) is the art in white over a 1 pixel dark shadow each way (layers 0..3);
                         * the focused cell draws it dark on white alone (layer 4). */
                        for (unsigned int part = 0; part < 2u; ++part) FOCAL_KEYED(part)
                            if (xt3_q_list_art[i][part][0])
                                for (unsigned int layer = focused || dim || xt3_q_list_solid[i] ? 4u : 0u; layer < 5u; ++layer) FOCAL_KEYED(layer) {
                                    static const signed char dx[5] = {-1, 1, -1, 1, 0}, dy[5] = {-1, -1, 1, 1, 0};
                                    CLAY(FOCAL_ID("xt3-qp-art-part"), {
                                        .layout = {.sizing = {CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_WIDTH),
                                                              CLAY_SIZING_FIXED(FOCALIZED_XT3_ICON_QUICK_HEIGHT)}},
                                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                                     .offset = {(float)dx[layer], (float)dy[layer]},
                                                     .zIndex = (int16_t)(11 + (layer == 4u))},
                                    }) {
                                        CLAY_TEXT(Focal_text(xt3_q_list_art[i][part],
                                                             (unsigned int)strlen(xt3_q_list_art[i][part])),
                                                  CLAY_TEXT_CONFIG({.fontSize = FOCALIZED_XT3_ICON_QUICK_HEIGHT,
                                                                    .textColor = layer < 4u ? XT3_Q_POPUP_INK :
                                                                        dim ? ink : (Clay_Color){255, 255, 255, 255},
                                                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
                                    }
                                }
                    }
                else if (xt3_q_assign_vis[i][0])
                    /* A value without stock art (a FujiMod film simulation) is its name, wrapped inside
                     * its cell: the band does not clip, so one long line ran over its neighbors. */
                    CLAY(FOCAL_ID("xt3-qp-name"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_Q_POPUP_CELL - 10), CLAY_SIZING_FIT(0)},
                                   /* A mod's value is centered as the art of stock's values. */
                                   .childAlignment = {.x = mod_value ? CLAY_ALIGN_X_CENTER : CLAY_ALIGN_X_LEFT}},
                    }) {
                        CLAY_TEXT(Focal_text(xt3_q_assign_vis[i], (unsigned int)strlen(xt3_q_assign_vis[i])),
                                  CLAY_TEXT_CONFIG({.fontSize = 17, .textColor = ink,
                                                    .textAlignment = CLAY_TEXT_ALIGN_CENTER,
                                                    .wrapMode = CLAY_TEXT_WRAP_WORDS}));
                    }
            }
        }
        q_popup_arrow(1, st->top + xt3_q_assign_vis_count < st->count);
    }
}

void Focalized_xt3QuickStockScreen(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    unsigned int row, column;
    if (!xt3_q_block) return;
    prefetch_value_charset();
    {
        const Clay_ElementId q_id = FOCAL_ID("xt3-q");
        Clay_Dimensions viewport = Clay_GetLayoutDimensions();
        xt3_q_touch.cell_w = viewport.width / (float)XT3_Q_COLUMNS;
        xt3_q_touch.cell_h = (float)STOCK_Q_CELL_HEIGHT;
        xt3_q_touch.top_offset = (float)STOCK_Q_TITLE_HEIGHT;
        xt3_q_touch.rows = STOCK_Q_ROWS + 1u;
        FOCAL_LAYER(q_id,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = STOCK_Q_GROUND,
            .interactive = true,
        ) {
            if (Focal_hasContext()) {
                (void)Focal_Gesture_attach(q_id.id, FOCAL_GESTURE_TAP, 0,
                                           xt3_q_grid_tap, &xt3_q_touch);
                (void)Focal_Gesture_attach(q_id.id, FOCAL_GESTURE_LONG_PRESS, 0,
                                           xt3_q_grid_long_press, &xt3_q_touch);
            }
        stock_quick_title(theme);
        for (row = 0; row < STOCK_Q_ROWS; ++row) FOCAL_KEYED(row)
            CLAY(FOCAL_ID("xt3-q-row"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(STOCK_Q_CELL_HEIGHT)},
                           .layoutDirection = CLAY_LEFT_TO_RIGHT},
            }) {
                for (column = 0; column < XT3_Q_COLUMNS; ++column) FOCAL_KEYED(column)
                    stock_q_tile(row * XT3_Q_COLUMNS + column,
                                 Focalized_xt3QuickState.focus == row * XT3_Q_COLUMNS + column, 0);
            }
        stock_quick_bar(theme);
        if (Focalized_xt3QuickAssignActive()) q_values_popup();
        }
    }
}
