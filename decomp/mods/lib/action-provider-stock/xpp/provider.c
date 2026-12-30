#include "fm_xpp_menu_rows.h"
#include "focal_list_page.h"
#include <string.h>

static FM_MenuId opened = FM_MENU_NONE;
static unsigned int current;
static bool choosing;

static int row_choices(FM_MenuId id, unsigned int *selected)
{
    const struct menu_table *table;
    unsigned int raw, tab, row;
    if (FM_XppMenu_sectionRowOf(id, 0, &table, &raw))
        return FM_XppMenu_sectionChoices(table, raw, selected);
    return FM_XppMenu_rowOf(id, &tab, &row) &&
        (selected ? FM_XppMenu_openChoices(tab, row, selected) : FM_XppMenu_hasChoices(tab, row));
}

void FM_XppAction_enter(FM_MenuId id)
{
    if (!row_choices(id, 0)) return;
    choosing = row_choices(id, &current) != 0;
    opened = choosing ? id : FM_MENU_NONE;
}

void FM_XppAction_leave(FM_MenuId id)
{
    if (id == opened) choosing = false;
    /* The dismissed picker still reads its options during its exit motion. */
    if (id == FM_MENU_NONE) {
        choosing = false;
        opened = FM_MENU_NONE;
    }
    FM_XppMenu_leaveChoices();
}

static bool enabled(void *self, FM_ActionId id)
{
    if (FM_Id_number(id) == FM_ID_STOCK_MENU_LAST) {
        struct Focal_Row row;
        return FM_XppMenu_readMirrorRow(id, &row) && !row.disabled;
    }
    const struct menu_table *table;
    unsigned int raw, tab, index;
    if (FM_XppMenu_sectionRowOf(id, 0, &table, &raw)) {
        const unsigned int state = FM_XppMenu_sectionRowState(table, raw);
        return state != FM_XppMenu_HIDDEN && state != FM_XppMenu_DISABLED;
    }
    return FM_XppMenu_rowOf(id, &tab, &index) && FM_XppMenu_rowEnabled(tab, index);
}

static enum FM_Result action(void *self, FM_ActionId id, struct FM_Action *out)
{
    if (FM_Id_number(id) == FM_ID_STOCK_MENU_LAST) {
        *out = (struct FM_Action){.kind = FM_ActionKind_COMMAND,
            .enabled = enabled(self, id), .busy = FM_XppMenu_busy()};
        return FM_Result_DONE;
    }
    const struct menu_table *table;
    unsigned int raw;
    if (!FM_XppMenu_sectionLocation(id, &table, &raw)) return FM_Result_REJECTED;
    const int choices = row_choices(id, 0);
    /* A scale's steps are numbered: its action is a range, drawn on the
     * shared slider rather than as a list of named options. */
    const int range = choices && id == opened && FM_XppMenu_choiceIsRange();
    *out = (struct FM_Action){
        .kind = range ? FM_ActionKind_RANGE :
            choices ? FM_ActionKind_CHOICE : FM_ActionKind_COMMAND,
        .enabled = enabled(self, id),
        .busy = FM_XppMenu_busy(),
        .count = !choices ? 0 : id == opened ? (int)FM_XppMenu_choiceCount() : 1,
        .current = choices && id == opened ?
            FM_XppMenu_choiceKey(current) : FM_ACTION_NONE,
    };
    return FM_Result_DONE;
}

/* A scale lists its values from the highest down; the slider shows the
 * highest at the top, so its steps count up from the lowest value. */
static unsigned int choice_place(unsigned int index)
{
    if (!FM_XppMenu_choiceIsRange()) return index;
    const unsigned int count = FM_XppMenu_choiceCount();
    return count && index < count ? count - 1u - index : index;
}

static enum FM_Result option(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{
    struct Focal_Row row;
    if (id != opened || index < 0 ||
        !FM_XppMenu_choiceRow(choice_place((unsigned int)index), &row))
        return FM_Result_REJECTED;
    *out = (struct FM_ActionOption){
        .key = FM_XppMenu_choiceKey(choice_place((unsigned int)index)),
        .allowed = !row.disabled,
    };
    /* A stock caption can have a line break for the stock popup.
     * The shared list lays out one line per choice. */
    char *caption = out->caption.utf8;
    const char *text = row.label.utf8;
    while (*text == '\n' || *text == '\r') ++text;
    for (; *text && caption < out->caption.utf8 + sizeof out->caption.utf8 - 1; ++text)
        *caption++ = (*text == '\n' || *text == '\r') ? ' ' : *text;
    *caption = 0;
    if (row.icon_vector)
        out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, row.icon_vector};
    else if (row.icon_glyph)
        out->artwork = (struct FM_Icon){FM_IconKind_GLYPH, row.icon_glyph};
    return FM_Result_DONE;
}

static enum FM_Result preview(void *self, FM_ActionId id, uint32_t key)
{
    /* A list stock previews shows its focused option through the body's own
     * preview transaction: the value staged on every move, put back for
     * FM_ACTION_NONE. */
    if (!choosing || id != opened) return FM_Result_REJECTED;
    return FM_XppMenu_choicePreview(key) ? FM_Result_DONE : FM_Result_REJECTED;
}

static enum FM_Result apply(void *self, FM_ActionId id, uint32_t key)
{
    unsigned int page, visible;
    if (FM_XppMenu_busy()) return FM_Result_REJECTED;
    if (FM_Id_number(id) == FM_ID_STOCK_MENU_LAST)
        return FM_XppMenu_activateMirrorRow(id) ? FM_Result_DONE : FM_Result_REJECTED;
    if (!enabled(self, id)) return FM_Result_REJECTED;
    if (row_choices(id, 0)) {
        if (!choosing || id != opened) return FM_Result_REJECTED;
        int index = FM_Action_optionIndex(id, key);
        if (index < 0 || !FM_XppMenu_choiceApply(choice_place((unsigned int)index)))
            return FM_Result_REJECTED;
        current = choice_place((unsigned int)index);
        FM_XppMenu_changed();
        return FM_Result_DONE;
    }
    /* Everything else is the body's own activation: the same handler the
     * X-T20 screen runs for the row. */
    const struct menu_table *table;
    unsigned int raw;
    if (FM_XppMenu_sectionRowOf(id, 0, &table, &raw))
        FM_XppMenu_activateSection(table, raw);
    else if (FM_XppMenu_rowOf(id, &page, &visible))
        FM_XppMenu_activate(page, visible);
    else
        return FM_Result_REJECTED;
    return FM_Result_DONE;
}

static const struct FM_ActionProvider choices = {
    .get = action, .isEnabled = enabled, .getOption = option,
    .preview = preview, .apply = apply,
};

void FM_XppAction_register(void)
{
    static bool registered;
    if (!registered)
        registered = FM_Action_registerProvider(&choices, FM_XPP_STOCK_ROW_FIRST,
                                                 FM_ID_STOCK_MENU_LAST) == FM_Result_DONE;
}
