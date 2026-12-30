#include "resources.h"
/* A page's dialog (lib/menu-dialog) and keyboard (lib/text-entry), read
 * from their libraries for the menu to present (menu_modal.h). Either library may be
 * missing from the image; then nothing is open. */
#include "menu_modal.h"
#include "api.h"
#include "Confirmation.h"
#include "menu_model.h"
#include "menu_rows.h"
#include "MenuStack.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "../lib/menu-dialog/include/x70_dialog.h"
#include "../lib/text-entry/include/fm_text_entry.h"
#include "ui/menus/ui_drawing.h"
#include <string.h>

extern int x70_dialog_describe(struct x70_dialog_view *) __attribute__((weak));
extern int x70_dialog_input(unsigned int key, unsigned int phase) __attribute__((weak));
extern int FM_TextEntry_describe(struct FM_TextEntryView *) __attribute__((weak));
extern int FM_TextEntry_button(enum FM_TextEntryButton) __attribute__((weak));

/* Stock's OK and CANCEL captions (RESET's confirmation buttons). */
#define OK_CAPTION FOCALIZED_RESOURCE_CONFIRM_ACCEPT
#define CANCEL_CAPTION FOCALIZED_RESOURCE_CONFIRM_CANCEL

static void review_value(struct Focal_Text *out, const struct x70_dialog_review_value *value)
{
    const char *text = value->text && value->text[0] ? value->text :
        value->resource ? x70_action_resource_caption(value->resource, 0) : "";
    Focalized_menuTextSet(out, text);
}

static void review_change(const void *context, unsigned int index, struct Focal_SettingsSummaryEntry *entry)
{
    const struct x70_dialog_review_row *rows = context;
    const struct x70_dialog_review_row *row = &rows[index];
    Focalized_menuTextSet(&entry->label, row->short_label ? row->short_label : row->label);
    review_value(&entry->previous, &row->before);
    review_value(&entry->value, &row->after);
}

/* The keyboard's alert (a refused text), when one shows. */
static const char *keyboard_alert(void)
{
    static struct FM_TextEntryView view;
    if (!FM_TextEntry_describe || !FM_TextEntry_describe(&view) || !view.alert[0]) return 0;
    return view.alert;
}

/* The keyboard's alert, a plain alert with OK over the keyboard. */
static int keyboard_alert_dialog(struct Focal_Confirmation *out, unsigned int *focus)
{
    const char *alert = keyboard_alert();
    if (!alert) return FOCALIZED_PAGE_DIALOG_NONE;
    if (focus) *focus = 0;
    if (!out) return FOCALIZED_PAGE_DIALOG_ALERT;
    memset(out, 0, sizeof *out);
    Focalized_menuTextSet(&out->lines[0], alert);
    out->line_count = 1;
    Focalized_menuTextSet(&out->accept, x70_action_resource_caption(OK_CAPTION, 0));
    return FOCALIZED_PAGE_DIALOG_ALERT;
}

/* Acknowledges the keyboard's alert: 1 when one showed, else 0. */
static int keyboard_alert_answer(void)
{
    if (!keyboard_alert() || !FM_TextEntry_button) return 0;
    (void)FM_TextEntry_button(FM_TEXT_ENTRY_PRESS);
    return 1;
}

int Focalized_menuModalDialog(struct Focal_Confirmation *out, unsigned int *focus)
{
    struct x70_dialog_view view;
    int kind;
    if (!x70_dialog_describe || !x70_dialog_describe(&view)) return keyboard_alert_dialog(out, focus);
    kind = view.kind == X70_DIALOG_CONFIRM ? FOCALIZED_PAGE_DIALOG_CONFIRM :
        view.kind == X70_DIALOG_REVIEW ? FOCALIZED_PAGE_DIALOG_REVIEW : FOCALIZED_PAGE_DIALOG_NOTICE;
    if (focus) *focus = kind == FOCALIZED_PAGE_DIALOG_NOTICE ? 0u : view.selected ? 1u : 0u;
    if (!out) return kind;
    memset(out, 0, sizeof *out);
    struct Focalized_MenuItem title = {.label_text = view.title ? view.title : ""};
    Focalized_menuRowLabel(&out->title, &title);
    if (kind == FOCALIZED_PAGE_DIALOG_REVIEW) {
        Focal_Confirmation_setSummary(out, (struct Focal_SettingsSummary){
            .count = view.count, .read = review_change, .context = view.rows, .changes = 1,
        });
        Focalized_menuTextSet(&out->accept, view.buttons[0]);
        Focalized_menuTextSet(&out->cancel, view.buttons[1]);
    } else {
        Focalized_menuTextSet(&out->lines[0], view.line1);
        out->line_count = 1;
        if (view.line2 && view.line2[0]) {
            Focalized_menuTextSet(&out->lines[1], view.line2);
            out->line_count = 2;
        }
        Focalized_menuTextSet(&out->accept, x70_action_resource_caption(OK_CAPTION, 0));
        Focalized_menuTextSet(&out->cancel, x70_action_resource_caption(CANCEL_CAPTION, 0));
    }
    return kind;
}

/* A key for the open dialog, as lib/menu's card gives it: through the
 * presented page's input when it has one, else to the dialog itself. */
static int dialog_key(unsigned int key)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    const struct x70_menu_item *page = opener && opener->open_page ? opener->open_page : opener;
    if (page && page->input) return page->input(page, key, 0);
    return x70_dialog_input ? x70_dialog_input(key, 0) : -1;
}

/* The answer reaches the dialog as the keys that choose it on stock's
 * card (lib/menu-dialog's x70_dialog_input). */
void Focalized_menuModalAnswer(unsigned int answer)
{
    unsigned int keys[2], count = 0, focus = 0;
    int kind, back = 0;
    if (keyboard_alert_answer()) return;
    kind = Focalized_menuModalDialog(0, &focus);
    if (kind == FOCALIZED_PAGE_DIALOG_CONFIRM) {
        if (answer == 0u) {
            if (focus) keys[count++] = 2u; /* UP to OK */
            keys[count++] = 1u;
        } else keys[count++] = 9u;
    } else if (kind == FOCALIZED_PAGE_DIALOG_REVIEW) {
        if (answer < 2u) keys[count++] = answer ? 5u : 4u;
        keys[count++] = answer < 2u ? 1u : 9u;
    } else if (kind == FOCALIZED_PAGE_DIALOG_NOTICE) keys[count++] = 1u;
    for (unsigned int i = 0; i < count; ++i)
        if (dialog_key(keys[i]) == X70_MENU_KEY_TO_STOCK(9)) back = 1;
    /* What the answer did may close the menu or leave the page. */
    if (x70_menu_closing()) Focalized_MenuStack_requestClose();
    else if (back) Focalized_MenuStack_requestBack();
}
