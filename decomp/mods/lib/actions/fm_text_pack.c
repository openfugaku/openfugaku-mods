/* Translated declared text from the language pack (include/fm_text_pack.h).
 * A build without a pack compiles nothing here and keeps the English
 * defaults of fm_mod_action.c and lib/menu-tree; until the sd-boot-v2-runtime locales
 * extension hands the pack over, every text is English too. */
#include "fm_action_declarations.h"

#ifdef FM_TEXT_PACK
#include "fm_action_declare.h"
#include "fm_menu_events.h"
#include "fm_text_pack.h"

/* The menu table follows the three action tables (FM_TextField). */
#define FM_TEXT_MENU 3u
/* A locale's text starts with the offset of its runtime text table and a
 * reserved half-word; the slot tables follow. */
#define FM_TEXT_SLOTS 2u

static const struct FM_TextPack *FM_textPack;

void FM_Text_setPack(const struct FM_TextPack *pack)
{
    FM_textPack = pack;
    FM_MenuChanged_emit();
}

/* Entry `slot` of the tables of the camera's language, or null for the
 * declared English. The pack was built with this image, so it has every slot
 * the build asks for. */
static const unsigned char *FM_Text_locale(void)
{
    const struct FM_TextPack *pack = FM_textPack;
    const unsigned int language = FM_Text_language() - 1u;
    uint32_t locale;
    if (!pack || language >= pack->languages || !(locale = ((const uint32_t *)(pack + 1))[language]))
        return 0;
    return (const unsigned char *)pack + locale;
}

static const char *FM_Text_find(unsigned int slot, const unsigned char **shown)
{
    uint16_t offset;
    if (!(*shown = FM_Text_locale()))
        return 0;
    offset = ((const uint16_t *)*shown)[FM_TEXT_SLOTS + slot];
    return offset ? (const char *)*shown + offset : 0;
}

/* The runtime text table: a count, then (English, translation) offset pairs
 * sorted by the English bytes, unsigned. */
const char *FM_Text_runtime(const char *english)
{
    const unsigned char *shown = english ? FM_Text_locale() : 0;
    const uint16_t *table;
    unsigned int low = 0, high;
    if (!shown || !((const uint16_t *)shown)[0])
        return english;
    table = (const uint16_t *)(shown + ((const uint16_t *)shown)[0]);
    high = table[0];
    while (low < high) {
        const unsigned int middle = (low + high) / 2u;
        const unsigned char *a = (const unsigned char *)english;
        const unsigned char *b = shown + table[1u + 2u * middle];
        while (*a && *a == *b) {
            ++a;
            ++b;
        }
        if (*a == *b)
            return (const char *)shown + table[2u + 2u * middle];
        if (*a < *b)
            high = middle;
        else
            low = middle + 1u;
    }
    return english;
}

const char *FM_Text_translated(enum FM_TextField field, unsigned int index)
{
    const unsigned char *shown;
    return FM_Text_find(field * FM_modActionCount + index, &shown);
}

const char *FM_Text_choice(unsigned int declared, unsigned int choice)
{
    const unsigned char *shown;
    const uint16_t *list = (const uint16_t *)FM_Text_find(FM_TEXT_CHOICES * FM_modActionCount + declared, &shown);
    return list && choice < list[0] && list[1u + choice] ? (const char *)shown + list[1u + choice] : 0;
}

/* lib/menu-tree's declared node labels (fm_mod_menu.h). */
const char *FM_ModMenu_label(unsigned int index)
{
    const unsigned char *shown;
    return FM_Text_find(FM_TEXT_MENU * FM_modActionCount + index, &shown);
}
#endif
