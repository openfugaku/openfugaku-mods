/* Compact shooting values use artwork, never a film's full caption. The
 * picker records also serve the shooting renderer, but their generated text
 * roles contain full names. Resolve artwork at draw time so a card reload or
 * positioned card film cannot leave a stale resource behind. */
#include "api.h"
#include "x70mod.h"
#include "film_sims.h"
#include "fm_stock_display.h"
#include "fm_stock_display_packet.h"
#include "native_state_target.h"
#include "ui/core/ui_core_frame_state.h"

/* The stock digital focal length icon occupies (70,7) 36x36 at the top left of
 * the standard shooting display; the film icon sits immediately left of it.
 * Per-body ids and the icon position come from film_gen.h (generate.py), so a
 * body that renumbers its sprite resources keeps the admission working. */
#define FILM_ICON_X FILM_INDICATOR_ICON_X
#define FILM_ICON_Y FILM_INDICATOR_ICON_Y
static const unsigned int film_indicator_anchor_ids[FILM_INDICATOR_ANCHOR_COUNT] = FILM_INDICATOR_ANCHOR_IDS;
static const unsigned int film_indicator_film_ids[FILM_INDICATOR_FILM_COUNT] = FILM_INDICATOR_FILM_IDS;

/* The selected body's stock canvas packet (fm_stock_display_packet.h). Typed
 * bodies keep a leading type word and put the resource id at +4; untyped
 * bodies (X100T, X30) put the id at +0 and shift every later field 4 bytes
 * lower. The indicator reads and rewrites only id, style, position, size and
 * (typed) alignment. */
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
struct film_canvas_packet {
    unsigned short type, unknown_02;
    unsigned int id;
    int value, style;
    short x, y;
    unsigned short unknown_14, unknown_16, width, height;
    short unknown_1c, unknown_1e;
    int horizontal_alignment, vertical_alignment;
    unsigned char tail[FM_STOCK_DISPLAY_PACKET_BYTES - 0x28];
};
#define FILM_PACKET_TYPE(p) ((p)->type)
#else
struct film_canvas_packet {
    unsigned int id, style, value;
    short x, y;
    unsigned short first, second, width, height, wrap, reserved_1a;
    unsigned char tail[FM_STOCK_DISPLAY_PACKET_BYTES - 0x18];
};
#define FILM_PACKET_TYPE(p) 0
#endif

/* All text roles for this row, across the native shooting/Fn/Q/custom
 * records. Bitmap roles already draw correctly. Descriptions belong to the
 * picker, whose active menu guard below excludes it. */

/* The native menu cursor's active word. The stock tree_cursor above pins it
 * at the X70's offset (0x1368); lib/menu reads it at this body's offset
 * (x70_menu_abi.h: 0x1364 on the X-T10). */
extern int x70_menu_cursor_active(void) __attribute__((weak));
static int cursor_active(void)
{
    return x70_menu_cursor_active ? x70_menu_cursor_active() : *(const volatile int *)&menu_cursor.active_1368;
}

static int film_caption_resource(unsigned int row, unsigned int resource)
{
    unsigned int menu, word;
    if (!resource || resource >= 0xff000000u) return 0;
    for (menu = 0; menu < FILM_MENU_COUNT; ++menu)
        for (word = 0; word < FILM_RECORD_WORDS; ++word)
            if (film_record_tables[menu][FILM_RECORD_WORDS * row + word] == resource) return 1;
    return 0;
}

static int indicator_id_matches(const unsigned int *ids, unsigned int count, unsigned int id)
{
    unsigned int i;
    for (i = 0; i < count; ++i)
        if (ids[i] == id) return 1;
    return 0;
}

/* The icon copy lives in this helper's frame only while the icon draws:
 * every other packet leaves no copy of ours on UILIB's stack below it. */
static void __attribute__((noinline)) film_indicator_icon(const struct film_canvas_packet *original,
                                                          unsigned int icon, const struct FM_StockDisplayChain *next)
{
    struct film_canvas_packet packet = *original;
    packet.id = icon;
    packet.style = 5;
    packet.x = FILM_ICON_X;
    packet.y = FILM_ICON_Y;
    packet.width = packet.height = 36;
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
    packet.horizontal_alignment = packet.vertical_alignment = 0;
#endif
    FM_StockDisplay_next(&packet, next);
}

#ifdef FILM_INFO_PLATE_ID
/* The plate exists only in the typed (X70) packet layout. */
typedef char film_info_plate_layout[FM_STOCK_DISPLAY_PACKET_TYPE_WORD && FM_STOCK_DISPLAY_PACKET_BYTES >= 0x44 ? 1 : -1];
static const unsigned int film_info_value_ids[FILM_INFO_VALUE_COUNT] = FILM_INFO_VALUE_IDS;

/* The information screen's FILM plate: stock has a value sprite only for its
 * own films, so the selected film's icon is drawn in the value's place for
 * every film, centered in the value's box at the icon's height. */
static void __attribute__((noinline)) film_info_icon(const struct film_canvas_packet *plate,
                                                     unsigned int icon, const struct FM_StockDisplayChain *next)
{
    struct film_canvas_packet packet = *plate;
    packet.id = icon;
    packet.style = 5;
    packet.width = packet.height = FILM_INFO_VALUE_HEIGHT;
    packet.x = plate->x + FILM_INFO_VALUE_DX + (FILM_INFO_VALUE_WIDTH - FILM_INFO_VALUE_HEIGHT) / 2;
    packet.y = plate->y + FILM_INFO_VALUE_DY;
    packet.horizontal_alignment = packet.vertical_alignment = 0;
    /* The plate frame draws with attribute 0x10 and no ink; the value
     * sprites with attribute 0xf (+0x3c) and their gray ink (+0x40). */
    packet.tail[0x3c - 0x28] = FILM_INFO_VALUE_ATTRIBUTE;
    packet.tail[0x40 - 0x28] = FILM_INFO_VALUE_INK & 0xff;
    packet.tail[0x41 - 0x28] = FILM_INFO_VALUE_INK >> 8 & 0xff;
    packet.tail[0x42 - 0x28] = FILM_INFO_VALUE_INK >> 16 & 0xff;
    packet.tail[0x43 - 0x28] = FILM_INFO_VALUE_INK >> 24 & 0xff;
    FM_StockDisplay_next(&packet, next);
}

/* 1 when the packet belongs to the FILM plate and has been handled. */
static int film_info_packet(const struct film_canvas_packet *original, const struct FM_StockDisplayChain *next)
{
    int plate = original->id == FILM_INFO_PLATE_ID && original->style == 6;
    if (!plate && !indicator_id_matches(film_info_value_ids, FILM_INFO_VALUE_COUNT, original->id)) return 0;
    int index = film_catalog_index(*(const volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS);
    unsigned int icon = index < 0 ? 0 : film_catalog_icon((unsigned int)index);
    if (!icon) return 0;
    if (plate) {
        FM_StockDisplay_next((void *)original, next);
        film_info_icon(original, icon, next);
    }
    return 1;
}
#endif

void film_indicator_packet(void *data, const struct FM_StockDisplayChain *next)
{
    const struct film_canvas_packet *original = data;
    int index;
    unsigned int icon;
    if (*(const volatile unsigned int *)FUJIMOD_NATIVE_MODE_ADDRESS != FUJIMOD_NATIVE_REC_MODE ||
        cursor_active() || FILM_PACKET_TYPE(original) ||
        (original->style != 5 && original->style != 6)) {
        FM_StockDisplay_next(data, next);
        return;
    }
#ifdef FILM_INFO_PLATE_ID
    if (film_info_packet(original, next)) return;
#endif
    /* The standard REC photometry publication is present even for AUTO
     * white balance / PROVIA, which have no small status sprite. Follow the
     * same stock OSD admission as raw-view's indicator, rather than drawing
     * from a timer or changing the film setting to enter a stock branch.
     * Native anchors: state_sprites_01a4d1d8 / state_sprites_01a4f770. */
    int anchor = indicator_id_matches(film_indicator_anchor_ids, FILM_INDICATOR_ANCHOR_COUNT, original->id) &&
        ((original->x == 139 && original->y == 455) ||
         (original->x == 118 && original->y == 439));
    int sprite = indicator_id_matches(film_indicator_film_ids, FILM_INDICATOR_FILM_COUNT, original->id);
    if (!anchor && !sprite &&
        (original->id < FILM_RESOURCE_FIRST || original->id >= 0xff000000u)) {
        FM_StockDisplay_next(data, next);
        return;
    }
    unsigned int selected = *(const volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS;
    index = film_catalog_index(selected);
    if (index < 0 || !(icon = film_catalog_icon((unsigned int)index))) {
        FM_StockDisplay_next(data, next);
        return;
    }
    if (!anchor) {
        /* Withdraw the full-name packet and the stock film sprite; the
         * status anchor publishes the one icon at the top left. */
        if (!sprite && !film_caption_resource((unsigned int)index, original->id))
            FM_StockDisplay_next(data, next);
        return;
    }
    FM_StockDisplay_next(data, next);
    film_indicator_icon(original, icon, next);
}
/* Before highlight-meter (200), which renames the status anchor 0xff000051 under HIGHLIGHT photometry
 * (audit R17): at 220 the film icon was lost there, and HUD LAYOUT had nothing to move. */
FM_STOCK_DISPLAY_FILTER(150, film_indicator_packet);
