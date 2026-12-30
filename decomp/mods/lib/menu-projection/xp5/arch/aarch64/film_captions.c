/* Films a feature renames (FM_Projection_filmCaption) show that caption in the stock FILM SIMULATION
 * list. The rows keep their stock keys, so stock applies and stores the film, and C1 to C4 keep it. The
 * list is a copy whose records name published captions; its children stay stock's. */
#include <stdbool.h>
#include <stdint.h>

#include "fm_event.h"
#include "fm_xp5_film_captions.h"
#include "fm_menu_stock.h"
#include "fm_menu_xp5.h"
#include "fm_uilib_text.h"
#include "menu_projection_xp5_target.generated.h"

/* A body whose target does not name the FILM SIMULATION setting keeps stock's film names. */
#ifdef MENU_PROJECTION_XP5_FILM_SIMULATION_SETTING

enum {
    /* The FILM SIMULATION list is found by its setting: the menu enters a per-page copy of the node. */
    FILM_SETTING = MENU_PROJECTION_XP5_FILM_SIMULATION_SETTING,
    LIST_KIND = 3,
    MAX_ROWS = 32,
    RECORD_WORDS = FM_MENU_RECORD_BYTES / sizeof(uint32_t),
    SHORT_TEXT = 2,
    LONG_TEXT = 4,
    CAPTION_CHARS = 27,
};

/* The films a caption can rename: every film key of the stock list. */
enum { FILM_KEYS = 26, CAPTIONS = 4 };

static struct fm_menu_node shadow;
static _Alignas(16) uint32_t records[MAX_ROWS][RECORD_WORDS];
static uint16_t captions[CAPTIONS][CAPTION_CHARS];
static unsigned int first_caption;
static bool shown;

static void set_caption(uint16_t *caption, const char *text)
{
    unsigned int i = 0;
    for (; i < CAPTION_CHARS - 1 && text[i]; ++i)
        caption[i] = (unsigned char)text[i] < 0x80 ? (unsigned char)text[i] : '?';
    caption[i] = 0;
}

static bool publish(void)
{
    if (first_caption)
        return true;
    const uint16_t *text[CAPTIONS];
    for (unsigned int i = 0; i < CAPTIONS; ++i) {
        set_caption(captions[i], "-");
        text[i] = captions[i];
    }
    first_caption = FM_UilibText_publish(text, CAPTIONS);
    return first_caption != 0;
}

/* Copy the list with the renamed films' captions; false when no film is renamed. */
static bool build(const struct fm_menu_node *stock)
{
    int rows = fm_menu_row_count(stock);
    if (rows <= 0 || rows + 1 > MAX_ROWS || !stock->records || !publish())
        return false;
    unsigned int used = 0;
    shadow = *stock;
    fm_menu_copy_bytes(records, stock->records, (size_t)(rows + 1) * FM_MENU_RECORD_BYTES);
    shadow.records = (unsigned char *)records;
    for (int row = 0; row < rows && used < CAPTIONS; ++row) {
        int key = stock->children[row].key;
        const char *caption = key >= 0 && key < FILM_KEYS ? FM_Projection_filmCaption(key) : 0;
        if (!caption)
            continue;
        set_caption(captions[used], caption);
        records[row][SHORT_TEXT] = first_caption + used;
        records[row][LONG_TEXT] = first_caption + used;
        ++used;
    }
    return used != 0;
}

static struct fm_menu_node *enter(struct fm_menu_node *node, const struct fm_menu_node *active,
                                  const struct fm_menu_row *siblings)
{
    (void)active;
    (void)siblings;
    if (!node || node->kind != LIST_KIND || node->setting != FILM_SETTING)
        return node;
    shown = build(node);
    return shown ? &shadow : node;
}

static struct fm_menu_node *lookup(int index, const struct fm_menu_node *active)
{
    return shown && active == &shadow && index == shadow.index ? &shadow : 0;
}

static struct fm_menu_node *draw(int index, struct fm_menu_node *registered, const struct fm_menu_node *active)
{
    return shown && active == &shadow && index == shadow.index ? &shadow : registered;
}

static const struct fm_menu_node *list_info(int index, int setting)
{
    return shown && setting == FILM_SETTING && index == shadow.index ? &shadow : 0;
}

static const struct FM_MenuStockExtension extension = {
    .enter = enter,
    .lookup = lookup,
    .draw = draw,
    .list_info = list_info,
};

static void install(void)
{
    if (FM_Projection_filmCaption)
        (void)FM_MenuStock_extend(&extension);
}
FM_ON(FM_BootSettings, install);

#endif /* MENU_PROJECTION_XP5_FILM_SIMULATION_SETTING */
