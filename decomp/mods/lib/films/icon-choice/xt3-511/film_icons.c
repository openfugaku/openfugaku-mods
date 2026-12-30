/* FILM ICONS on the X-T3 5.11: STOCK / TILES / FRAMES, chosen on the FUJIMOD > FILM ICONS row
 * (menu_row.c) or by the "film_icons" section of FUJIMOD/SETTINGS.JSN
 * ({"pack": "stock" | "tiles" | "frames"}), applied when the section loads.
 *
 * A pack is 63 data pointers. The icon getters read the 12-byte record of an id on every call,
 * so storing the pointer word (+8) of each film icon's record changes what stock draws, with no
 * hook, no heap and no redraw call. Stock ids live in icon_table; the added films' in
 * xpp_icon_table (lib/xpp-icons). The first selection saves every record's own pointer, which
 * is what STOCK restores. The blobs (lib/films/xt3-packs) are static and never move. */
#include "x70_json.h"
#include "x70_settings.h"
#include "xpp_icons.h"
#include "xpp_settings.h"
#include "film_xt3_icons.h"
#include "film_xt3_packs.h"
#include <string.h>

extern struct xpp_icon_record icon_table[];
#define STOCK_LAST 0xcdc   /* ids below read icon_table, the rest xpp_icon_table */

/* The added films' ids: picker, Q and badge icon of each, in FILM_XT3_ICONS order. */
#define ADDED_IDS(slug) {XPP_ICON_WORD(film_xt3_##slug##_picker_icon), XPP_ICON_WORD(film_xt3_##slug##_q_icon), \
                         XPP_ICON_WORD(film_xt3_##slug##_badge_icon)},
static const unsigned int added_ids[FILM_XT3_PACK_FILMS - FILM_XT3_PACK_FIRST_ADDED][FILM_XT3_STYLES]
    FILM_XT3_PACKS_DATA_SECTION = {FILM_XT3_ICONS(ADDED_IDS)};

/* The records' own words before the first selection: what STOCK restores. */
static const void *stock_data[FILM_XT3_PACK_FILMS][FILM_XT3_STYLES];
static unsigned char saved;
static char settings_buffer[32];
/* The drawn pack, which is also the row's value (menu_row.c). */
X70_SHARED volatile int film_icon_pack;

static const void **data_word(unsigned int id)
{
    unsigned int n = id & 0xffffff;
    return &(n < STOCK_LAST ? icon_table + n : (struct xpp_icon_record *)xpp_icon_table + (n - STOCK_LAST))->data;
}

/* pack 0: STOCK; 1 + FILM_XT3_PACK_TILES / _FRAMES. Only the 63 data words are written. */
void film_xt3_icon_pack_select(unsigned int pack)
{
    unsigned int film, style;
    for (film = 0; film < FILM_XT3_PACK_FILMS; film++)
        for (style = 0; style < FILM_XT3_STYLES; style++) {
            const void **word = data_word(film < FILM_XT3_PACK_FIRST_ADDED ? film_xt3_pack_stock_ids[film][style]
                                                                           : added_ids[film - FILM_XT3_PACK_FIRST_ADDED][style]);
            if (!saved) stock_data[film][style] = *word;
            *word = pack ? film_xt3_pack_blobs[pack - 1][film][style] : stock_data[film][style];
        }
    saved = 1;
    film_icon_pack = (int)pack;
}

/* {"pack": "stock" | "tiles" | "frames"}: the section the X70's FILM ICONS row saves too
 * (settings/schemas/film_icons.schema.json). A hand decoder: the generated codec costs the mod
 * region about 750 bytes more than this does, and the section is one string. A refused value
 * changes nothing. */
static const char *const pack_names[] = {"stock", "tiles", "frames"};

static int decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    char name[8];
    unsigned int pack;
    if (x70_json_parse(&json, text, length, tokens, 3)) return -22;
    if (x70_json_string(&json, x70_json_find(&json, 0, "pack"), name, sizeof name) < 0) return -22;
    for (pack = 0; pack <= FILM_XT3_PACKS; pack++)
        if (!strcmp(name, pack_names[pack])) {
            film_xt3_icon_pack_select(pack);
            return 1;
        }
    return -22;
}

static int encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"pack\":\"");
    x70_json_text(writer, pack_names[film_icon_pack >= 0 && film_icon_pack <= FILM_XT3_PACKS ? film_icon_pack : 0]);
    x70_json_text(writer, "\"}");
    return writer->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file film_icons_settings =
    X70_SETTINGS_SECTION("film_icons", decode, encode, settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(film_icons_settings);
