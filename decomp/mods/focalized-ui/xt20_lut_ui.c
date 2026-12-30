/* Resident film-strip and I.Q. entry points for the X-T20 LUT picker. */
#include <string.h>

#include "xt20_lut_ui.h"
#include "focal_components.h"
#include "fm_lut_engine.h"
#include "lut_catalog.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"

unsigned char Focalized_xt20LutLevelVisible, Focalized_xt20LutNoticeVisible;

const char Focalized_xt20LutCopyHint[] =
    "No LUTs on the card. Copy .cube files to FUJIMOD/LUTS.";
const char Focalized_xt20LutChooseHint[] = "Choose a LUT on the card.";
const char Focalized_xt20LutLoadingText[] = "Reading LUTs\342\200\246";

void Focalized_xt20LutAppendText(char *out, unsigned int capacity, const char *text)
{
    unsigned int used = (unsigned int)strlen(out);
    while (*text && used + 1u < capacity) out[used++] = *text++;
    out[used] = 0;
}

static const struct lut_entry *held_entry(void)
{
    int index = lut_catalog_find(lut_engine_held());
    return index < 0 ? 0 : lut_catalog_entry((unsigned int)index);
}

int Focalized_xt20LutChoice(void)
{
    return 1;
}

int Focalized_xt20LutChoiceText(struct Focal_Text *name, struct Focal_Text *description)
{
    char text[LUT_NAME_BYTES + 8];
    const struct lut_entry *entry = held_entry();
    if (!name || !description) return 0;
    if (entry) {
        text[0] = 0;
        strcpy(text, "LUT / ");
        Focalized_xt20LutAppendText(text, sizeof text, entry->name);
        Focal_textSet(name, text);
        Focal_textSet(description, entry->description);
        return 1;
    }
    Focal_textSet(name, "LUT");
    if (lut_catalog_state() == LUT_CATALOG_LOADING) Focal_textSet(description, Focalized_xt20LutLoadingText);
    else if (!lut_catalog_count()) Focal_textSet(description, Focalized_xt20LutCopyHint);
    else Focal_textSet(description, Focalized_xt20LutChooseHint);
    return 1;
}

void Focalized_xt20LutChoicePreview(void)
{
    Focalized_xt20LutPreviewChoice();
}

int Focalized_xt20LutOpen(uint32_t key)
{
    if (key != XT20_LUT_KEY) return 0;
    if (!Focalized_xt20LutLevelVisible) Focalized_xt20LutOpenPage();
    return 1;
}

int Focalized_xt20LutLevelOpen(void)
{
    return Focalized_xt20LutLevelVisible;
}

int Focalized_xt20LutEditor(void)
{
    return Focalized_xt20LutLevelVisible && Focalized_xt20LutDrawPage();
}

void Focalized_xt20LutNoticeRequest(void)
{
    Focalized_xt20LutOpenNotice();
}

int Focalized_xt20LutNoticeScreen(void)
{
    return Focalized_xt20LutNoticeVisible && Focalized_xt20LutDrawNotice();
}

int xpp_focal_body_notice_screen(void) { return Focalized_xt20LutNoticeScreen(); }

int Focalized_xt20LutValue(const struct menu_table *child, struct Focal_Row *out)
{
    const struct lut_entry *entry = held_entry();
    char text[LUT_NAME_BYTES + 8];
    if (!child || !out || child->property != XPP_SETP_FILM_SIM || !lut_engine_active())
        return 0;
    text[0] = 0;
    if (entry) {
        Focalized_xt20LutAppendText(text, sizeof text, "LUT \302\267 ");
        Focalized_xt20LutAppendText(text, sizeof text, entry->name);
    } else {
        Focalized_xt20LutAppendText(text, sizeof text, "LUT");
    }
    FM_XppStock_setValueText(out, text);
    out->value_vector = XT20_LUT_BADGE_ID;
    return 1;
}

int Focalized_rowValueKeepsText(const struct Focal_Row *row)
{
    return row && row->value_vector == XT20_LUT_BADGE_ID;
}

int Focalized_xt20LutRowLocked(const char *label)
{
    static const char *const names[] = {
        "COLOR", "COLOR CHROME EFFECT", "COLOR CHROME FX BLUE",
        "MONOCHROMATIC COLOR", "HIGHLIGHT TONE", "SHADOW TONE",
    };
    if (!label) return 0;
    for (unsigned int i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (!strcmp(label, names[i])) return lut_engine_locks((enum lut_engine_row)i);
    return 0;
}
