/* Mod drive modes in BKT SELECT (README.md, ../include/fm_bkt_modes.h). */
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "fm_hook.h"
#include "xpp_settings.h"
#include "x70_mod_settings.h"
#include "xpp_menu_lists.h"
#include "fm_bkt_modes.h"
#include "dial.h"

#ifndef XPP_BKT_SELECT_TEXT_WORD
#define XPP_BKT_SELECT_TEXT_WORD 2
#endif
#ifndef XPP_BKT_SELECT_BADGE_WORD
#define XPP_BKT_SELECT_BADGE_WORD 1
#endif

#define COUNT_STOCK_ROW(...) + 1
enum {
    FIRST_KEY = XPP_BKT_CUSTOM_SETTINGS_CHOICE,
    SELECT_ROWS = 0 XPP_BKT_SELECT_ROWS(COUNT_STOCK_ROW),
#ifdef XPP_SETP_BKT2_TYPE
    BANKS = 2,
#else
    BANKS = 1,
#endif
};
#undef COUNT_STOCK_ROW

FM_NOTICE_EVENT_DEFINE(FM_BktModesCollect);

extern char bkt_select_table[];
extern const struct xpp_stock_row bkt_select_rows[];
extern const struct xpp_stock_record bkt_select_resources[];

static const struct FM_BktMode *modes[FM_BKT_MODE_CAPACITY];
static unsigned int mode_count, collecting;
/* 1 + the index of the mode each bank holds, 0 for a stock bracket. */
static X70_SHARED unsigned char banks[BANKS];

int FM_BktMode_register(const struct FM_BktMode *mode)
{
    unsigned int i;
    if (!collecting || !mode || !mode->name || !mode->name[0] || !mode->text) return -22;
    if (mode->baseline && (!mode->caption || !mode->enter || !mode->leave)) return -22;
    for (i = 0; i < mode_count; ++i)
        if (!strcmp(modes[i]->name, mode->name)) return -17;
    if (mode_count == FM_BKT_MODE_CAPACITY) return -28;
    if (mode->baseline) {
        int status = bkt_dial_register(mode->name, mode->caption, mode->baseline,
                                       mode->enter, mode->leave);
        if (status) return status;
    }
    modes[mode_count++] = mode;
    return 0;
}

static const struct FM_BktMode *held(unsigned int bank)
{
    unsigned int index = __atomic_load_n(&banks[bank], __ATOMIC_ACQUIRE);
    return index && index <= mode_count ? modes[index - 1] : 0;
}

#ifdef XPP_SETP_BKT2_TYPE
/* Two BKT SETTING pages, each with its own BKT SELECT (BKT1 and BKT2 on the drive dial). */
extern const volatile unsigned char film_bracket_menu_bank;
extern unsigned int film_bracket_drive_event(void);
static int second_bank(void) { return film_bracket_menu_bank == 1; }
static unsigned int dial_bank(void) { return film_bracket_drive_event() == XPP_BKT2_DRIVE_EVENT; }
#else
static unsigned int dial_bank(void) { return 0; }
#endif

int FM_BktMode_active(const struct FM_BktMode *mode)
{
    if (!mode) return 0;
    if (mode->baseline) return bkt_dial_active(mode->name);
    return held(dial_bank()) == mode;
}

unsigned int bkt_mode_mark(void)
{
    unsigned int i;
    for (i = 0; i < mode_count; ++i)
        if (modes[i]->mark && modes[i]->baseline && bkt_dial_active(modes[i]->name)) return modes[i]->mark;
    return 0;
}

/* The last carry's answer, for the emulator and camera reads. */
X70_SHARED volatile int FM_BktModes_carry_status;

static void hold(unsigned char *slot, unsigned int index)
{
    unsigned int bank = (unsigned int)(slot - banks), before;
    const struct FM_BktMode *old, *now;
    before = __atomic_exchange_n(slot, (unsigned char)index, __ATOMIC_ACQ_REL);
    if (before == index) return;
    old = before ? modes[before - 1] : 0;
    now = index ? modes[index - 1] : 0;
    FM_BktModes_carry_status = bkt_dial_carry(bank, now && now->baseline ? now->name : 0);
    if (old && old->changed) old->changed();
    if (now && now->changed) now->changed();
}

static unsigned int remembered(void *context)
{
    unsigned int index = __atomic_load_n((const unsigned char *)context, __ATOMIC_ACQUIRE);
    return index ? FIRST_KEY + index - 1 : X70_MOD_VALUE_NONE;
}

/* A stock value set behind the menu (a stock settings reset) ends the mode. */
static unsigned int current(void *context)
{
    unsigned int setting = XPP_SETP_BKT_SELECT, index = __atomic_load_n((const unsigned char *)context, __ATOMIC_ACQUIRE);
#ifdef XPP_SETP_BKT2_TYPE
    if (context == &banks[1]) setting = XPP_SETP_BKT2_TYPE;
#endif
    if (!index || x70_settings_current_stock(setting) != modes[index - 1]->like)
        return X70_MOD_VALUE_NONE;
    return FIRST_KEY + index - 1;
}

static void apply(void *context, unsigned int key)
{
    if (key - FIRST_KEY < mode_count) hold(context, key - FIRST_KEY + 1);
}

static void clear(void *context, unsigned int key)
{
    (void)key;
    hold(context, 0);
}

/* The registry checks every declared name; the rows past mode_count are never shown. */
const char *FM_BktModes_names[FM_BKT_MODE_CAPACITY] = {"unused_1", "unused_2", "unused_3", "unused_4"};

static unsigned int decode_choice(const char *name)
{
    unsigned int i;
    for (i = 0; i < mode_count; ++i)
        if (!strcmp(name, modes[i]->name)) return FIRST_KEY + i;
    return X70_MOD_VALUE_NONE;
}

X70_STOCK_CHOICE(bkt1_choice, XPP_SETP_BKT_SELECT, FIRST_KEY, "bkt1_type", FM_BktModes_names,
    .context = &banks[0], .current = current, .remembered = remembered,
    .apply = apply, .clear = clear);
#ifdef XPP_SETP_BKT2_TYPE
X70_STOCK_CHOICE(bkt2_choice, XPP_SETP_BKT2_TYPE, FIRST_KEY, "bkt2_type", FM_BktModes_names,
    .context = &banks[1], .current = current, .remembered = remembered,
    .apply = apply, .clear = clear);
#endif

#define SELECT_ROW(key) {key, 0},
struct xpp_stock_row FM_BktModes_rows[SELECT_ROWS + FM_BKT_MODE_CAPACITY + 1] = {
    XPP_BKT_SELECT_ROWS(SELECT_ROW)
    {XPP_STOCK_ROW_END, 0},
};
#undef SELECT_ROW
struct xpp_stock_record FM_BktModes_records[SELECT_ROWS + FM_BKT_MODE_CAPACITY];
static const char *const headers[] = {bkt_select_table, 0};
static unsigned char order[SELECT_ROWS + FM_BKT_MODE_CAPACITY];
static const struct xpp_stock_list lists[] = {
    {bkt_select_rows, bkt_select_resources, SELECT_ROWS, FM_BKT_MODE_CAPACITY,
     FM_BktModes_rows, FM_BktModes_records, headers,
     .text_word = XPP_BKT_SELECT_TEXT_WORD, .second_word = -1, .icon_word = -1,
     .tile_word = -1, .badge_word = XPP_BKT_SELECT_BADGE_WORD, .order = order},
};
#ifdef XPP_SETP_BKT2_TYPE
XPP_STOCK_BINDING(bkt_type, XPP_SETP_BKT_SELECT, lists, .alternate_setting = XPP_SETP_BKT2_TYPE,
                  .use_alternate = second_bank, .forward_apply = 1,
                  .global_setting = 1, .decode_choice = decode_choice);
#else
XPP_STOCK_BINDING(bkt_type, XPP_SETP_BKT_SELECT, lists, .forward_apply = 1,
                  .global_setting = 1, .decode_choice = decode_choice);
#endif
XPP_MENU_TEXT(unused_text, "");
/* Every declared key names a stock row and a text; registration replaces both. */
static struct xpp_menu_stock_label labels[FM_BKT_MODE_CAPACITY] = {
    {&unused_text}, {&unused_text}, {&unused_text}, {&unused_text},
};
static unsigned int likes[FM_BKT_MODE_CAPACITY];
XPP_MENU_STOCK_ROWS(bkt_type_choices, bkt_type, FIRST_KEY, likes, labels);
FM_HOOK_WORD((unsigned int)bkt_select_table + XPP_MENU_ROWS_OFFSET, FM_BktModes_rows,
              bkt_select_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)bkt_select_table + XPP_MENU_RESOURCES_OFFSET, FM_BktModes_records,
              bkt_select_resources, FM_PHASE_STARTUP);

static void start(void)
{
    unsigned int i, row, at = 0;
    collecting = 1;
    FM_BktModesCollect_emit();
    collecting = 0;
    for (i = 0; i < mode_count; ++i) {
        FM_BktModes_names[i] = modes[i]->name;
        likes[i] = modes[i]->like;
        labels[i].text = modes[i]->text;
        labels[i].badge = modes[i]->badge;
    }
    for (row = 0; row < SELECT_ROWS; ++row) {
        order[at++] = (unsigned char)row;
        for (i = 0; i < mode_count; ++i)
            if (modes[i]->after_like && modes[i]->like == bkt_select_rows[row].key)
                order[at++] = (unsigned char)(SELECT_ROWS + i);
    }
    for (i = 0; i < FM_BKT_MODE_CAPACITY; ++i)
        if (i >= mode_count || !modes[i]->after_like) order[at++] = (unsigned char)(SELECT_ROWS + i);
    bkt1_choice_register();
#ifdef XPP_SETP_BKT2_TYPE
    bkt2_choice_register();
#endif
    (void)xpp_menu_stock_show(XPP_SETP_BKT_SELECT, mode_count);
}
FM_ON(FM_BootSettings, start);
