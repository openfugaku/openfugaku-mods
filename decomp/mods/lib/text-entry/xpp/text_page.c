/* X100F and X-E3 show the text-entry session a command row opens on a native dynamic page.
 * The cursor stays on the input line. Directions move the keyboard focus. */
#include "target/fm_projection_a7.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "fm_text_entry.h"
#include "fm_text_entry_host.h"

enum { ROWS = 1 + FM_TEXT_ENTRY_ROWS };
static char labels[ROWS][32];
static const char *title;
static int presenting;

static int active(void) { return presenting; }

static void draw(void)
{
    struct FM_TextEntryView view;
    if (!FM_TextEntry_describe(&view)) return;
    title = view.title;
    unsigned int i, at = 0;
    for (i = 0; at + 2 < sizeof labels[0]; ++i) {
        if (i == view.cursor) labels[0][at++] = '|';
        if (!view.text[i]) break;
        labels[0][at++] = view.text[i];
    }
    labels[0][at] = 0;
    for (unsigned int row = 0; row < FM_TEXT_ENTRY_ROWS; ++row) {
        char *line = labels[row + 1];
        at = 0;
        for (i = 0; i < view.key_count; ++i) {
            const struct FM_TextEntryKey *key = &view.keys[i];
            if (key->row != row) continue;
            char character[] = {key->character, 0};
            const char *caption;
            switch (key->kind) {
            case FM_TEXT_ENTRY_KEY_CHARACTER: caption = character; break;
            case FM_TEXT_ENTRY_KEY_DELETE: caption = "DEL"; break;
            case FM_TEXT_ENTRY_KEY_RETURN: caption = view.accepts ? "OK" : "--"; break;
            case FM_TEXT_ENTRY_KEY_CARET_LEFT: caption = "<"; break;
            case FM_TEXT_ENTRY_KEY_CARET_RIGHT: caption = ">"; break;
            default: continue;
            }
            if (at + 7 >= sizeof labels[0]) break;
            line[at++] = view.focus == i ? '[' : ' ';
            while (*caption) line[at++] = *caption++;
            line[at++] = view.focus == i ? ']' : ' ';
            line[at++] = ' ';
            line[at++] = ' ';
        }
        line[at] = 0;
    }
    x70_menu_redraw();
}

/* A command run from stock's menu asked for text: the engine opens the page when the command
 * returns. Another presenter, or a page of a mod's own, is left alone. */
int FM_TextEntryHost_presentPage(void)
{
    if (!FM_Projection_answer(XPP_MENU_DYN_OPEN(xpp_menu_dynamic_extra_base()))) return 0;
    /* Stock can close a page directly, for example when switching modes. */
    if (presenting) FM_TextEntry_cancel();
    presenting = 1;
    FM_TextEntry_setPresenter(active, draw);
    return 1;
}

static void end(void)
{
    presenting = 0;
    FM_TextEntry_setPresenter(0, 0);
}

static int activate(unsigned int row, unsigned int key)
{
    (void)row;
    enum FM_TextEntryButton button;
    switch (key) {
    case 1: button = FM_TEXT_ENTRY_PRESS; break;
    case 2: button = FM_TEXT_ENTRY_UP; break;
    case 3: button = FM_TEXT_ENTRY_DOWN; break;
    case 4: button = FM_TEXT_ENTRY_LEFT; break;
    case 5: button = FM_TEXT_ENTRY_RIGHT; break;
    case 9: button = FM_TEXT_ENTRY_BACK; break;
    default: return XPP_MENU_DYN_STOCK;
    }
    (void)FM_TextEntry_button(button);
    if (FM_TextEntry_active()) return XPP_MENU_DYN_CONSUME;
    end();
    FM_Projection_returnToRow();
    return XPP_MENU_DYN_UP;
}

static const char *heading(void) { return title; }
static unsigned int count(void) { return ROWS; }
static const char *label(unsigned int row) { return row < ROWS ? labels[row] : ""; }

static const struct xpp_menu_dynamic page = {
    .capacity = ROWS, .keys = 1u << 2 | 1u << 3 | 1u << 4 | 1u << 9,
    .count = count, .title = heading, .label = label, .activate = activate,
};
const struct xpp_menu_dynamic *const xpp_menu_dynamic_extra_pages[] = {&page};
const unsigned int xpp_menu_dynamic_extra_page_count = 1;
