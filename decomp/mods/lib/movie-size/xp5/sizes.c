/* The declared movie sizes: their menu rows, words, artwork and frame rates
 * (NOTES.md). */
#include <stdint.h>

#include "api.h"
#include "fm_art_substitutes.h"
#include "fm_event.h"
#include "fm_text_substitutes.h"
#include "../include/fm_movie_size.h"
#include "ids.h"

#define ALL_RATES 0x3f
#define RECORD 96                       /* bytes of one menu record */
#define STOCK_ROWS 9
#define MAX_ROWS (STOCK_ROWS + 2)       /* 3.1K and 3K are new, FHD moves */
#define END 0x7ffffffeull               /* terminates a children table */

/* What this camera can produce: the row's UI value, the rates it records and
 * the stock ids its records name. */
static const struct producible {
    uint16_t width, height;
    uint8_t ui, rates;
    uint32_t title, name, value_icon, list_icon, quick_icon, badge, small_badge;
} producible[] = {
    {3120, 2080, UI_31K, FM_MOVIE_RATES_TO_29_97, MSG_31K_TITLE, MSG_31K_NAME, ICO_31K_VALUE,
     ICO_31K_LIST, ICO_31K_QUICK, ICO_62K_BADGE, ICO_62K_SMALL_BADGE},
    {3072, 2048, UI_3K, FM_MOVIE_RATES_TO_29_97 | FM_MOVIE_RATE_50, MSG_3K_TITLE, MSG_3K_NAME,
     ICO_3K_VALUE, ICO_3K_LIST, ICO_3K_QUICK, ICO_FHD_BADGE, ICO_FHD_SMALL_BADGE},
    {2016, 1344, UI_FHD, ALL_RATES, MSG_FHD_TITLE, MSG_FHD_NAME, 0, ICO_FHD_LIST, ICO_FHD_QUICK,
     ICO_FHD_BADGE, ICO_FHD_SMALL_BADGE},
};
#define PRODUCIBLE (sizeof producible / sizeof *producible)

/* The declared sizes, by producible index, and the order they were added. */
static const struct FM_MovieSize *declarations[PRODUCIBLE];
static uint8_t order[PRODUCIBLE];
static uint32_t declared_count;
FM_EVENT_DEFINE(FM_MovieSizesAsked);

static void add(const struct FM_MovieSize *size)
{
    for (uint32_t i = 0; size && i < PRODUCIBLE; ++i) {
        if (producible[i].width != size->width || producible[i].height != size->height ||
            declarations[i])
            continue;
        declarations[i] = size;
        order[declared_count++] = (uint8_t)i;
    }
}

static const struct FM_MovieSize *declared(const struct producible *size)
{
    return size ? declarations[size - producible] : 0;
}

static const struct producible *selected(void)
{
    uint32_t width = FM_MovieSize_selectedWidth();

    for (uint32_t i = 0; width && i < PRODUCIBLE; ++i)
        if (producible[i].width == width)
            return &producible[i];
    return 0;
}

/* ---- frame rates (hooks.S) ---- */

static uint32_t rates(uint32_t ui)
{
    for (uint32_t i = 0; i < PRODUCIBLE; ++i) {
        const struct FM_MovieSize *size = declared(&producible[i]);
        if (size && producible[i].ui == ui)
            return producible[i].rates & size->rates;
    }
    return ALL_RATES;
}

/* Nonzero when MOVIE MODE `ui` offers the FPS setting value `fps`
 * (0..5: 23.98, 24, 25, 29.97, 50, 59.94). */
uint32_t FM_MovieSizeXp5_offers(uint32_t ui, uint32_t fps)
{
    return fps > 5 || (rates(ui) >> fps & 1);
}

/* The FPS value to set in MOVIE MODE `ui` when `fps` is asked: fps itself
 * when offered, else 29.97p, else the fastest offered. */
uint32_t FM_MovieSizeXp5_rate(uint32_t ui, uint32_t fps)
{
    uint32_t mask = rates(ui);

    if (FM_MovieSizeXp5_offers(ui, fps) || !mask)
        return fps;
    if (mask & FM_MOVIE_RATE_29_97)
        return 3;
    return 31u - (uint32_t)__builtin_clz(mask);
}

/* ---- words and artwork ---- */

static void words(const struct FM_StockTextAsked *ask)
{
    if (ask->line)
        return;
    for (uint32_t i = 0; i < PRODUCIBLE; ++i) {
        const struct FM_MovieSize *size = declared(&producible[i]);
        if (!size)
            continue;
        if (ask->id == producible[i].title && size->title)
            *ask->text = size->title;
        else if (ask->id == producible[i].name && size->name)
            *ask->text = size->name;
    }
}
FM_ON(FM_StockTextAsked, words);

static void give(const struct FM_StockArtAsked *ask, const void *art)
{
    if (art)
        *ask->art = art;
}

static void artwork(const struct FM_StockArtAsked *ask)
{
    for (uint32_t i = 0; i < PRODUCIBLE; ++i) {
        const struct producible *row = &producible[i];
        const struct FM_MovieSize *size = declared(row);
        if (!size)
            continue;
        if (ask->id == row->list_icon)
            give(ask, size->list_icon);
        else if (ask->id == row->quick_icon)
            give(ask, size->quick_icon);
        else if (row->value_icon && ask->id == row->value_icon)
            give(ask, size->value_icon);
    }
    /* A live view badge id belongs to a slot; the size set now owns it. */
    const struct producible *now = selected();
    const struct FM_MovieSize *size = declared(now);
    if (size && ask->id == now->badge)
        give(ask, size->badge);
    else if (size && ask->id == now->small_badge)
        give(ask, size->small_badge);
}
FM_ON(FM_StockArtAsked, artwork);

/* ---- the MOVIE MODE list ---- */

/* The three movie-pixel MenuNodes: {children, records}. */
extern uint64_t xm5_qmenu_movie_pixel_links[2], xm5_menu_movie_pixel_links_a[2],
    xm5_menu_movie_pixel_links_b[2];

/* Stock's row values, the order every movie-pixel list has. */
static const uint8_t stock_order[STOCK_ROWS] = {6, 0, 13, 1, 2, 4, 11, UI_FHD, 12};

/* {value, 0} pairs and the menu and Q menu records, each with a terminator. */
static struct {
    uint64_t children[(MAX_ROWS + 1) * 2];
    uint8_t menu[(MAX_ROWS + 1) * RECORD];
    uint8_t quick[(MAX_ROWS + 1) * RECORD];
} list __attribute__((aligned(16)));

static uint64_t field(const uint8_t *record, uint32_t offset)
{
    return *(const uint64_t *)(record + offset);
}

static void set(uint8_t *record, uint32_t offset, uint64_t value)
{
    *(uint64_t *)(record + offset) = value;
}

/* Byte loops: this runs once at start-up and the records are 96 bytes. */
static void copy(uint8_t *to, const uint8_t *from)
{
    for (uint32_t i = 0; i < RECORD; ++i)
        to[i] = from[i];
}

static uint32_t stock_index(uint32_t ui)
{
    for (uint32_t i = 0; i < STOCK_ROWS; ++i)
        if (stock_order[i] == ui)
            return i;
    return STOCK_ROWS;
}

/* One row of a declared size. FHD 3:2 and 3K start from stock's FHD 17:9
 * record, 3.1K from an empty one. */
static void write_row(uint8_t *menu, uint8_t *quick, const struct producible *row,
                      const uint8_t *fhd_menu, const uint8_t *fhd_quick)
{
    if (row->ui == UI_31K) {
        for (uint32_t i = 0; i < RECORD; ++i)
            menu[i] = quick[i] = 0;
        set(menu, 0x00, 0x8db);
        set(quick, 0x00, 0xbf7);
    } else {
        copy(menu, fhd_menu);
        copy(quick, fhd_quick);
    }
    if (row->value_icon)
        set(menu, 0x08, row->value_icon);
    set(menu, 0x10, row->list_icon);
    set(menu, 0x18, row->title);
    set(quick, 0x10, row->name);
    set(quick, 0x20, row->quick_icon);
}

/* Build the list from stock's, with the declared sizes behind 6.2K in the
 * order they were added. Anything that is not stock's leaves stock's list. */
static void build(void)
{
    uint64_t *const links[] = {xm5_qmenu_movie_pixel_links, xm5_menu_movie_pixel_links_a,
                               xm5_menu_movie_pixel_links_b};

    if (!declared_count)
        return;
    for (uint32_t node = 0; node < 3; ++node) {
        const uint64_t *children = (const uint64_t *)links[node][0];
        if (!children || children == list.children)
            return;
        for (uint32_t i = 0; i < STOCK_ROWS; ++i)
            if (children[2 * i] != stock_order[i])
                return;
        if (children[2 * STOCK_ROWS] != END)
            return;
    }
    /* Both menu nodes have their own copy of the same records. */
    const uint8_t *menu = (const uint8_t *)links[1][1];
    const uint8_t *quick = (const uint8_t *)links[0][1];
    const uint8_t *fhd_menu = menu + RECORD * stock_index(UI_FHD);
    const uint8_t *fhd_quick = quick + RECORD * stock_index(UI_FHD);
    if (field(fhd_menu, 0x10) != STOCK_FHD_LIST_ICO ||
        field(fhd_menu, 0x18) != STOCK_FHD_TITLE_MSG || field(fhd_quick, 0x10) != STOCK_FHD_NAME_MSG ||
        field(fhd_quick, 0x20) != STOCK_FHD_QUICK_ICO)
        return;

    uint32_t count = 0, moved_fhd = 0;
    for (uint32_t n = 0; n < declared_count; ++n)
        moved_fhd |= producible[order[n]].ui == UI_FHD;
    for (uint32_t i = 0; i < STOCK_ROWS; ++i) {
        uint32_t ui = stock_order[i];
        if (ui == UI_FHD && moved_fhd)
            continue;
        list.children[2 * count] = ui;
        copy(list.menu + RECORD * count, menu + RECORD * i);
        copy(list.quick + RECORD * count, quick + RECORD * i);
        ++count;
        if (i)                          /* stock's first row is 6.2K */
            continue;
        for (uint32_t n = 0; n < declared_count; ++n, ++count) {
            const struct producible *row = &producible[order[n]];
            list.children[2 * count] = row->ui;
            write_row(list.menu + RECORD * count, list.quick + RECORD * count, row,
                      fhd_menu, fhd_quick);
        }
    }
    list.children[2 * count] = END;
    for (uint32_t i = 0; i < RECORD; ++i)
        list.menu[RECORD * count + i] = list.quick[RECORD * count + i] = 0xff;

    for (uint32_t node = 0; node < 3; ++node) {
        __atomic_store_n(&links[node][1], (uint64_t)(node ? list.menu : list.quick),
                         __ATOMIC_RELEASE);
        __atomic_store_n(&links[node][0], (uint64_t)list.children, __ATOMIC_RELEASE);
    }
}
/* Once at start-up: collect the declared sizes and build their rows. */
void FM_MovieSizeXp5_start(void)
{
    FM_MovieSizesAsked_emit(&(struct FM_MovieSizesAsked){add});
    build();
}
FM_ON(FM_BootSettings, FM_MovieSizeXp5_start);
