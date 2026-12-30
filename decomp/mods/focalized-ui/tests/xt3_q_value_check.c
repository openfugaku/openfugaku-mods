/* Host check of MENU STYLE X100VI's Q tile values (xt3_q_content.c): a tile draws its two glyphs, else its
 * caption, and a mod's half step, which has no value art, draws its caption beside the badge in the
 * numbers' style, on the tile and in the value strip. */
#include "focal_q_menu.h"
#include "focal_xt3_quick_model.h"
#include "xt3_look.h"
#include "q_menu_view.h"
#include "xt3_film_icons.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { BADGE = 0x100900, ART = 0x100901 };

/* QUICK glyph text of the two code points. */
#define BADGE_TEXT "\xf4\x80\xa4\x80"
#define ART_TEXT "\xf4\x80\xa4\x81"

static const struct Focalized_Xt3QuickCopy copies[4] = {
    {.enumerated = 1, .badge_art = BADGE_TEXT, .value_art = ART_TEXT, .value = "+1"},
    {.enumerated = 1, .mod_value = 1, .badge_art = BADGE_TEXT, .value = "+1.5"},
    {.enumerated = 1, .badge_art = BADGE_TEXT, .value = "OFF"},
    {.enumerated = 1, .value = "AUTO"},
};

const struct Focalized_Xt3QuickCopy *Focalized_xt3QuickCopy(unsigned int slot)
{
    return slot < 4 ? &copies[slot] : 0;
}
unsigned int Focalized_xt3QuickFocus(void) { return 0; }
void Focal_textSet(struct Focal_Text *out, const char *text)
{
    snprintf(out->utf8, sizeof out->utf8, "%s", text);
}

/* The strip's choices: a stock value with its art, a mod's half step with the badge alone, and a
 * stock value whose badge is the whole art. */
enum { STOCK_KEY = 3, HALF_KEY = 12, BADGE_ONLY_KEY = 4, BADGE_ICON = 1, ART_ICON = 2 };
static struct Focalized_Xt3QuickTile tile;
static struct Focalized_XppChoice choices[3] = {
    {.key = STOCK_KEY, .allowed = 1}, {.key = HALF_KEY, .allowed = 1}, {.key = BADGE_ONLY_KEY, .allowed = 1}};

const struct Focalized_Xt3QuickTile *Focalized_xt3QuickChoices(unsigned int slot)
{
    (void)slot;
    tile.choices.property = 1, tile.choices.choice = choices, tile.choices.count = 3;
    tile.choice_icon[0][0] = BADGE_ICON, tile.choice_icon[0][1] = ART_ICON;
    tile.choice_icon[1][0] = BADGE_ICON;
    tile.choice_icon[2][0] = BADGE_ICON;
    return &tile;
}
unsigned int Focalized_xppStockKey(unsigned int property, unsigned int key)
{
    (void)property;
    return key == HALF_KEY ? STOCK_KEY : key;
}
int Focalized_xt3MenuChoiceText(const struct Focalized_XppChoice *choice, char *out, unsigned int capacity)
{
    snprintf(out, capacity, "%s", choice->key == HALF_KEY ? "+1.5" : "+1");
    return 1;
}
int Focalized_xt3QuickChoiceText(const struct Focalized_Xt3QuickTile *read, unsigned int index, char *out,
                                 unsigned int capacity)
{
    return Focalized_xt3MenuChoiceText(&read->choices.choice[index], out, capacity);
}
const struct menu_table *Focal_xt3QuickMovieList(void) { return 0; }
int Focalized_xt3IconGlyph(unsigned int id, enum Focalized_Xt3IconStyle style, char out[5])
{
    (void)style;
    snprintf(out, 5, "%s", id == BADGE_ICON ? BADGE_TEXT : ART_TEXT);
    return id != 0;
}
unsigned int Focalized_xt3QuickGeneration(void) { return 1; }
void Focalized_QViewReset(void) {}
void Focalized_QViewSample(const struct Focalized_QContent *content, enum Focalized_QStripMode mode)
{
    (void)content, (void)mode;
}
void *FM_FocalHost_allocate(unsigned int bytes)
{
    static _Alignas(16) unsigned char pool[1u << 16];
    return bytes <= sizeof pool ? pool : 0;
}

int main(void)
{
    static struct Focalized_QContent content;
    Focalized_qRead(&content);
    CHECK(content.tiles[0][0].kind == FOCALIZED_Q_VALUE_GLYPH && content.tiles[0][0].id == BADGE);
    CHECK(content.tiles[0][1].kind == FOCALIZED_Q_VALUE_GLYPH && content.tiles[0][1].id == ART);
    CHECK(content.tiles[1][0].kind == FOCALIZED_Q_VALUE_GLYPH && content.tiles[1][0].id == BADGE);
    CHECK(content.tiles[1][1].kind == FOCALIZED_Q_VALUE_TEXT && !strcmp(content.tiles[1][1].text.utf8, "+1.5"));
    CHECK(content.tiles[1][1].ink == 32 && content.tiles[1][1].height == 47 && content.tiles[1][1].room == 86);
    /* A badge that is the whole art keeps the tile to itself. */
    CHECK(content.tiles[2][0].kind == FOCALIZED_Q_VALUE_GLYPH && !content.tiles[2][1].kind);
    CHECK(content.tiles[3][0].kind == FOCALIZED_Q_VALUE_TEXT && !strcmp(content.tiles[3][0].text.utf8, "AUTO"));
    CHECK(!content.tiles[3][0].ink);

    struct Focalized_QValues values;
    struct Focalized_QArtwork art[2];
    CHECK(Focalized_xt3QContentOpen());
    Focalized_QValues(1, &values);
    CHECK(values.count == 3);
    Focalized_qValueArtwork(values.setting, STOCK_KEY, art);
    CHECK(art[0].id == BADGE && art[1].kind == FOCALIZED_Q_VALUE_GLYPH && art[1].id == ART);
    Focalized_qValueArtwork(values.setting, HALF_KEY, art);
    CHECK(art[0].kind == FOCALIZED_Q_VALUE_GLYPH && art[0].id == BADGE);
    CHECK(art[1].kind == FOCALIZED_Q_VALUE_TEXT && !strcmp(art[1].text.utf8, "+1.5") && art[1].ink == 32);
    Focalized_qValueArtwork(values.setting, BADGE_ONLY_KEY, art);
    CHECK(art[0].id == BADGE && !art[1].kind);
    puts("focalized-ui xt3 Q value check: ok");
    return 0;
}
