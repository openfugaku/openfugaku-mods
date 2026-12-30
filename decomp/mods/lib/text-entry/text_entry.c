/* The text keyboard (README.md): its session, editing, buttons and touch.
 * Focal UI's TextKeyboard draws it over the page Focalized UI hosts. */
#include <string.h>
#include "x70mod.h"
#include "fm_text_entry.h"
#include "fm_text_entry_host.h"
#include "text_entry_layouts.h"
#include "text_entry_editing.h"
#include "text_entry_stock.h"

/* A body can register a presenter without linking a separate stock host. */
extern int FM_TextEntryHost_presenting(void) __attribute__((weak));
extern void FM_TextEntryHost_redraw(void) __attribute__((weak));
extern int FM_TextEntryHost_canOpenStock(void) __attribute__((weak));
extern int FM_TextEntryHost_presentPage(void) __attribute__((weak));

X70_SHARED struct FM_TextEntryState FM_TextEntry_state;
#define state FM_TextEntry_state
static X70_SHARED char title_text[FM_TEXT_ENTRY_TITLE];
static X70_SHARED char action_text[FM_TEXT_ENTRY_ACTION];
static X70_SHARED char waiting_text[FM_TEXT_ENTRY_TITLE];
static X70_SHARED char alert_text[FM_TEXT_ENTRY_ALERT];

static X70_SHARED unsigned int maximum;
static X70_SHARED uint8_t options;
static X70_SHARED int (*validator)(const char *);
static X70_SHARED void (*completion)(const char *);
static X70_SHARED unsigned char alternatives_key;
static X70_SHARED char hint_text[FM_TEXT_ENTRY_HINT];
static int (*presenter_active)(void);
static void (*presenter_redraw)(void);
static int (*lent_active)(void);
static void (*lent_redraw)(void);

void FM_TextEntry_setPresenter(int (*active)(void), void (*redraw)(void))
{
    presenter_active = active;
    presenter_redraw = redraw;
}

void FM_TextEntry_lendPresenter(int (*active)(void), void (*redraw)(void))
{
    lent_active = active;
    lent_redraw = redraw;
}

extern const struct FM_TextEntryStockKeyboard FM_TextEntry__stockKeyboard __attribute__((weak));
static X70_SHARED const struct FM_TextEntryStockKeyboard *stock_keyboard;

static int printable(const char *text, unsigned int limit)
{
    if (!text) return 1;
    for (unsigned int i = 0; text[i]; ++i)
        if (i >= limit || (unsigned char)text[i] < 32 || (unsigned char)text[i] > 126) return 0;
    return 1;
}

static int letter(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

static void copy(char *out, const char *text, unsigned int capacity)
{
    unsigned int i = 0;
    for (; text && text[i] && i + 1u < capacity; ++i) out[i] = text[i];
    out[i] = 0;
}

/* The keyboard lives while the host that presents its page is up, or a presenter that
 * registered itself with FM_TextEntry_setPresenter (Focalized UI's menu). */
int FM_TextEntry_menuPresenting(void)
{
    return (lent_active && lent_active()) || (presenter_active && presenter_active()) ||
        (FM_TextEntryHost_presenting && FM_TextEntryHost_presenting());
}

/* The registered presenter lays out its own keyboard; the host's page redraws through the host. */
static void redraw(void)
{
    if (lent_active && lent_active()) lent_redraw();
    else if (presenter_active && presenter_active()) presenter_redraw();
    else if (FM_TextEntryHost_redraw) FM_TextEntryHost_redraw();
}

static int owns_screen(void)
{
    return stock_keyboard ? stock_keyboard->active() : FM_TextEntry_menuPresenting();
}

int FM_TextEntry_active(void) { return state.opened && owns_screen(); }

static void refresh_keys(void)
{
    state.key_count = (uint8_t)FM_TextEntry__keys_for(state.charset, state.layer, state.shift, state.keys);
    if (state.focus >= state.key_count) state.focus = 0;
}

int FM_TextEntry_open(const struct FM_TextEntryRequest *request)
{
    if (!request || state.opened ||
        !request->maximum || request->maximum > FM_TEXT_ENTRY_MAX ||
        !request->validate || !request->done || !request->title || !request->title[0] ||
        !printable(request->title, FM_TEXT_ENTRY_TITLE - 1u) ||
        !printable(request->initial, request->maximum) ||
        !printable(request->action, FM_TEXT_ENTRY_ACTION - 1u) ||
        !printable(request->waiting, FM_TEXT_ENTRY_TITLE - 1u) ||
        !printable(request->prefix, FM_TEXT_ENTRY_AFFIX - 1u) ||
        !printable(request->suffix, FM_TEXT_ENTRY_AFFIX - 1u)) return 0;
    if (!FM_TextEntry_menuPresenting() && !(FM_TextEntryHost_presentPage && FM_TextEntryHost_presentPage())) {
        if (!FM_TextEntryHost_canOpenStock || !FM_TextEntryHost_canOpenStock()) return 0;
        const struct FM_TextEntryStockKeyboard *backend = &FM_TextEntry__stockKeyboard;
        if (!backend || !backend->begin(request)) return 0;
        stock_keyboard = backend;
    }
    memset(&state, 0, sizeof state);
    copy(state.text, request->initial, sizeof state.text);
    state.length = (uint8_t)strlen(state.text);
    state.cursor = state.length;
    /* The keyboard opens on the top letter row's third key, past the
     * caret pair: e, 3 or [. */
    state.focus = 4;
    state.focus_visible = 1;
    options = request->options;
    state.charset = request->charset;
    if (state.charset == FM_TEXT_ENTRY_CHARSET_RATIO) {
        state.layer = FM_TEXT_ENTRY_NUMBERS;
        state.focus = 2; /* 1, just after the caret keys */
    } else if (state.charset != FM_TEXT_ENTRY_CHARSET_UPPER_NAME) state.charset = FM_TEXT_ENTRY_CHARSET_ANY;
    /* A capitals-only field opens with the shift locked: the layers show
     * capitals and the shift key is not offered. */
    state.shift = state.charset == FM_TEXT_ENTRY_CHARSET_UPPER_NAME ? FM_TEXT_ENTRY_SHIFT_LOCKED :
        (options & FM_TEXT_ENTRY_SHIFT_AT_START ? FM_TEXT_ENTRY_SHIFT_ONCE : FM_TEXT_ENTRY_SHIFT_OFF);
    copy(state.prefix, request->prefix, sizeof state.prefix);
    copy(state.suffix, request->suffix, sizeof state.suffix);
    copy(title_text, request->title, sizeof title_text);
    copy(action_text, request->action ? request->action : "OK", sizeof action_text);
    copy(waiting_text, request->waiting, sizeof waiting_text);
    alert_text[0] = 0;
    maximum = request->maximum;
    validator = request->validate;
    completion = request->done;
    if (!stock_keyboard) refresh_keys();
    state.opened = 1;
    redraw();
    return 1;
}

/* Closes the keyboard; `done` hears of it when given. */
static void end(void (*done)(const char *), const char *text)
{
    state.opened = 0;
    state.waiting = 0;
    state.alerting = 0;
    state.alternative_count = 0;
    if (stock_keyboard) {
        stock_keyboard->end();
        stock_keyboard = 0;
    }
    completion = 0;
    validator = 0;
    redraw();
    if (done) done(text);
}

static void finish(int accept)
{
    char accepted[FM_TEXT_ENTRY_MAX + 1];
    if (!state.opened) return;
    if (accept) strcpy(accepted, state.text);
    end(completion, accept ? accepted : 0);
}

void FM_TextEntry_cancel(void) { finish(0); }

int FM_TextEntry_waiting(void) { return state.opened && state.waiting; }

void FM_TextEntry_close(void)
{
    if (state.opened && state.waiting) end(0, 0);
}

void FM_TextEntry_refuse(const char *alert)
{
    if (!state.opened || !state.waiting) return;
    state.waiting = 0;
    copy(alert_text, printable(alert, FM_TEXT_ENTRY_ALERT - 1u) ? alert : "", sizeof alert_text);
    state.alerting = (uint8_t)(alert_text[0] != 0);
    redraw();
}

/* The return key: the text goes to `done`, and the keyboard closes or, with
 * a waiting title, waits for its outcome. */
static void accept_text(void)
{
    char accepted[FM_TEXT_ENTRY_MAX + 1];
    if (!waiting_text[0]) { finish(1); return; }
    strcpy(accepted, state.text);
    state.waiting = 1;
    state.alternative_count = 0;
    completion(accepted);
}

static int type(char character)
{
    if (!FM_TextEntry__allowed(state.charset, character)) return 0;
    if ((options & FM_TEXT_ENTRY_LETTERED_ICON) && !letter(character)) return 0;
    if (!FM_TextEntry__insert(&state, character, maximum)) return 0;
    if (state.shift == FM_TEXT_ENTRY_SHIFT_ONCE && letter(character)) {
        state.shift = FM_TEXT_ENTRY_SHIFT_OFF;
        refresh_keys();
    }
    return 1;
}

static void delete_character(void)
{
    if (state.cursor) FM_TextEntry__erase(&state, state.cursor - 1u);
}

static void delete_word(void) { FM_TextEntry__erase(&state, FM_TextEntry__wordStart(&state)); }
static void move_caret(int step) { FM_TextEntry__moveCaret(&state, step); }

/* Type a key or perform its action on the shared session. */
static void act(struct FM_TextEntryKey key)
{
    switch (key.kind) {
    case FM_TEXT_ENTRY_KEY_CHARACTER:
        (void)type(key.character);
        break;
    case FM_TEXT_ENTRY_KEY_SPACE:
        (void)type(' ');
        break;
    case FM_TEXT_ENTRY_KEY_DELETE:
        delete_character();
        break;
    case FM_TEXT_ENTRY_KEY_CARET_LEFT:
        move_caret(-1);
        break;
    case FM_TEXT_ENTRY_KEY_CARET_RIGHT:
        move_caret(1);
        break;
    case FM_TEXT_ENTRY_KEY_SHIFT:
        if (state.charset == FM_TEXT_ENTRY_CHARSET_UPPER_NAME) break;
        state.shift = (uint8_t)((state.shift + 1u) % 3u);
        refresh_keys();
        break;
    case FM_TEXT_ENTRY_KEY_LAYER:
        state.layer = key.layer;
        refresh_keys();
        state.focus = (uint8_t)FM_TextEntry__nearest(state.keys, state.key_count, &key);
        break;
    case FM_TEXT_ENTRY_KEY_RETURN:
        if (validator(state.text)) accept_text();
        break;
    }
}

static void changed(void)
{
    if (state.opened) redraw();
}

void FM_TextEntry__stockKey(enum FM_TextEntryKeyKind kind, char character)
{
    if (!stock_keyboard || !FM_TextEntry_active()) return;
    act((struct FM_TextEntryKey){.kind = kind, .character = character});
    changed();
}

static int open_alternatives(unsigned int index)
{
    unsigned int count;
    if (index >= state.key_count || state.keys[index].kind != FM_TEXT_ENTRY_KEY_CHARACTER) return 0;
    if (state.charset == FM_TEXT_ENTRY_CHARSET_RATIO) return 0;
    count = FM_TextEntry__alternatives(state.keys[index].character, state.alternatives);
    if (!count) return 0;
    alternatives_key = (unsigned char)index;
    state.alternative_count = (uint8_t)count;
    state.alternative = 0;
    return 1;
}

static int hold(unsigned int index)
{
    if (index >= state.key_count) return 0;
    switch (state.keys[index].kind) {
    case FM_TEXT_ENTRY_KEY_DELETE: delete_word(); return 1;
    case FM_TEXT_ENTRY_KEY_CARET_LEFT: state.cursor = 0; return 1;
    case FM_TEXT_ENTRY_KEY_CARET_RIGHT: state.cursor = state.length; return 1;
    }
    return open_alternatives(index);
}

void FM_TextEntry_choose(unsigned int alternative)
{
    if (!state.opened || alternative >= state.alternative_count) return;
    state.alternative = (uint8_t)alternative;
    changed();
}

void FM_TextEntry_release(int type_it)
{
    if (!state.opened || !state.alternative_count) return;
    if (type_it) (void)type(state.alternatives[state.alternative]);
    state.alternative_count = 0;
    changed();
}

int FM_TextEntry_button(enum FM_TextEntryButton button)
{
    if (!state.opened) return 0;
    if (!owns_screen()) { finish(0); return 0; }
    if (stock_keyboard) return 0;
    if (state.waiting) {
        if (button == FM_TEXT_ENTRY_BACK) finish(0);
        return 1;
    }
    if (state.alerting) {
        if (button == FM_TEXT_ENTRY_PRESS || button == FM_TEXT_ENTRY_HOLD ||
            button == FM_TEXT_ENTRY_BACK) {
            state.alerting = 0;
            changed();
        }
        return 1;
    }
    state.focus_visible = 1;
    /* With choices open the dial picks one, as LEFT and RIGHT do. */
    if (state.alternative_count && button == FM_TEXT_ENTRY_CARET_LEFT) button = FM_TEXT_ENTRY_LEFT;
    if (state.alternative_count && button == FM_TEXT_ENTRY_CARET_RIGHT) button = FM_TEXT_ENTRY_RIGHT;
    if (button == FM_TEXT_ENTRY_CARET_LEFT || button == FM_TEXT_ENTRY_CARET_RIGHT ||
        button == FM_TEXT_ENTRY_DELETE) {
        /* They work on the text; delete closes open choices. */
        state.alternative_count = 0;
        if (button == FM_TEXT_ENTRY_DELETE) delete_character();
        else move_caret(button == FM_TEXT_ENTRY_CARET_LEFT ? -1 : 1);
        changed();
        return 1;
    }
    if (state.alternative_count) {
        const unsigned int count = state.alternative_count;
        if (button == FM_TEXT_ENTRY_LEFT)
            state.alternative = (uint8_t)((state.alternative + count - 1u) % count);
        else if (button == FM_TEXT_ENTRY_RIGHT)
            state.alternative = (uint8_t)((state.alternative + 1u) % count);
        else if (button == FM_TEXT_ENTRY_PRESS || button == FM_TEXT_ENTRY_HOLD ||
                 button == FM_TEXT_ENTRY_BACK) {
            /* OK types the choice; HOLD again or BACK closes them. */
            FM_TextEntry_release(button == FM_TEXT_ENTRY_PRESS);
            return 1;
        }
        changed();
        return 1;
    }
    switch (button) {
    case FM_TEXT_ENTRY_UP: case FM_TEXT_ENTRY_DOWN:
    case FM_TEXT_ENTRY_LEFT: case FM_TEXT_ENTRY_RIGHT:
        state.focus = (uint8_t)FM_TextEntry__move(state.keys, state.key_count, state.focus,
            (enum FM_TextEntryDirection)(button - FM_TEXT_ENTRY_UP));
        break;
    case FM_TEXT_ENTRY_PRESS:
        act(state.keys[state.focus]);
        break;
    case FM_TEXT_ENTRY_HOLD:
        (void)hold(state.focus);
        break;
    case FM_TEXT_ENTRY_BACK:
        finish(0);
        return 1;
    default:
        break;
    }
    changed();
    return 1;
}

/* Touches reach the keys only while the text is being edited. */
static int editing(void) { return state.opened && !stock_keyboard && !state.waiting && !state.alerting; }

int FM_TextEntry_tap(unsigned int index)
{
    if (!editing() || index >= state.key_count) return 0;
    state.focus_visible = 0;
    state.alternative_count = 0;
    state.focus = (uint8_t)index;
    act(state.keys[index]);
    changed();
    return 1;
}

int FM_TextEntry_hold(unsigned int index)
{
    if (!editing() || index >= state.key_count) return 0;
    state.focus_visible = 0;
    state.focus = (uint8_t)index;
    if (!hold(index)) return 0;
    changed();
    return 1;
}

void FM_TextEntry_place(unsigned int cursor)
{
    if (!editing()) return;
    state.focus_visible = 0;
    state.alternative_count = 0;
    state.cursor = (uint8_t)(cursor < state.length ? cursor : state.length);
    changed();
}

/* What a long press on the focused key does, for the hint by Q. */
static const char *hint(void)
{
    char choices[FM_TEXT_ENTRY_ALTERNATIVES];
    unsigned int count, i, at = 0;
    if (state.focus >= state.key_count) return "";
    switch (state.keys[state.focus].kind) {
    case FM_TEXT_ENTRY_KEY_DELETE: return "DELETE WORD";
    case FM_TEXT_ENTRY_KEY_CARET_LEFT: return "TO START";
    case FM_TEXT_ENTRY_KEY_CARET_RIGHT: return "TO END";
    case FM_TEXT_ENTRY_KEY_CHARACTER: break;
    default: return "";
    }
    if (state.charset == FM_TEXT_ENTRY_CHARSET_RATIO) return "";
    count = FM_TextEntry__alternatives(state.keys[state.focus].character, choices);
    for (i = 0; i < count; ++i) {
        if (i) { hint_text[at++] = ' '; hint_text[at++] = ' '; }
        hint_text[at++] = choices[i];
    }
    hint_text[at] = 0;
    return hint_text;
}

int FM_TextEntry_describe(struct FM_TextEntryView *out)
{
    if (!out || stock_keyboard || !FM_TextEntry_active()) return 0;
    memset(out, 0, sizeof *out);
    out->title = state.waiting ? waiting_text : title_text;
    out->text = state.text;
    out->prefix = state.prefix;
    out->suffix = state.suffix;
    out->action = action_text;
    out->alert = state.alerting ? alert_text : "";
    out->waiting = state.waiting;
    out->hint = hint();
    out->cursor = state.cursor;
    out->layer = state.layer;
    out->shift = state.shift;
    out->options = options;
    out->focus = state.focus;
    out->focus_visible = state.focus_visible;
    out->accepts = (uint8_t)!!validator(state.text);
    out->key_count = state.key_count;
    memcpy(out->keys, state.keys, sizeof state.keys);
    out->alternatives_key = alternatives_key;
    out->alternative_count = state.alternative_count;
    out->alternative = state.alternative;
    memcpy(out->alternatives, state.alternatives, sizeof state.alternatives);
    out->characters = FM_TextEntry__characters_for(state.charset);
    return 1;
}
