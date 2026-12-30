#include "film_xt20_brackets.h"
#include "fm_film_bracket.h"
#include "fm_film_list_rows.h"
#include "fm_film_xpp_choices.h"
#include <target/fm_film_table.h>
/* The frame's slot from its film stage: the X-Processor Pro's unless the body's header names another. */
#if defined(XPP_STILL_PROFILE_FILM_BRACKET) && !defined(FILM_BODY_BRACKET_SLOT)
#include "fm_film_xpp.h"
#define FILM_BODY_BRACKET_SLOT FM_FilmXpp_bracketSlot
#endif
#include "x70_menu.h"
#include "x70_mod_settings.h"
#include "x70mod.h"

#ifndef XPP_FILM_BRACKET_STOCK_ROWS
#define XPP_FILM_BRACKET_STOCK_ROWS 15
#endif

/* The bracket tables use flat rows and the film's list badge. */
#ifndef XPP_FILM_BRACKET_ROWS
#define XPP_FILM_BRACKET_ROWS { {0, 0}, {3, 0}, {1, 0}, {0xe, 0}, {0xd, 0}, {0xc, 0}, \
    {0x10, 0}, {0x12, 0}, {0x11, 0}, {0x13, 0}, {8, 0}, {0xa, 0}, \
    {9, 0}, {0xb, 0}, {5, 0}, {XPP_STOCK_ROW_END, 0} }
#endif

#if defined(XPP_STILL_PROFILE_FILM_BRACKET) && !defined(XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET)
#define XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET 0x18f0
#endif

enum {
    PROVIA = FM_FILM_BRACKET_PROVIA,
    STOCK_ROWS = XPP_FILM_BRACKET_STOCK_ROWS,
    EXTRA = FILM_CHOICE_COUNT
};

static const struct fm_film_bracket_range bracket_range = {
    FILM_BODY_FIRST,
    FILM_BODY_COUNT,
    FILM_USER_FIRST,
#if defined(XPP_FILM_CARD_SNAPSHOTS) || !defined(XPP_FILM_BRACKET_SINGLE_BANK)
    FILM_BODY_CARDS ? (FILM_USER_LAST - FILM_USER_FIRST + 1u) : 0u
#else
    0u
#endif
};

#ifndef XPP_FILM_BRACKET_SINGLE_BANK
enum { DRIVE_BKT2 = 0x5035, BANK0_BRACKET_FILMS = 0x127 };
extern const volatile unsigned char film_bracket_menu_bank;
extern const volatile unsigned char persistent_settings_banks[];
extern unsigned int film_bracket_drive_event(void);

static int second_bank(void)
{
    return film_bracket_menu_bank == 1;
}
#endif

#ifdef XPP_FILM_CARD_SNAPSHOTS
static unsigned int film_key(unsigned int identity)
{
    if (identity < FILM_USER_FIRST) return identity;
    return (unsigned int)FM_filmCardKeyForId(identity);
}

static unsigned int bracket_identity(unsigned int key)
{
    if (fm_film_bracket_is_valid(key, &bracket_range)) return key;
    int id = FM_filmCardIdForKey(key);
    return id < 0 ? FM_FILM_BRACKET_NONE : (unsigned int)id;
}

static int selectable(void *context, unsigned int key)
{
    (void)context;
    return bracket_identity(key) == FM_FILM_BRACKET_NONE ? -22 : 0;
}
#endif

static unsigned int remembered(void *context)
{
    const struct fm_film_bracket_slot *slot = context;
#ifdef XPP_FILM_BRACKET_SINGLE_BANK
    return fm_film_bracket_remembered(slot, x70_settings_current_stock(slot->property),
                                      &bracket_range);
#else
    unsigned int index = slot->property - FILM_XT20_BRACKET_FIRST;
    unsigned int identity = fm_film_bracket_remembered(
        slot, persistent_settings_banks[BANK0_BRACKET_FILMS + index], &bracket_range);
    return identity == FM_FILM_BRACKET_NONE ? X70_MOD_VALUE_NONE : FM_filmChoiceKey(identity);
#endif
}

static unsigned int current(void *context)
{
#ifdef XPP_FILM_CARD_SNAPSHOTS
    unsigned int key = film_key(remembered(context));
    if (key >= FILM_CHOICE_CARD_FIRST && key - FILM_CHOICE_CARD_FIRST >= film_card_shown)
        return X70_MOD_VALUE_NONE;
    return key;
#elif defined(XPP_FILM_BRACKET_SINGLE_BANK)
    return remembered(context);
#else
    return FM_filmPublishedKey(remembered(context));
#endif
}

static void apply(void *context, unsigned int key)
{
    struct fm_film_bracket_slot *slot = context;
#ifdef XPP_FILM_CARD_SNAPSHOTS
    /* The SD decoder and checkpoint restore pass a stable identity. The
     * native picker passes its current row, which can move after a reload. */
    fm_film_bracket_apply(slot, bracket_identity(key), &bracket_range, 1);
#elif defined(XPP_FILM_BRACKET_SINGLE_BANK)
    fm_film_bracket_apply(slot, key, &bracket_range, 0);
#else
    fm_film_bracket_apply(slot, FM_filmChoiceIdentity(key), &bracket_range, 0);
#endif
}

static void clear(void *context, unsigned int key)
{
    struct fm_film_bracket_slot *slot = context;
#ifdef XPP_FILM_CARD_SNAPSHOTS
    /* Closing the picker can reapply its displayed PROVIA for a missing
     * card film. An explicit reset supplies NONE and clears that identity. */
    int keep_missing = FM_filmCardKeyForId(fm_film_bracket_load(slot)) < 0;
    fm_film_bracket_clear(slot, key, &bracket_range, keep_missing);
#else
    fm_film_bracket_clear(slot, key, &bracket_range, 0);
#endif
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
#define BRACKET_CHOICE_STATUS .status = selectable,
#else
#define BRACKET_CHOICE_STATUS
#endif
#define CHOICE(name, prop, text) \
    static X70_SHARED struct fm_film_bracket_slot name = { prop, FM_FILM_BRACKET_NONE }; \
    X70_STOCK_CHOICE(name##_choice, prop, FILM_BODY_FIRST, text, film_choice_names, \
                     .context = &name, .current = current, .apply = apply, .clear = clear, \
                     BRACKET_CHOICE_STATUS .remembered = remembered)

#ifdef XPP_FILM_BRACKET_SINGLE_BANK
#define BRACKET_ALTERNATE(slot)
#define BRACKET_ALTERNATE_CHOICE(slot)
#else
#define BRACKET_ALTERNATE(slot) \
    .alternate_setting = BRACKET##slot + FILM_XT20_BRACKET_COUNT, .use_alternate = second_bank,
#define BRACKET_ALTERNATE_CHOICE(slot) \
    CHOICE(bracket2_##slot, BRACKET##slot + FILM_XT20_BRACKET_COUNT, "film_bracket_2_" #slot)
#endif

#define BRACKET(slot) \
    extern char bkt_fsim##slot##_table[]; \
    extern const struct xpp_stock_row bkt_fsim##slot##_rows[]; \
    extern const struct xpp_stock_record bkt_fsim##slot##_resources[]; \
    struct xpp_stock_row xpp_stock_bracket##slot##_rows[STOCK_ROWS + EXTRA + 1] = XPP_FILM_BRACKET_ROWS; \
    struct xpp_stock_record xpp_stock_bracket##slot##_records[STOCK_ROWS + EXTRA] \
        X70_DATA_REGION_ZERO(bracket##slot##_records); \
    static const char *const bracket##slot##_headers[] = { bkt_fsim##slot##_table, 0 }; \
    static const struct xpp_stock_list bracket##slot##_lists[] = { \
        { bkt_fsim##slot##_rows, bkt_fsim##slot##_resources, STOCK_ROWS, EXTRA, \
          xpp_stock_bracket##slot##_rows, xpp_stock_bracket##slot##_records, bracket##slot##_headers, \
          .text_word = 2, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = 1 }, \
    }; \
    enum { BRACKET##slot = FILM_XT20_BRACKET_FIRST + slot - 1 }; \
    XPP_STOCK_BINDING(film_bracket##slot, BRACKET##slot, bracket##slot##_lists, \
                      BRACKET_ALTERNATE(slot) .forward_apply = 1, \
                      .encode_choice = FM_filmEncodeChoice, .decode_choice = FM_filmDecodeChoice); \
    FM_HOOK_WORD((unsigned int)bkt_fsim##slot##_table + XPP_MENU_ROWS_OFFSET, \
                 xpp_stock_bracket##slot##_rows, bkt_fsim##slot##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)bkt_fsim##slot##_table + XPP_MENU_RESOURCES_OFFSET, \
                 xpp_stock_bracket##slot##_records, bkt_fsim##slot##_resources, FM_PHASE_STARTUP); \
    XPP_MENU_STOCK_ROWS(film_bracket##slot##_rows, film_bracket##slot, FILM_BODY_FIRST, \
                        film_choice_likes, film_labels); \
    CHOICE(bracket##slot, BRACKET##slot, "film_bracket_" #slot); \
    BRACKET_ALTERNATE_CHOICE(slot)

BRACKET(1);
BRACKET(2);
BRACKET(3);

void FM_filmBracketRegister(void)
{
    bracket1_choice_register();
    bracket2_choice_register();
    bracket3_choice_register();
#ifndef XPP_FILM_BRACKET_SINGLE_BANK
    bracket2_1_choice_register();
    bracket2_2_choice_register();
    bracket2_3_choice_register();
#endif
}

/* Hidden films leave the three bracket lists too. */
static volatile X70_SHARED int layout_posted;
static void layout(void)
{
    layout_posted = 0;
    for (unsigned int i = 0; i < FILM_XT20_BRACKET_COUNT; ++i)
        xpp_menu_stock_relayout(FILM_XT20_BRACKET_FIRST + i);
}
static void rows_hidden(void)
{
    for (unsigned int i = 0; i < FILM_XT20_BRACKET_COUNT; ++i)
        xpp_menu_stock_filter(FILM_XT20_BRACKET_FIRST + i, FM_filmChoiceHidden);
    if (layout_posted) return;
    layout_posted = 1;
    if (x70_menu_post(layout) < 0) layout_posted = 0;
}
FM_ON(FM_FilmRowsHidden, rows_hidden);

int FM_filmBracketShow(unsigned int count)
{
    int result = 0;

    for (unsigned int i = 0; i < FILM_XT20_BRACKET_COUNT; ++i)
        result |= xpp_menu_stock_show(FILM_XT20_BRACKET_FIRST + i, count);
    return result;
}

/* The film of a bracket frame, by the choice's identity. */
unsigned int FM_filmBracketIdentity(unsigned int ordinal)
{
    static const struct fm_film_bracket_slot *const slots[][FM_FILM_BRACKET_SLOTS] = {
        { &bracket1, &bracket2, &bracket3 },
#ifndef XPP_FILM_BRACKET_SINGLE_BANK
        { &bracket2_1, &bracket2_2, &bracket2_3 }
#endif
    };
#ifdef XPP_FILM_BRACKET_SINGLE_BANK
    enum { bank = 0 };
#else
    const unsigned int bank = film_bracket_drive_event() == DRIVE_BKT2;
#endif
    return fm_film_bracket_ordinal_identity(slots[bank], ordinal, &bracket_range);
}

#ifdef XPP_STILL_PROFILE_FILM_BRACKET
extern const volatile unsigned char ui_mode;
extern unsigned int film_slot_for_stored(unsigned int out, unsigned int stored);
extern char film_still_profile_slot_call[];

/* Only this call has the still request. The caller keeps its metadata argument
 * in r5. Metadata +XPP_STILL_PROFILE_SHOT_LINK_OFFSET points back to the
 * request's +XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET, and the stock bracket
 * producer selects one of the three films using the 1-based ordinal at
 * +XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET. */
unsigned int FM_filmBracketProfileSlot(unsigned int out, unsigned int stored,
                                       const unsigned char *metadata)
{
    enum { REC = 3 };
    if (ui_mode != REC || !metadata || metadata[XPP_STILL_PROFILE_DRIVE_OFFSET] != XPP_STILL_PROFILE_FILM_BRACKET)
        return film_slot_for_stored(out, stored);

    const unsigned char *link = *(const unsigned char *const *)(metadata + XPP_STILL_PROFILE_SHOT_LINK_OFFSET);
    unsigned int frame = link
        ? *(const unsigned short *)(link - XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET +
                                    XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET)
        : 0u;
    /* A stock PROVIA bracket frame uses PROVIA even if live view has an added film selected. */
    return FILM_BODY_BRACKET_SLOT(out, stored, frame >= 1 && frame <= FM_FILM_BRACKET_SLOTS ? frame : ~0u);
}

FM_ARM32_THUNK static void FM_filmBracketSlotCall(void)
{
    /* Preserve the native return address for PLAY and ordinary REC. The
     * slot hook reads r2 as developer options only at this REC call site. */
    __asm__ volatile ("movw ip, #:lower16:ui_mode\n"
                      "movt ip, #:upper16:ui_mode\n"
                      "ldrb ip, [ip]\n"
                      "cmp ip, #3\n"
                      "bne film_slot_for_stored\n"
                      "mov r2, r5\n"
                      "ldrb ip, [r2, #" FM_HOOK_STRINGIFY(XPP_STILL_PROFILE_DRIVE_OFFSET) "]\n"
                      "cmp ip, #" FM_HOOK_STRINGIFY(XPP_STILL_PROFILE_FILM_BRACKET) "\n"
                      "bne film_slot_for_stored\n"
                      "b FM_filmBracketProfileSlot");
}
FM_HOOK_BL(film_still_profile_slot_call, FM_filmBracketSlotCall);
#endif
