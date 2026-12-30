/* The keyboard's session on the host: a text that waits for its outcome,
 * then is refused under an alert or taken. */
#include "fm_text_entry.h"
#include "text_entry_stock.h"
#include "fm_text_entry_host.h"
#include "x70_menu.h"
#include <assert.h>
#include <string.h>

struct session_menu_cursor menu_cursor = {1};
static int presenting = 1, tree_presenting, stock_available, stock_active, opener = 1;
int x70_menu_page_presenting(void) { return presenting; }
int FM_Menu_presenting(void) { return tree_presenting; }
const void *x70_menu_page_opener(void) { return opener ? &menu_cursor : NULL; }
static int menu_presented, redraws;
static int menu_active(void) { return menu_presented; }
static void menu_redraw(void) { ++redraws; }
void x70_menu_redraw(void) {}
int FM_TextEntryHost_presenting(void) { return x70_menu_page_presenting() || FM_Menu_presenting(); }
int FM_TextEntryHost_canOpenStock(void) { return x70_menu_page_opener() != NULL; }
void FM_TextEntryHost_redraw(void) { x70_menu_redraw(); }

static int begin_stock(const struct FM_TextEntryRequest *request)
{
    if (!stock_available || request->waiting || request->action) return 0;
    return stock_active = 1;
}
static int active_stock(void) { return stock_active; }
static void end_stock(void) { stock_active = 0; }
const struct FM_TextEntryStockKeyboard FM_TextEntry__stockKeyboard = {
    .begin = begin_stock, .active = active_stock, .end = end_stock,
};

static char taken[FM_TEXT_ENTRY_MAX + 1];
static int dones, closed_without_text;

static int any(const char *text) { return text[0] != 0; }
static void done(const char *text)
{
    ++dones;
    if (text) strcpy(taken, text);
    else closed_without_text = 1;
}

static void type(const char *text)
{
    struct FM_TextEntryView view;
    for (; *text; ++text) {
        assert(FM_TextEntry_describe(&view));
        unsigned int i = 0;
        while (i < view.key_count && !(view.keys[i].kind == FM_TEXT_ENTRY_KEY_CHARACTER &&
                                       view.keys[i].character == *text)) ++i;
        assert(i < view.key_count);
        assert(FM_TextEntry_tap(i));
    }
}

static void press_return(void)
{
    struct FM_TextEntryView view;
    assert(FM_TextEntry_describe(&view));
    for (unsigned int i = 0; i < view.key_count; ++i)
        if (view.keys[i].kind == FM_TEXT_ENTRY_KEY_RETURN) { (void)FM_TextEntry_tap(i); return; }
    assert(0);
}

static void open_waiting(void)
{
    assert(FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = "JOIN \"Studio\"", .initial = "", .action = "JOIN",
        .waiting = "JOINING \"Studio\"", .maximum = 63, .validate = any, .done = done}));
}

int main(void)
{
    struct FM_TextEntryView view;

    /* Accepting hands over the text and waits under the waiting title. */
    open_waiting();
    type("hunter");
    press_return();
    assert(dones == 1 && strcmp(taken, "hunter") == 0);
    assert(FM_TextEntry_waiting());
    assert(FM_TextEntry_describe(&view) && view.waiting && !view.alert[0]);
    assert(strcmp(view.title, "JOINING \"Studio\"") == 0);
    /* Keys and touches do nothing while it waits. */
    assert(!FM_TextEntry_tap(0));
    assert(FM_TextEntry_button(FM_TEXT_ENTRY_PRESS) && FM_TextEntry_waiting());

    /* Refused: the text comes back under the alert until it is acknowledged. */
    FM_TextEntry_refuse("Incorrect password for \"Studio\".");
    assert(!FM_TextEntry_waiting());
    assert(FM_TextEntry_describe(&view) && !view.waiting);
    assert(strcmp(view.alert, "Incorrect password for \"Studio\".") == 0);
    assert(strcmp(view.title, "JOIN \"Studio\"") == 0 && strcmp(view.text, "hunter") == 0);
    assert(!FM_TextEntry_tap(0));
    assert(FM_TextEntry_button(FM_TEXT_ENTRY_LEFT));
    assert(FM_TextEntry_describe(&view) && view.alert[0]);
    assert(FM_TextEntry_button(FM_TEXT_ENTRY_PRESS));
    assert(FM_TextEntry_describe(&view) && !view.alert[0]);

    /* Fixed and accepted again, then taken: the keyboard closes quietly. */
    type("s");
    press_return();
    assert(dones == 2 && strcmp(taken, "hunters") == 0 && FM_TextEntry_waiting());
    FM_TextEntry_close();
    assert(!FM_TextEntry_describe(&view) && dones == 2 && !closed_without_text);

    /* BACK while waiting closes it, and `done` hears of it. */
    open_waiting();
    type("x");
    press_return();
    assert(FM_TextEntry_button(FM_TEXT_ENTRY_BACK));
    assert(!FM_TextEntry_describe(&view) && closed_without_text && dones == 4);

    /* Without a waiting title the return key closes it at once. */
    assert(FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = "EDIT", .initial = "a", .maximum = 63, .validate = any, .done = done}));
    press_return();
    assert(!FM_TextEntry_describe(&view) && dones == 5 && strcmp(taken, "a") == 0);
    FM_TextEntry_close(); /* nothing waits */
    assert(dones == 5);

    /* Only an offered stock card can open a session outside a presenter. */
    const struct FM_TextEntryRequest ratio = {
        .title = "ADD RATIO", .maximum = 3, .validate = any, .done = done,
    };
    presenting = 0;
    assert(!FM_TextEntry_open(&ratio) && !FM_TextEntry_state.opened);
    stock_available = 1;
    assert(FM_TextEntry_open(&ratio) && FM_TextEntry_active());
    assert(stock_active && FM_TextEntry_state.key_count == 0);
    assert(!FM_TextEntry_describe(&view) && !FM_TextEntry_tap(0));
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_RETURN, 0); /* rejected */
    assert(dones == 5 && FM_TextEntry_active());
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, '3');
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, '4');
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CARET_LEFT, 0);
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, ':');
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, '0'); /* full */
    assert(strcmp(FM_TextEntry_state.text, "3:4") == 0);
    FM_TextEntry_cancel();
    assert(dones == 6 && !FM_TextEntry_active() && !stock_active);

    assert(FM_TextEntry_open(&ratio) && FM_TextEntry_state.length == 0);
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, '2');
    FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_RETURN, 0);
    assert(dones == 7 && strcmp(taken, "2") == 0 && !stock_active);

    /* A presented page still picks the Focal keyboard on this build. */
    presenting = 1;
    assert(FM_TextEntry_open(&ratio) && !stock_active);
    assert(FM_TextEntry_describe(&view) && view.key_count > 0);
    FM_TextEntry_cancel();

    /* A menu-tree page can open the keyboard without a lib/menu card. */
    presenting = opener = 0;
    assert(!FM_TextEntry_open(&ratio) && !stock_active);
    tree_presenting = 1;
    assert(FM_TextEntry_open(&ratio) && FM_TextEntry_active() && !stock_active);
    assert(FM_TextEntry_describe(&view) && view.key_count > 0);
    FM_TextEntry_cancel();

    /* A registered presenter redraws its own keyboard. */
    tree_presenting = 0;
    FM_TextEntry_setPresenter(menu_active, menu_redraw);
    const struct FM_TextEntryRequest request = {
        .title = "EDIT", .maximum = 63, .validate = any, .done = done};
    assert(!FM_TextEntry_open(&request));
    menu_presented = 1;
    assert(FM_TextEntry_open(&request) && FM_TextEntry_describe(&view));
    assert(redraws == 1);
    FM_TextEntry_cancel();
    assert(!FM_TextEntry_describe(&view) && redraws == 2 && dones == 10);

    /* A lettered icon starts shifted and takes letters only. */
    const int before = redraws;
    assert(FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = "ICON LETTERS", .initial = "", .maximum = 4, .validate = any, .done = done,
        .options = FM_TEXT_ENTRY_OVER_PICTURE | FM_TEXT_ENTRY_SHIFT_AT_START | FM_TEXT_ENTRY_LETTERED_ICON}));
    assert(FM_TextEntry_describe(&view) && view.shift == FM_TEXT_ENTRY_SHIFT_ONCE);
    assert(view.options & FM_TEXT_ENTRY_LETTERED_ICON);
    for (unsigned int i = 0; i < view.key_count; ++i)
        if (view.keys[i].kind == FM_TEXT_ENTRY_KEY_SPACE) assert(FM_TextEntry_tap(i));
    assert(FM_TextEntry_describe(&view) && !view.text[0]);
    type("Wfade");
    assert(FM_TextEntry_describe(&view) && strcmp(view.text, "Wfad") == 0);
    press_return();
    assert(!FM_TextEntry_active() && !strcmp(taken, "Wfad") && redraws >= before + 2);
    return 0;
}
