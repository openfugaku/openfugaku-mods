/* The X-Processor 4 stock action provider (X-T3 5.11, X-T4 2.12): the actions of the value and command
 * rows provider.c describes, read in place from stock's tables
 * (include/fm_stock_menu_xp4.h). It reads a value's options as
 * lib/focal/xpp-menu-model does: each row of the option table is an option
 * captioned by word 2 of its resource record, with its description in word
 * 3 and its artwork in word 4, and an option row with a table of its own
 * and no caption stands for that table's rows. Apply commits an option with
 * stock's own calls, in the order lib/focal/xpp-menu-model makes them.
 *
 * A value whose options are all numbers (B & W ADJ., the tones, the display
 * adjustments, the volumes) is a range. Stock lists a scale from its highest
 * step down; the range lists its options from the lowest up, as the shared
 * slider counts its steps. A live picker's table (stock's kind 2: FILM
 * SIMULATION, WHITE BALANCE, ADV. FILTER, ZEBRA SETTING) and a range preview
 * an option by applying it, as stock's own live pickers do, and ending the
 * preview applies the option held when it began. */
#include "fm_action.h"
#include "fm_menu_events.h"
#include "fm_menu_revision.h"
#include "fm_stock_menu_xp4.h"
#include "fm_stock_settings_xp4.h"
#include "fm_stock_menu_facts.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_row_key.h"
#include <stdint.h>
#include <string.h>

/* Stock calls and data (target symbols). */
extern unsigned int setp_effective_get(unsigned int property);
extern int menucom_request(unsigned int property, unsigned int item);
/* The function-button row stock's menu has open (1..9). */
extern volatile unsigned char menu_function_button;
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out);
/* The row stock's own list puts its cursor on: menu_shown_value(1, 1, table key, property). */
extern unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table,
                                     unsigned int property);
/* lib/menu-stock-choices' hook on stock's setp_apply_row: it runs a mod's
 * apply() for its own key, and clears the mod's key for a stock one. */
extern int xpp_menu_stock_apply(unsigned int *args) __attribute__((weak));
/* The rest of an apply that hook forwarded: the stock body alone. */
extern void xpp_menu_stock_forwarded(unsigned int property, unsigned int key) __attribute__((weak));
/* lib/menu-stock-choices: a mod's extra key of a stock row stands on its like key in stock's
 * availability and dependency checks, as in the stock menu. */
extern void xpp_menu_stock_like(unsigned int property, unsigned int *key) __attribute__((weak));
/* lib/menu-stock-choices: 1 and the extra key `*key` while the setting's choice holds one. Stock's own
 * getter answers the like key underneath, so the held option of a setting a mod extends is this key. */
extern int xpp_menu_stock_extra(unsigned int property, unsigned int *key) __attribute__((weak));
/* lib/menu/xpp: a mod's action row (an item with .activate and no values), and running it. */
extern int xpp_menu_row_is_action(unsigned int key) __attribute__((weak));
extern int xpp_menu_run_action_row(unsigned int key) __attribute__((weak));
/* lib/menu/xpp (xpp_menu_property.h): a mod's value row, by the property of its entry. */
extern unsigned int xpp_menu_property_values(unsigned int property) __attribute__((weak));
extern const char *xpp_menu_property_label(unsigned int property, unsigned int index) __attribute__((weak));
extern int xpp_menu_property_allowed(unsigned int property, unsigned int index) __attribute__((weak));
extern int xpp_menu_property_choose(unsigned int property, unsigned int index) __attribute__((weak));
extern int xpp_menu_property_keeps_open(unsigned int property, unsigned int index) __attribute__((weak));
extern int xpp_menu_pages_refresh(void) __attribute__((weak));

static unsigned int like_key(unsigned int property, unsigned int key)
{
    if (xpp_menu_stock_like) xpp_menu_stock_like(property, &key);
    return key;
}

enum {
    ROW_WORD = 1,                 /* what stock's row draws for an option (AF-C CUSTOM SETTING's +4 to 0) */
    VALUE_WORD = 2,               /* an option's caption */
    DESCRIPTION_WORD = 3,         /* an option's description (FILM SIMULATION's) */
    ICON_WORD = 4,                /* an option's artwork (FILM SIMULATION's) */
    MENUCOM_DISABLED = 2,         /* menucom_request: the option is shown dimmed */
    MENUCOM_HIDDEN = 3,           /* menucom_request: the option is left out */
    GROUP_PROPERTY = 9,           /* a table that only groups rows */
    PAGE_PICKER_PROPERTY = FOCAL_XP4_PROPERTY_ISO_AUTO, /* ISO AUTO SETTING: its rows are its options */
    /* L1 to R4 share this property: stock's getter and applier pick the
     * button from menu_function_button, which is the open row's key. */
    BUTTON_PROPERTY = FOCAL_XP4_PROPERTY_BUTTON,
    /* The Fn buttons share this one: stock picks the button from ui_info's
     * fn_index, which its Fn list sets to a conversion of the open row's key
     * and which else holds the button last pressed while shooting. */
    FN_PROPERTY = FOCAL_XP4_PROPERTY_FN,
    MOD_ROW_KEY = XPP_MENU_ENTRY_ITEM, /* lib/menu/xpp's rows: their declarations answer them */
    MAX_OPTIONS = 1024,
    LIVE_PICKER_KIND = FOCAL_XP4_MENU_LIVE_PICKER_KIND, /* pickers that apply the focused option */
    RANGE_MINIMUM = 3,            /* options a range has at least */
    NOT_A_NUMBER = 0x7fffffff,
};

/* Option tables of the values the probe captured as ON and OFF. */
static const unsigned short toggle_properties[] = FM_STOCK_MENU_TOGGLE_PROPERTIES;

static int toggles(const struct menu_table *setting, int count)
{
    unsigned int at;
    if (count != 2) return 0;
    if (FM_StockMenu_xp4CheckBox(setting->property)) return 1;
    for (at = 0; at < sizeof toggle_properties / sizeof toggle_properties[0]; ++at)
        if (toggle_properties[at] == setting->property) return 1;
    return 0;
}

/* One option: the table and row that hold it, its key as the action reads
 * it, and the property and key stock knows it by. `outer` is its row in the
 * value's own option table (its group's row, for a grouped option). */
struct option {
    const struct menu_table *table;
    unsigned int raw, key, property, stock_key, group;
    int grouped;
    unsigned int outer;
};

/* Where a walk of a value's options starts: a row of its option table, a
 * row of that row's group, and the options before them. */
struct walk_from {
    unsigned int raw, inner;
    int count;
};

/* Resource words from here on are stock icon ids (GVFF artwork), not text. */
#define STOCK_ICON_ID 0xff000000u

static uint32_t word(const struct menu_table *table, unsigned int raw, unsigned int at)
{
    return table->resources ? table->resources[raw].words[at] : 0;
}

static int shown(const struct menu_table *table, unsigned int raw)
{
    return word(table, raw, VALUE_WORD) || word(table, raw, DESCRIPTION_WORD) || word(table, raw, ICON_WORD) ||
        FM_StockMenu_xp4CheckBox(table->property) ||
        FM_StockMenu_xp4OptionName(table->property, table->rows[raw].key) != 0;
}

/* The name of an option with only a description (a scale whose steps stock's rows draw: AF-C CUSTOM
 * SETTING's TRACKING SENSITIVITY reads +4 to 0, its AF SPEED +5 to -5): the text of its row word,
 * else its key. */
static void step_caption(const struct menu_table *table, unsigned int raw, unsigned int key, struct FM_Text *out)
{
    unsigned int digits = 0, at;
    char text[12];
    FM_StockMenu_xp4Text(out, word(table, raw, ROW_WORD));
    if (out->utf8[0]) return;
    out->resource = 0;
    do text[digits++] = (char)('0' + key % 10); while ((key /= 10) && digits < sizeof text);
    for (at = 0; at < digits; ++at) out->utf8[at] = text[digits - 1 - at];
    out->utf8[digits] = 0;
}

/* An option's caption as a number in hundredths ("+4", "-28.5", " 0"), or NOT_A_NUMBER when its
 * caption is anything else. An option with only a description (a scale) is its step's name. */
static int option_number(const struct menu_table *table, unsigned int raw)
{
    const uint32_t caption = word(table, raw, VALUE_WORD);
    struct FM_Text text;
    const char *at;
    int sign = 1, whole = 0, hundredths = 0, digits = 0, scale = 10, point = 0;
    if (!caption) {
        if (word(table, raw, ICON_WORD) || !word(table, raw, DESCRIPTION_WORD) || table->rows[raw].key >= 100000u)
            return NOT_A_NUMBER;
        step_caption(table, raw, table->rows[raw].key, &text);
    } else {
        FM_StockMenu_xp4Text(&text, caption);
    }
    for (at = text.utf8; *at == ' '; ++at) {}
    if (*at == '+' || *at == '-') sign = *at++ == '-' ? -1 : 1;
    for (; *at; ++at) {
        if (*at == '.' && !point) { point = 1; continue; }
        if (*at < '0' || *at > '9' || digits > 6) return NOT_A_NUMBER;
        ++digits;
        if (!point) whole = whole * 10 + (*at - '0');
        else if (scale) { hundredths += (*at - '0') * scale; scale /= 10; }
    }
    return digits ? sign * (whole * 100 + hundredths) : NOT_A_NUMBER;
}

/* The option table a row's child names, or null for a command. */
static const struct menu_table *setting_of(const struct menu_table *table, unsigned int raw)
{
    struct FM_StockMenuXp4OwnRow own;
    FM_StockMenu_xp4ReadOwn(table, raw, &own);
    return own.options ? own.options : FM_StockMenu_xp4Table(table->rows[raw].child);
}

/* The row whose value is read or applied, where the body reads some itself. */
static struct {
    const struct menu_table *table;
    unsigned int raw;
} opened;

/* Values that each lead to a page of settings, or one of them (AF-C CUSTOM SETTINGS). */
static int page_picker(const struct menu_table *setting)
{
    return setting->property == PAGE_PICKER_PROPERTY || FM_StockMenu_xp4PagedKey(setting->property) >= 0;
}

/* The table row `raw` of an option table stands for: an uncaptioned group's (FILM SIMULATION's ACROS), or in
 * one of the body's grouped lists the settings a captioned row opens, when it has any (MF ASSIST's STANDARD
 * has none and is an option itself). */
static const struct menu_table *group_of(const struct menu_table *setting, unsigned int raw)
{
    const struct menu_table *group;
    if (page_picker(setting)) return 0;
    if (!FM_StockMenu_xp4GroupedList(setting->property))
        return word(setting, raw, VALUE_WORD) ? 0 : setting_of(setting, raw);
    group = setting_of(setting, raw);
    return group && group->rows && group->rows[0].key != (unsigned int)XPP_MENU_ROW_END ? group : 0;
}

/* A button's value is read and applied with its row open in stock's bytes: L1 to R4's holds the row's
 * key, the Fn list's what stock's own Fn list stores there, word 0 of the row's record in the list's
 * conversion table (X-T3 5.11: Fn1 to T-Fn1, keys 1 to 7, are buttons 0 to 6, T-Fn2 to R-DIAL, keys 9
 * to 14, buttons 7 to 12). */
struct open_buttons {
    unsigned char row, fn;
};

static struct open_buttons buttons(void)
{
    return (struct open_buttons){menu_function_button, *XPP_UI_INFO_FN_INDEX};
}

/* The pass that reads now (FM_StockMenu_xp4ReadingPass), 0 for none. */
static uint32_t reading_pass(void)
{
    return FM_StockMenu_xp4ReadingPass ? FM_StockMenu_xp4ReadingPass() : 0;
}

/* Stock's answers of the pass that reads now, by the property and key asked for. Every one is dropped
 * when another pass reads, when the menu tree's revision advances (an apply, a preview, a mod's
 * change) and when another button's row is open, which the answers for a button's functions follow.
 * An answer whose place holds another's is asked again. */
enum { ANSWERS = 128, ANSWER_NONE = 0, ANSWER_PLAIN, ANSWER_LIKED };
static struct {
    uint32_t pass;
    FM_MenuRevision revision;
    struct open_buttons open;
    struct {
        uint32_t key;
        uint16_t property;
        unsigned char answer, kept; /* kept: ANSWER_*, for the key itself or for its like key */
    } of[ANSWERS];
} answers;

/* The answers of earlier passes. A menu page that opens asks about every row it lists, some 150 questions of some
 * 60,000 instructions each on an X-T4, though it shows eight: while FM_StockMenu_xp4AnswersKept is on, a question asked
 * before answers as it did then, and is owed. FM_StockMenu_xp4AnswersCheck asks what is owed once the page is on the
 * screen, and has the menu read again when an answer changed. They hold for one state of the camera (REC or PLAY,
 * STILL or MOVIE). A menu in which a setting was applied asks everything until it opens again. */
enum { EARLIER = 512, EARLIER_TRIES = 8 };
extern volatile unsigned char input_record_mode;
static struct {
    uint32_t key;
    uint16_t property;
    unsigned char answer, kept, owed;
} earlier[EARLIER];
static unsigned char earlier_wanted, earlier_changed;
static unsigned char earlier_applied; /* a setting was applied since the menu opened: other rows follow it at once */
static unsigned int earlier_state;
static uint32_t earlier_pass; /* the pass that opened a page: its rows count their options by earlier answers too */
static volatile unsigned int earlier_owed; /* how many are owed; the display's interrupt reads it */

/* The place of a question among the earlier answers. Without one: a place to keep it in, which owes nothing, or -1. */
static int earlier_place(unsigned int property, unsigned int key, unsigned char kept)
{
    const unsigned int state = 1u + input_record_mode * 256u + (FM_StockMenu_xp4Recording() ? 65536u : 0u);
    unsigned int tries;
    int place = -1;
    if (state != earlier_state) {
        memset(earlier, 0, sizeof earlier);
        earlier_state = state;
        earlier_owed = 0;
        earlier_changed = 0;
    }
    for (tries = 0; tries < EARLIER_TRIES; ++tries) {
        const unsigned int at = (key + property * 7u + tries) % EARLIER;
        if (earlier[at].kept == kept && earlier[at].key == key && earlier[at].property == property) return (int)at;
        if (!earlier[at].owed && (place < 0 || (earlier[place].kept && !earlier[at].kept))) place = (int)at;
    }
    return place;
}

static void earlier_keep(unsigned int property, unsigned int key, unsigned char kept, int answer)
{
    const int at = earlier_place(property, key, kept);
    if (at < 0) return;
    if (earlier[at].owed) {
        /* Asked after all: what was read from the owed answer is read again when it was another. */
        if (earlier[at].answer != answer) earlier_changed = 1;
        earlier[at].owed = 0;
        --earlier_owed;
    }
    earlier[at].key = key;
    earlier[at].property = (uint16_t)property;
    earlier[at].answer = (unsigned char)answer;
    earlier[at].kept = kept;
}

/* Stock's dependency check of `property`'s row `key`; with `liked`, of the key a mod's extra key
 * stands on. */
static int dependency(unsigned int property, unsigned int key, int liked)
{
    const uint32_t pass = reading_pass();
    const unsigned char kept = liked ? ANSWER_LIKED : ANSWER_PLAIN;
    const unsigned int at = (key + property * 7u) % ANSWERS;
    int answer;
    if (FM_StockMenu_xp4Unchecked(property)) return 0;
    if (pass) {
        const FM_MenuRevision revision = FM_Menu_revision();
        const struct open_buttons open = buttons();
        if (answers.pass != pass || answers.revision != revision || answers.open.row != open.row ||
            answers.open.fn != open.fn) {
            memset(&answers, 0, sizeof answers);
            answers.pass = pass;
            answers.revision = revision;
            answers.open = open;
        }
        if (answers.of[at].kept == kept && answers.of[at].key == key && answers.of[at].property == property)
            return answers.of[at].answer;
        if (earlier_wanted) {
            const int was = earlier_place(property, key, kept);
            if (was >= 0 && earlier[was].kept == kept && earlier[was].key == key && earlier[was].property == property) {
                if (!earlier[was].owed) ++earlier_owed;
                earlier[was].owed = 1;
                return earlier[was].answer;
            }
        }
    }
    answer = menucom_request(property, liked ? like_key(property, key) : key);
    if (pass && property <= UINT16_MAX && answer >= 0 && answer <= UINT8_MAX) {
        answers.of[at].key = key;
        answers.of[at].property = (uint16_t)property;
        answers.of[at].answer = (unsigned char)answer;
        answers.of[at].kept = kept;
        if (property != BUTTON_PROPERTY && property != FN_PROPERTY) earlier_keep(property, key, kept, answer);
    }
    return answer;
}

int FM_StockMenu_xp4RowAnswer(unsigned int property, unsigned int key)
{
    return dependency(property, key, 0);
}

/* Before and after an apply: what it follows and what it changes is read as stock holds it. */
static void forget_answers(void)
{
    answers.pass = 0;
    earlier_applied = 1;
    if (FM_StockMenu_xp4AnswersForgotten) FM_StockMenu_xp4AnswersForgotten();
}

static int hidden(const struct menu_table *setting, const struct option *option)
{
    return dependency(option->property, option->stock_key, 1) == MENUCOM_HIDDEN ||
        (option->grouped && dependency(setting->property, option->group, 0) == MENUCOM_HIDDEN);
}

/* Stock's answer on one option takes some thousand instructions, and a menu page has some hundred
 * options, so a walk asks what it needs: about each option, about each until one is listed (is there
 * any), or about none, for a visitor that asks about the options it takes itself. */
enum asking { ASK_EACH, ASK_UNTIL_LISTED, ASK_NONE };
static int asks(enum asking asking, unsigned int listed)
{
    return asking == ASK_EACH || (asking == ASK_UNTIL_LISTED && !listed);
}

/* Walk `setting`'s options in order from `from` (the first when null),
 * handing each to `visit` (when given) until it answers nonzero. Returns the
 * options walked, those before `from` included, or -1 when the setting has
 * no action: an option without caption, description or artwork, a key out
 * of range, or rows that do not end within MAX_OPTIONS. Options stock hides
 * (MENUCOM_HIDDEN) are left out, as `asking` says. */
static int options_from(const struct menu_table *setting, const struct walk_from *from, enum asking asking,
                        int (*visit)(const struct option *, void *), void *context)
{
    unsigned int raw = from ? from->raw : 0, first_inner = from ? from->inner : 0;
    unsigned int count = from ? (unsigned int)from->count : 0;
    for (; raw < MAX_OPTIONS && setting->rows[raw].key != (unsigned int)XPP_MENU_ROW_END; ++raw, first_inner = 0) {
        unsigned int key = setting->rows[raw].key, inner;
        const struct menu_table *group = group_of(setting, raw);
        struct option option;
        if (!group) {
            if (!shown(setting, raw) && key < 0x40000000u &&
                dependency(setting->property, key, 0) == MENUCOM_HIDDEN)
                continue; /* a row stock keeps empty and hides (DYNAMIC RANGE's AUTO in the movie position) */
            if (!shown(setting, raw) || key >= 0x40000000u) return -1;
            option = (struct option){setting, raw, key, setting->property, key, 0, 0, raw};
            if (asks(asking, count) && hidden(setting, &option)) continue;
            ++count;
            if (visit && visit(&option, context)) return (int)count;
            continue;
        }
        if (key > 0x3fffu) return -1;
        for (inner = first_inner;
             inner < MAX_OPTIONS && group->rows[inner].key != (unsigned int)XPP_MENU_ROW_END; ++inner) {
            unsigned int inner_key = group->rows[inner].key;
            if (!shown(group, inner) || inner_key > 0xffffu) return -1;
            option = (struct option){group, inner, FM_STOCK_ACTION_NESTED_KEY(key, inner_key), group->property,
                                     inner_key, key, 1, raw};
            if (asks(asking, count) && hidden(setting, &option)) continue;
            ++count;
            if (visit && visit(&option, context)) return (int)count;
        }
        if (inner == MAX_OPTIONS) return -1;
    }
    return raw == MAX_OPTIONS ? -1 : (int)count;
}

static int options(const struct menu_table *setting, int (*visit)(const struct option *, void *),
                   void *context)
{
    return options_from(setting, 0, ASK_EACH, visit, context);
}

/* A picker reads a value's options one after another, each read naming the
 * value again: the last count and the last option read are kept, for the
 * menu tree's revision, so a list of n options costs n steps and not n
 * squared. The rows the count ended at must still end there. A pass counts
 * again: stock can hide an option without the revision telling. */
static struct {
    const struct menu_table *setting;
    FM_MenuRevision revision;
    uint32_t pass;
    unsigned int end;
    int count;
    unsigned char range;      /* every option is a number */
    unsigned char descending; /* stock lists them from the highest down */
} counted;
static struct {
    const struct menu_table *setting;
    FM_MenuRevision revision;
    uint32_t pass;
    int index;
    struct walk_from next;
} read_last;

/* What was read in pass `pass` still counts in the one that reads now; outside a pass the last does. */
static int same_pass(uint32_t pass)
{
    const uint32_t now = reading_pass();
    return !now || now == pass;
}

/* Visitor: is every option a number, each further from the first in one direction (a scale, not
 * two axes listed one after the other), and where do they start and end. Runs in the same walk
 * that counts the options so option_count never walks a table twice. */
struct numbers {
    int first, last, seen, direction, not_range;
};

static int visit_number(const struct option *option, void *context)
{
    struct numbers *numbers = context;
    int number, direction;
    if (numbers->not_range) return 0;
    number = option->grouped ? NOT_A_NUMBER : option_number(option->table, option->raw);
    if (number == NOT_A_NUMBER) {
        numbers->not_range = 1;
        return 0;
    }
    if (numbers->seen) {
        direction = number > numbers->last ? 1 : number < numbers->last ? -1 : 0;
        if (!direction || (numbers->direction && direction != numbers->direction)) {
            numbers->not_range = 1;
            return 0;
        }
        numbers->direction = direction;
    } else {
        numbers->first = number;
    }
    ++numbers->seen;
    numbers->last = number;
    return 0;
}

static int option_count(const struct menu_table *setting)
{
    const FM_MenuRevision revision = FM_Menu_revision();
    struct numbers numbers = {0, 0, 0, 0, setting->property == BUTTON_PROPERTY || setting->property == FN_PROPERTY ||
        page_picker(setting)};
    unsigned int end;
    if (counted.setting == setting && counted.revision == revision && same_pass(counted.pass) &&
        setting->rows[counted.end].key == (unsigned int)XPP_MENU_ROW_END &&
        (!counted.end || setting->rows[counted.end - 1u].key != (unsigned int)XPP_MENU_ROW_END))
        return counted.count;
    counted.setting = 0;
    const unsigned char wanted = earlier_wanted;
    if (earlier_pass && earlier_pass == reading_pass() && !earlier_applied) earlier_wanted = 1;
    const int count = options(setting, visit_number, &numbers);
    earlier_wanted = wanted;
    if (count < 0) return count;
    for (end = 0; setting->rows[end].key != (unsigned int)XPP_MENU_ROW_END; ++end) {}
    counted.setting = setting;
    counted.revision = revision;
    counted.pass = reading_pass();
    counted.end = end;
    counted.count = count;
    counted.range = count >= RANGE_MINIMUM && !numbers.not_range && numbers.seen == count;
    counted.descending = counted.range && numbers.first > numbers.last;
    return count;
}

static struct {
    const struct menu_table *setting;
    FM_MenuRevision revision;
    uint32_t pass;
    int any;
} last;

/* Nonzero when option_count(setting) is above zero, for a menu row that shows no option: asks stock
 * only until one option is listed. The last answer is kept while its pass reads. */
static int has_option(const struct menu_table *setting)
{
    const FM_MenuRevision revision = FM_Menu_revision();
    const uint32_t pass = reading_pass();
    if (pass && last.setting == setting && last.pass == pass && last.revision == revision) return last.any;
    last.any = options_from(setting, 0, ASK_UNTIL_LISTED, 0, 0) > 0;
    last.setting = setting;
    last.pass = pass;
    last.revision = revision;
    return last.any;
}

void FM_StockMenu_xp4AnswersKept(int on)
{
    earlier_wanted = on && !earlier_applied;
    earlier_pass = on ? 0 : reading_pass();
    /* What was counted from earlier answers is not kept as the pass's own. */
    last.setting = counted.setting = read_last.setting = 0;
}

void FM_StockMenu_xp4AnswersOpening(void) { earlier_applied = 0; }

int FM_StockMenu_xp4AnswersOwed(void) { return earlier_owed || earlier_changed; }

int FM_StockMenu_xp4AnswersCheck(void)
{
    unsigned int at;
    for (at = 0; at < EARLIER && earlier_owed; ++at) {
        const unsigned int property = earlier[at].property, key = earlier[at].key;
        int answer;
        if (!earlier[at].owed) continue;
        answer = menucom_request(property, earlier[at].kept == ANSWER_LIKED ? like_key(property, key) : key);
        if (earlier[at].answer != answer) earlier_changed = 1;
        /* An answer that is none is not kept. */
        earlier[at].kept = answer >= 0 && answer <= UINT8_MAX ? earlier[at].kept : ANSWER_NONE;
        earlier[at].answer = (unsigned char)answer;
        earlier[at].owed = 0;
        --earlier_owed;
    }
    if (!earlier_changed) return 0;
    earlier_changed = 0;
    FM_MenuChanged_emit();
    return 1;
}

/* Option `index` as the action lists it, by its place in stock's rows: a range stock lists from
 * its highest step is listed from the lowest. Valid after option_count for the same setting. */
static int stock_place(const struct menu_table *setting, int count, int index)
{
    return counted.setting == setting && counted.descending ? count - 1 - index : index;
}

/* Visitors: the option at a place, the option with a key, and the option
 * stock holds. */
struct at_place {
    int wanted, seen;
    struct option found;
};

static int visit_place(const struct option *option, void *context)
{
    struct at_place *place = context;
    if (place->seen++ != place->wanted) return 0;
    place->found = *option;
    return 1;
}

struct with_key {
    uint32_t key;
    int hit;
    struct option found;
};

static int visit_key(const struct option *option, void *context)
{
    struct with_key *with = context;
    if (option->key != with->key) return 0;
    with->hit = 1;
    with->found = *option;
    return 1;
}

struct held {
    const struct menu_table *setting;
    unsigned int value;
    int grouped, by_row; /* by_row: the setting reads back the group's row, never an option's key */
    uint32_t key;
    struct option found;
};

/* A grouped option's setting reads back its group's row key or the option's own flat key: X-T3
 * 5.11's FILM SIMULATION (0x2fc) reads 0x11 once ACROS (0x2fd = 0x11) is chosen, the flat keys its Q
 * table lists (lib/menu-stock-choices/film-xt3/menu_tables.json). The child's own property tells
 * the groups apart. */
static int visit_held(const struct option *option, void *context)
{
    struct held *held = context;
    if (option->grouped != held->grouped) return 0;
    if (!option->grouped ? option->key != held->value :
        (option->group != held->value && (held->by_row || option->stock_key != held->value)) ||
        setp_effective_get(option->property) != option->stock_key)
        return 0;
    if (hidden(held->setting, option)) return 0; /* a direct option too, not only a grouped one */
    held->key = option->key;
    held->found = *option;
    return 1;
}

/* Nonzero when `setting` lists options an action may read and apply: a setting's own table, and not
 * one only stock's menu can run. EDIT/SAVE QUICK MENU's rows are the Q slots, all opening one table of
 * functions (X-T3 property 0x241), while stock keeps slot n's function in property 0x241 + n: applied
 * as one value, a function would be written to whichever slot stock reads back. The Q menu's own
 * editor, or stock's, sets the slots. */
static int has_options(const struct menu_table *setting)
{
    return setting->property && setting->property != GROUP_PROPERTY && !FM_StockMenu_xp4StockRuns(setting);
}

/* The row an action id names and its option table: 1 for a value (setting
 * set), 1 for a command (setting null), 0 for anything with no action. */
static int row_action(FM_ActionId id, const struct menu_table **table, unsigned int *raw,
                      const struct menu_table **setting)
{
    *table = FM_StockMenu_xp4Row(id, raw);
    if (!*table || (*table)->rows[*raw].key >= MOD_ROW_KEY) return 0;
    *setting = setting_of(*table, *raw);
    return !*setting || has_options(*setting);
}

static int resolve(FM_ActionId id, const struct menu_table **table, unsigned int *raw,
                   const struct menu_table **setting, int *count)
{
    *count = 0;
    return row_action(id, table, raw, setting) && (!*setting || (*count = option_count(*setting)) > 0);
}

/* The same without the count, for a row that only shows whether it has an action. */
static int resolves(FM_ActionId id, const struct menu_table **table, unsigned int *raw)
{
    const struct menu_table *setting;
    return row_action(id, table, raw, &setting) && (!setting || has_option(setting));
}

/* The table and row of a mod's command row: lib/menu/xpp's action row, which it runs itself; or of one the body runs. */
static const struct menu_table *mod_command(FM_ActionId id, unsigned int *raw)
{
    const struct menu_table *table = FM_StockMenu_xp4Row(id, raw);
    const unsigned int key = table ? table->rows[*raw].key : 0;
    struct FM_StockMenuXp4OwnRow own;
    if (table && key < MOD_ROW_KEY) {
        FM_StockMenu_xp4ReadOwn(table, *raw, &own);
        return own.command && FM_StockMenu_xp4OwnRun ? table : 0;
    }
    return key >= MOD_ROW_KEY && xpp_menu_row_is_action && xpp_menu_row_is_action(key) ? table : 0;
}

int FM_StockMenu_xp4ModCommand(FM_ActionId id)
{
    unsigned int raw;
    return mod_command(id, &raw) != 0;
}

/* A mod's value row: its table and row, its values, and its entry's property (0 for any other id). A
 * catalog that turns pages (RECIPES' PREV and NEXT) is one: those options say they keep the list open. */
static unsigned int mod_value(FM_ActionId id, const struct menu_table **table, unsigned int *raw,
                              unsigned int *values)
{
    unsigned int property;
    *table = FM_StockMenu_xp4Row(id, raw);
    property = *table ? FM_StockMenu_xp4ModValue(*table, *raw) : 0;
    if (!property || !xpp_menu_property_label || !xpp_menu_property_allowed || !xpp_menu_property_choose ||
        !xpp_menu_property_keeps_open)
        return 0;
    *values = xpp_menu_property_values(property);
    return property;
}

static const char *mod_label(unsigned int property, unsigned int index)
{
    const char *label = xpp_menu_property_label(property, index);
    return label ? label : "";
}

static void append_text(struct FM_Text *out, const char *text)
{
    unsigned int at = (unsigned int)strlen(out->utf8);
    while (*text && at + 1 < sizeof out->utf8) out->utf8[at++] = *text++;
    out->utf8[at] = 0;
}

static void copy_text(struct FM_Text *out, const char *text)
{
    out->resource = 0;
    out->utf8[0] = 0;
    append_text(out, text);
}

/* A mod's value: its declaration's values by index, OFF and ON a toggle. */
static enum FM_Result get_mod_value(const struct menu_table *table, unsigned int raw, unsigned int property,
                                    unsigned int values, struct FM_Action *out)
{
    const unsigned int held = setp_effective_get(property);
    memset(out, 0, sizeof *out);
    out->kind = values == 2 && !strcmp(mod_label(property, 0), "OFF") && !strcmp(mod_label(property, 1), "ON") ?
        FM_ActionKind_TOGGLE : FM_ActionKind_CHOICE;
    out->enabled = FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED;
    out->count = (int)values;
    out->current = held < values ? held : FM_ACTION_NONE;
    FM_StockMenu_xp4Text(&out->label, FM_StockMenu_xp4RowCaption(table, raw));
    return FM_Result_DONE;
}

static void put_buttons(struct open_buttons was)
{
    opened.table = 0;
    if (menu_function_button != was.row) menu_function_button = was.row;
    if (*XPP_UI_INFO_FN_INDEX != was.fn) *XPP_UI_INFO_FN_INDEX = was.fn;
}

static void open_button(const struct menu_table *table, unsigned int raw, const struct menu_table *setting)
{
    if (!setting) return;
    opened.table = table;
    opened.raw = raw;
    if (setting->property == BUTTON_PROPERTY)
        menu_function_button = (unsigned char)table->rows[raw].key;
    else if (setting->property == FN_PROPERTY)
        *XPP_UI_INFO_FN_INDEX = (unsigned char)conv_lookup(table->property, table->rows[raw].key, 0, 1);
}

/* The row stock's own list shows for `property`: a stored value that names no row (an ISO AUTO profile
 * is kept as another code of its conversion table) reads back through it. */
static unsigned int shown_key(unsigned int table, unsigned int property)
{
    return menu_shown_value(1u, 1u, table, property);
}

/* The option the setting holds: a mod's extra key while its choice holds one that the list shows,
 * else the option stock holds: a direct key, else a grouped key under its group's key.
 * FM_ACTION_NONE when none of them is listed. */
static uint32_t current_option(const struct menu_table *setting, struct option *found)
{
    struct held held = {setting, setp_effective_get(setting->property), 0,
        FM_StockMenu_xp4GroupedList(setting->property), FM_ACTION_NONE, {0}};
    unsigned int extra;
    if (opened.table) {
        struct FM_StockMenuXp4OwnRow own;
        FM_StockMenu_xp4ReadOwn(opened.table, opened.raw, &own);
        if (own.has_key) {
            held.value = own.key;
            options_from(setting, 0, ASK_NONE, visit_held, &held);
            if (held.key != FM_ACTION_NONE && found) *found = held.found;
            return held.key;
        }
    }
    if (xpp_menu_stock_extra && xpp_menu_stock_extra(setting->property, &extra)) {
        const unsigned int stock = held.value;
        held.value = extra;
        options_from(setting, 0, ASK_NONE, visit_held, &held);
        if (held.key != FM_ACTION_NONE) {
            if (found) *found = held.found;
            return held.key;
        }
        held.value = stock;
    }
    options_from(setting, 0, ASK_NONE, visit_held, &held);
    if (held.key == FM_ACTION_NONE) {
        held.grouped = 1;
        options_from(setting, 0, ASK_NONE, visit_held, &held);
    }
    if (held.key == FM_ACTION_NONE) {
        held.grouped = 0;
        held.value = shown_key(setting->index, setting->property);
        options_from(setting, 0, ASK_NONE, visit_held, &held);
    }
    if (held.key != FM_ACTION_NONE && found) *found = held.found;
    return held.key;
}

static uint32_t current(const struct menu_table *setting)
{
    return current_option(setting, 0);
}

static int allowed(const struct menu_table *setting, const struct option *option)
{
    return dependency(option->property, option->stock_key, 1) < MENUCOM_DISABLED &&
        (!option->grouped || dependency(setting->property, option->group, 0) < MENUCOM_DISABLED);
}

static enum FM_Result get(void *self, FM_ActionId id, struct FM_Action *out)
{
    const struct menu_table *table, *setting;
    unsigned int raw;
    const struct open_buttons was = buttons();
    int count;
    unsigned int property, values;
    (void)self;
    if ((property = mod_value(id, &table, &raw, &values)) != 0)
        return get_mod_value(table, raw, property, values, out);
    if ((table = mod_command(id, &raw)) != 0) {
        memset(out, 0, sizeof *out);
        out->kind = FM_ActionKind_COMMAND;
        out->enabled = FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED;
        out->current = FM_ACTION_NONE;
        FM_StockMenu_xp4Text(&out->label, FM_StockMenu_xp4RowCaption(table, raw));
        return FM_Result_DONE;
    }
    if (!resolve(id, &table, &raw, &setting, &count)) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->kind = !setting ? FM_ActionKind_COMMAND :
        toggles(setting, count) ? FM_ActionKind_TOGGLE :
        counted.setting == setting && counted.range ? FM_ActionKind_RANGE : FM_ActionKind_CHOICE;
    out->enabled = FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED;
    out->count = count;
    open_button(table, raw, setting);
    out->current = setting ? current(setting) : FM_ACTION_NONE;
    put_buttons(was);
    FM_StockMenu_xp4RowLabel(table, raw, &out->label);
    return FM_Result_DONE;
}

/* Fast static check: nonzero if any option in `setting` (or its grouped child tables)
 * carries a stock icon badge in word 1. Runs purely on table RAM with zero menucom calls. */
static int setting_has_badge(const struct menu_table *setting)
{
    unsigned int raw, inner;
    for (raw = 0; raw < MAX_OPTIONS && setting->rows[raw].key != (unsigned int)XPP_MENU_ROW_END; ++raw) {
        const struct menu_table *group;
        if (word(setting, raw, ROW_WORD) >= STOCK_ICON_ID) return 1;
        group = group_of(setting, raw);
        if (!group) continue;
        for (inner = 0; inner < MAX_OPTIONS && group->rows[inner].key != (unsigned int)XPP_MENU_ROW_END; ++inner)
            if (word(group, inner, ROW_WORD) >= STOCK_ICON_ID) return 1;
    }
    return 0;
}

uint32_t FM_StockMenu_xp4HeldBadgeRow(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *setting;
    struct option found = {0};
    const struct open_buttons was = buttons();
    uint32_t key, badge;
    if (!table || table->rows[raw].key >= MOD_ROW_KEY) return 0;
    setting = setting_of(table, raw);
    if (!setting || !has_options(setting) || FM_StockMenu_xp4GroupedList(setting->property) ||
        !setting_has_badge(setting)) return 0;
    if (!has_option(setting)) return 0;
    open_button(table, raw, setting);
    key = current_option(setting, &found);
    put_buttons(was);
    if (key == FM_ACTION_NONE) return 0;
    /* A group's rows (ACROS's, MONOCHROME's) carry no badge of their own: the group's row draws it, as
     * lib/focal/xpp-menu-model reads stock's film rows. */
    badge = word(found.table, found.raw, ROW_WORD);
    if (!badge && found.grouped) badge = word(setting, found.outer, ROW_WORD);
    return badge >= STOCK_ICON_ID ? badge : 0;
}

uint32_t FM_StockMenu_xp4HeldBadge(FM_ActionId id)
{
    unsigned int raw;
    const struct menu_table *table = FM_StockMenu_xp4Row(id, &raw);
    return table ? FM_StockMenu_xp4HeldBadgeRow(table, raw) : 0;
}

int FM_StockMenu_xp4HasAction(FM_ActionId id)
{
    const struct menu_table *table;
    unsigned int raw, values;
    if (mod_value(id, &table, &raw, &values) || mod_command(id, &raw)) return 1;
    return resolves(id, &table, &raw);
}

/* An option's words beyond stock's own: a check box reads ON (key 0) and OFF; the body names an option stock draws
 * without words (AF-C CUSTOM SETTINGS' sets); and in one of the body's grouped lists the row that opens the
 * option's list stands before it, by the body's name for it or as stock's row names it (MF ASSIST: "FOCUS
 * PEAK WHITE(LOW)"). */
static void name_option(const struct menu_table *setting, const struct option *option, struct FM_Text *out)
{
    const char *name = FM_StockMenu_xp4CheckBox(option->property) ? option->stock_key ? "OFF" : "ON" :
        FM_StockMenu_xp4OptionName(option->property, option->stock_key);
    if (name) copy_text(out, name);
    if (option->grouped && FM_StockMenu_xp4GroupedList(setting->property)) {
        const struct FM_Text own = *out;
        const uint32_t row = word(setting, option->outer, ROW_WORD);
        name = FM_StockMenu_xp4OptionName(setting->property, setting->rows[option->outer].key);
        if (name && !name[0]) return; /* the option's own words say enough: EVF BRIGHTNESS's levels beside AUTO */
        if (name) copy_text(out, name);
        else FM_StockMenu_xp4Text(out, row && row < STOCK_ICON_ID ? row : word(setting, option->outer, VALUE_WORD));
        if (out->utf8[0]) append_text(out, " ");
        append_text(out, own.utf8);
        out->resource = 0;
    }
}

static enum FM_Result get_option(void *self, FM_ActionId id, int listed, struct FM_ActionOption *out)
{
    const struct menu_table *table, *setting;
    struct at_place place = {0, 0, {0}};
    const struct option *option = &place.found;
    unsigned int raw;
    const struct open_buttons was = buttons();
    int count, index;
    unsigned int property, values;
    uint32_t caption;
    (void)self;
    if ((property = mod_value(id, &table, &raw, &values)) != 0) {
        if (listed < 0 || (unsigned int)listed >= values) return FM_Result_REJECTED;
        memset(out, 0, sizeof *out);
        out->key = (uint32_t)listed;
        copy_text(&out->caption, mod_label(property, (unsigned int)listed));
        out->allowed = xpp_menu_property_allowed(property, (unsigned int)listed) != 0;
        out->keeps_open = xpp_menu_property_keeps_open(property, (unsigned int)listed) != 0;
        return FM_Result_DONE;
    }
    if (!resolve(id, &table, &raw, &setting, &count) || !setting || listed < 0 || listed >= count)
        return FM_Result_REJECTED;
    index = place.wanted = stock_place(setting, count, listed);
    {
        /* The option after the last one read starts where that one ended. */
        const int resume = read_last.setting == setting && read_last.revision == FM_Menu_revision() &&
            same_pass(read_last.pass) && read_last.index + 1 == index;
        place.seen = resume ? index : 0;
        if (options_from(setting, resume ? &read_last.next : 0, ASK_EACH, visit_place, &place) != index + 1) {
            read_last.setting = 0;
            return FM_Result_REJECTED;
        }
        read_last.setting = setting;
        read_last.revision = FM_Menu_revision();
        read_last.pass = reading_pass();
        read_last.index = index;
        read_last.next = option->grouped ?
            (struct walk_from){option->outer, option->raw + 1u, index + 1} :
            (struct walk_from){option->raw + 1u, 0, index + 1};
    }
    memset(out, 0, sizeof *out);
    out->key = option->key;
    if (!option->grouped) {
        FM_MenuId page = FM_StockMenu_xp4OptionPage(option->table, option->raw);
        if (page != FM_MENU_NONE) out->opens = page;
    }
    caption = word(option->table, option->raw, VALUE_WORD);
    out->description.resource = word(option->table, option->raw, DESCRIPTION_WORD);
    if (!caption && !out->description.resource && word(option->table, option->raw, ROW_WORD) &&
        word(option->table, option->raw, ROW_WORD) < STOCK_ICON_ID && word(option->table, option->raw, ICON_WORD)) {
        /* An option stock names by a picture of its place (AREA SETTING's zones on the map): what its row reads. */
        FM_StockMenu_xp4Text(&out->caption, word(option->table, option->raw, ROW_WORD));
        goto named;
    }
    if (caption >= STOCK_ICON_ID) {
        /* A caption that is a stock icon (F-Log/HLG RECORDING, the 4K and FULL HD outputs, the
         * BKT steps): the option is drawn by that icon, as stock's own list draws it. */
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = caption;
    } else {
        FM_StockMenu_xp4Text(&out->caption, caption);
        /* The body may name a captioned option itself (a custom setting's name). */
        if (caption && FM_StockMenu_xp4OptionText)
            (void)FM_StockMenu_xp4OptionText(option->property, option->stock_key, out->caption.utf8,
                                             sizeof out->caption.utf8);
    }
    if (out->artwork.kind == FM_IconKind_NONE && word(option->table, option->raw, ICON_WORD)) {
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = word(option->table, option->raw, ICON_WORD);
    } else if (out->artwork.kind == FM_IconKind_NONE && option->grouped && word(setting, option->outer, ICON_WORD)) {
        /* A group's rows (ACROS's) carry no icon of their own: the group's row draws them. */
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = word(setting, option->outer, ICON_WORD);
    } else if (out->artwork.kind == FM_IconKind_NONE && !caption) {
        /* A value with only a description: a scale's step, named as stock's row names it. */
        step_caption(option->table, option->raw, option->stock_key, &out->caption);
    }
named:
    name_option(setting, option, &out->caption);
    open_button(table, raw, setting);
    out->allowed = allowed(setting, option);
    put_buttons(was);
    return FM_Result_DONE;
}


/* An allowed option of an enabled value, in the REC UI mode, once one of
 * stock's dependency tests passes (level 3 also publishes it). Stock's menu
 * session flag is up for the length of the apply, as in its own menu. */
/* What tests read: the last apply, by the check it stopped at (FM_STOCK_APPLY_*), with stock's
 * admission, reason and completion for one stock refused. */
volatile struct FM_StockMenuXp4ApplyRecord FM_StockMenu_xp4ApplyRecord;

/* A change made to a setting is announced once it can be read: the menu tree's revision advances and
 * whatever shows the rows reads their values and states again. The declared actions' provider does the
 * same after each apply. */
static enum FM_Result committed(enum FM_Result result)
{
    forget_answers();
    if (result == FM_Result_DONE) FM_MenuChanged_emit();
    return result;
}

/* A mod's own apply (a value chosen through its declaration, a command run) may change what its pages
 * list: a row's visible(), a title, a catalog's rows. Their rows are built again before the change is
 * announced, so what reads them next sees the new rows. */
static enum FM_Result committed_mod(enum FM_Result result)
{
    if (result == FM_Result_DONE && xpp_menu_pages_refresh) (void)xpp_menu_pages_refresh();
    return committed(result);
}

/* What the body does after stock holds the new value. */
static void applied(unsigned int property)
{
    forget_answers();
    if (FM_StockMenu_xp4Applied) FM_StockMenu_xp4Applied(property);
}

static enum FM_Result commit_option(FM_ActionId id, uint32_t key)
{
    const struct menu_table *table, *setting;
    struct with_key with = {key, 0, {0}};
    unsigned int raw;
    const struct open_buttons was = buttons();
    int count;
    volatile struct FM_StockMenuXp4ApplyRecord *record = &FM_StockMenu_xp4ApplyRecord;
    record->action = id;
    record->key = key;
    record->admission = record->reason = record->completion = 0;
    record->stage = FM_STOCK_APPLY_NO_ACTION;
    forget_answers();
    if (!resolve(id, &table, &raw, &setting, &count) || !setting) return FM_Result_REJECTED;
    record->stage = FM_STOCK_APPLY_ROW_OFF;
    if (FM_StockMenu_xp4RowStatus(table, raw) != FM_MenuStatus_ENABLED) return FM_Result_REJECTED;
    record->stage = FM_STOCK_APPLY_NOT_REC;
    if (!FM_StockMenu_xp4Recording()) return FM_Result_REJECTED;
    open_button(table, raw, setting);
    options(setting, visit_key, &with);
    record->stage = FM_STOCK_APPLY_NOT_OFFERED;
    if (!with.hit || !allowed(setting, &with.found)) goto refused;
    record->stage = FM_STOCK_APPLY_STOCK;
    const struct option *selected = &with.found;
    const unsigned int liked = like_key(selected->property, selected->stock_key);
    /* The shared property's button as a row key: what the stock apply keeps its refusals by. */
    const unsigned int button = setting->property == BUTTON_PROPERTY || setting->property == FN_PROPERTY ?
        table->rows[raw].key : 0;
    struct FM_SettingRef ref;
    const enum FM_StockMenuXp4Own own = FM_StockMenu_xp4OwnApply ?
        FM_StockMenu_xp4OwnApply(id, selected->property, selected->stock_key) : FM_STOCK_MENU_NOT_OWN;
    if (own == FM_STOCK_MENU_OWN_REFUSED) goto refused;
    if (own == FM_STOCK_MENU_OWN_DONE) {
        record->stage = FM_STOCK_APPLY_DONE;
        put_buttons(was);
        applied(selected->property);
        return FM_Result_DONE;
    }
    /* A native key of a setting stock-settings binds goes through its apply, as
     * lib/focal/xpp-menu-model's does; any other through stock's rows. */
    if (!selected->grouped && liked == selected->stock_key && !button &&
        FM_StockSettingsXp4ApplyRef(selected->property, &ref)) {
        struct FM_StockSettings *settings = FM_StockSettingsBody();
        struct FM_SettingRead read;
        struct FM_SettingOutcome outcome;
        if (FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK) goto refused;
        const struct FM_SettingRequest request =
            FM_StockSettingsApply(settings, ref, (struct FM_SettingSelection){selected->stock_key, read.revision});
        record->admission = request.admission;
        record->reason = request.reason;
        if (request.admission != FM_SETTING_ACCEPTED ||
            !FM_StockSettingsOutcome(settings, request.token, &outcome)) goto refused;
        record->completion = outcome.completion;
        if (outcome.completion != FM_SETTING_COMMITTED) goto refused;
        record->stage = FM_STOCK_APPLY_DONE;
        applied(selected->property);
        return FM_Result_DONE;
    }
    const struct FM_Xp4SettingRows rows = {
        .property = selected->property, .key = selected->stock_key, .native_key = liked,
        .parent_property = setting->property, .parent_key = selected->group,
        .button = button, .grouped = selected->grouped != 0, .apply_extension = xpp_menu_stock_apply,
        .shown_key = shown_key, .shown_table = setting->index,
        .apply_forwarded = xpp_menu_stock_forwarded,
    };
    struct FM_Xp4SettingResult result = FM_StockSettingsXp4ApplyRows(&rows);
    record->admission = result.admission;
    record->reason = result.reason;
    record->completion = result.completion;
    if (result.completion == FM_SETTING_COMMITTED || result.extension_owns_result) {
        record->stage = FM_STOCK_APPLY_DONE;
        *XPP_UI_INFO_FN_INDEX = was.fn; /* the button last pressed while shooting, not this list's */
        applied(selected->property);
        return FM_Result_DONE;
    }
refused:
    put_buttons(was);
    return FM_Result_REJECTED;
}

/* The preview running: the value it belongs to and the option that value held when it began. */
static struct {
    FM_ActionId action;
    uint32_t held;
} previewing = {FM_ACTION_NONE, FM_ACTION_NONE};

/* End the preview running: put back the option held when it began, unless the value holds it. */
static enum FM_Result end_preview(void)
{
    const struct menu_table *table, *setting;
    const FM_ActionId action = previewing.action;
    const uint32_t held = previewing.held;
    unsigned int raw;
    const struct open_buttons was = buttons();
    int count;
    uint32_t now;
    previewing.action = FM_ACTION_NONE;
    if (action == FM_ACTION_NONE || held == FM_ACTION_NONE ||
        !resolve(action, &table, &raw, &setting, &count) || !setting)
        return FM_Result_DONE;
    open_button(table, raw, setting);
    now = current(setting);
    put_buttons(was);
    return now == held ? FM_Result_DONE : committed(commit_option(action, held));
}

int FM_StockMenu_xp4Live(FM_ActionId id)
{
    const struct menu_table *table, *setting;
    unsigned int raw;
    table = FM_StockMenu_xp4Row(id, &raw);
    if (!table || table->rows[raw].key >= MOD_ROW_KEY) return 0;
    setting = setting_of(table, raw);
    if (!setting || setting->kind != LIVE_PICKER_KIND || !has_options(setting)) return 0;
    return has_option(setting);
}

/* A live picker's or a range's option is previewed by applying it; ending the preview (key
 * FM_ACTION_NONE) puts back the option the value held when it began. Any other value has no
 * preview: stock commits it when it is chosen. */
static enum FM_Result preview(void *self, FM_ActionId id, uint32_t key)
{
    const struct menu_table *table, *setting;
    unsigned int raw;
    const struct open_buttons was = buttons();
    int count;
    (void)self;
    if (key == FM_ACTION_NONE) return previewing.action == id ? end_preview() : FM_Result_DONE;
    if (!resolve(id, &table, &raw, &setting, &count) || !setting ||
        (setting->kind != LIVE_PICKER_KIND && !(counted.setting == setting && counted.range)))
        return FM_Result_REJECTED;
    if (previewing.action != id) {
        (void)end_preview();
        open_button(table, raw, setting);
        previewing.held = current(setting);
        put_buttons(was);
        previewing.action = id;
    }
    return commit_option(id, key);
}

/* An apply ends the preview of its value: the option applied is kept. */
static enum FM_Result apply(void *self, FM_ActionId id, uint32_t key)
{
    const struct menu_table *table;
    unsigned int raw, property, values;
    (void)self;
    if ((property = mod_value(id, &table, &raw, &values)) != 0) {
        /* The record names how far a mod's value got: the row off, the option not offered, the declaration's
         * refusal (stage STOCK) or the choice made. */
        volatile struct FM_StockMenuXp4ApplyRecord *record = &FM_StockMenu_xp4ApplyRecord;
        record->action = id;
        record->key = key;
        record->admission = record->reason = record->completion = 0;
        record->stage = key >= values || FM_StockMenu_xp4RowStatus(table, raw) != FM_MenuStatus_ENABLED ?
            FM_STOCK_APPLY_ROW_OFF : !xpp_menu_property_allowed(property, key) ? FM_STOCK_APPLY_NOT_OFFERED :
            !xpp_menu_property_choose(property, key) ? FM_STOCK_APPLY_STOCK : FM_STOCK_APPLY_DONE;
        return committed_mod(record->stage == FM_STOCK_APPLY_DONE ? FM_Result_DONE : FM_Result_REJECTED);
    }
    if ((table = mod_command(id, &raw)) != 0)
        return committed_mod(key == FM_ACTION_NONE && FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED &&
                             (table->rows[raw].key < MOD_ROW_KEY ? FM_StockMenu_xp4OwnRun(table, raw) :
                              xpp_menu_run_action_row(table->rows[raw].key)) ? FM_Result_DONE : FM_Result_REJECTED);
    const enum FM_Result result = committed(commit_option(id, key));
    if (result == FM_Result_DONE && previewing.action == id) previewing.action = FM_ACTION_NONE;
    return result;
}

static bool is_enabled(void *self, FM_ActionId id)
{
    const struct menu_table *table;
    unsigned int raw, values;
    (void)self;
    if (mod_value(id, &table, &raw, &values) || (table = mod_command(id, &raw)) != 0)
        return FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED;
    return resolves(id, &table, &raw) && FM_StockMenu_xp4RowStatus(table, raw) == FM_MenuStatus_ENABLED;
}

static const struct FM_ActionProvider actions = {
    .get = get,
    .getOption = get_option,
    .preview = preview,
    .apply = apply,
    .isEnabled = is_enabled,
};

const struct FM_ActionProvider *FM_StockMenu_xp4Actions(void)
{
    return &actions;
}
