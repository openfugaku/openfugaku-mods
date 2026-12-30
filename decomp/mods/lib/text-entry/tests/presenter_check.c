#include "fm_text_entry.h"
#include "fm_text_entry_host.h"
#include "text_entry_stock.h"
#include <assert.h>
#include <string.h>

int FM_TextEntryHost_presenting(void) { return 0; }
int FM_TextEntryHost_canOpenStock(void) { return 0; }
void FM_TextEntryHost_redraw(void) { assert(0 && "Redraw belongs to the registered presenter"); }
const struct FM_TextEntryStockKeyboard FM_TextEntry__stockKeyboard = {0};

static int presented, redraws;
static char submitted[FM_TEXT_ENTRY_MAX + 1];

static int active(void) { return presented; }
static void redraw(void) { ++redraws; }
static int valid(const char *text) { return text && text[0]; }

static void done(const char *text)
{
    if (text) strcpy(submitted, text);
}

int main(void)
{
    const struct FM_TextEntryRequest password = {
        .title = "JOIN NETWORK", .initial = "test-passphrase", .action = "JOIN",
        .waiting = "JOINING NETWORK", .maximum = FM_TEXT_ENTRY_MAX,
        .validate = valid, .done = done
    };
    struct FM_TextEntryView view;
    assert(!FM_TextEntry_open(&password));
    FM_TextEntry_setPresenter(active, redraw);
    assert(!FM_TextEntry_open(&password));
    presented = 1;
    assert(FM_TextEntry_open(&password));
    assert(redraws == 1 && FM_TextEntry_describe(&view));
    for (unsigned int i = 0; i < view.key_count; ++i)
        if (view.keys[i].kind == FM_TEXT_ENTRY_KEY_RETURN) {
            assert(FM_TextEntry_tap(i));
            break;
        }
    assert(strcmp(submitted, password.initial) == 0);
    assert(FM_TextEntry_describe(&view) && view.waiting);
    FM_TextEntry_close();
    assert(!FM_TextEntry_active());

    const struct FM_TextEntryRequest ratio = {
        .title = "ADD RATIO", .maximum = 11, .validate = valid, .done = done,
        .charset = FM_TEXT_ENTRY_CHARSET_RATIO,
    };
    assert(FM_TextEntry_open(&ratio));
    assert(FM_TextEntry_describe(&view) && view.keys[view.focus].character == '1');
    const char *characters = "123456:789.0";
    unsigned int next = 0;
    for (unsigned int i = 0; i < view.key_count; ++i) {
        if (view.keys[i].kind == FM_TEXT_ENTRY_KEY_CHARACTER) {
            assert(characters[next] && characters[next++] == view.keys[i].character);
            assert(!FM_TextEntry_hold(i));
        } else {
            assert(view.keys[i].kind == FM_TEXT_ENTRY_KEY_DELETE ||
                   view.keys[i].kind == FM_TEXT_ENTRY_KEY_RETURN ||
                   view.keys[i].kind == FM_TEXT_ENTRY_KEY_CARET_LEFT ||
                   view.keys[i].kind == FM_TEXT_ENTRY_KEY_CARET_RIGHT);
        }
    }
    assert(!characters[next]);
    /* Touch holds moved focus. Start a new button-only session. */
    FM_TextEntry_cancel();
    assert(!strcmp(submitted, password.initial));
    assert(FM_TextEntry_open(&ratio));
    /* 1, colon, 5, confirm via directions alone. */
    const enum FM_TextEntryButton buttons[] = {
        FM_TEXT_ENTRY_PRESS, FM_TEXT_ENTRY_DOWN, FM_TEXT_ENTRY_LEFT, FM_TEXT_ENTRY_PRESS,
        FM_TEXT_ENTRY_RIGHT, FM_TEXT_ENTRY_RIGHT, FM_TEXT_ENTRY_PRESS,
        FM_TEXT_ENTRY_DOWN, FM_TEXT_ENTRY_DOWN, FM_TEXT_ENTRY_RIGHT, FM_TEXT_ENTRY_PRESS,
    };
    for (unsigned int i = 0; i < sizeof buttons / sizeof buttons[0]; ++i)
        assert(FM_TextEntry_button(buttons[i]));
    assert(!FM_TextEntry_active() && !strcmp(submitted, "1:5"));
}
