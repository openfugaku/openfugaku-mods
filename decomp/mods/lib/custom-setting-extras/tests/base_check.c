/* BASE across recalls: the bank hooks and the registered values' BASE against a model of stock's, whose
 * setp_apply_row ends by keeping its property for BASE. */
#include "fm_custom_extra_base.h"
#include "fm_custom_slots_xp4.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { HIGHLIGHT = 0x31e, GRAIN = 0x31, COLOR = 0x31a, STOCK_COUNT = 3, BASE = 7, HALF = 10, KEEP_ONE = 0x5b };
enum { C1, C2, GRAIN_OFF = 0, GRAIN_WEAK, GRAIN_STRONG };

unsigned int FM_CustomSlotsXp4RecallHook(unsigned int bank);
void FM_CustomSlotsXp4BaseHook(unsigned int operation, unsigned int property);

/* Stock: the live settings, what BASE keeps of them and two custom settings. */
volatile unsigned char custom_setting_slot, custom_setting_held = BASE;
static const unsigned int properties[STOCK_COUNT] = {HIGHLIGHT, GRAIN, COLOR};
static int live[STOCK_COUNT], base[STOCK_COUNT], banks[2][STOCK_COUNT];

static void apply_row(unsigned int property, int value)
{
    for (unsigned int i = 0; i < STOCK_COUNT; ++i) if (properties[i] == property) live[i] = value;
    FM_CustomSlotsXp4BaseHook(KEEP_ONE, property);
}
void FM_CustomSlotsXp4BaseStock(unsigned int operation, unsigned int property)
{
    assert(operation == KEEP_ONE);
    for (unsigned int i = 0; i < STOCK_COUNT; ++i) if (properties[i] == property) base[i] = live[i];
}
unsigned int FM_CustomSlotsXp4RecallStock(unsigned int bank)
{
    custom_setting_held = (unsigned char)bank;
    memcpy(live, bank == BASE ? base : banks[bank], sizeof live);
    return 0;
}
unsigned int setp_effective_get(unsigned int property) { (void)property; return custom_setting_held; }
/* Stock's custom setting page: the slot in the live settings over what they were. */
static int page_kept[STOCK_COUNT];
void FM_CustomSlotsXp4RestoreHook(void);
void FM_CustomSlotsXp4CurrentHook(void);
unsigned int FM_CustomSlotsXp4SaveHook(void);
unsigned int FM_CustomSlotsXp4EditHook(void);
unsigned int FM_CustomSlotsXp4SaveStock(void)
{
    memcpy(banks[custom_setting_slot], live, sizeof live);
    FM_CustomSlotsXp4RestoreHook();
    return 0;
}
unsigned int FM_CustomSlotsXp4EditStock(void)
{
    memcpy(page_kept, live, sizeof live);
    memcpy(live, banks[custom_setting_slot], sizeof live);
    return 0;
}
void FM_CustomSlotsXp4RestoreStock(void) { memcpy(live, page_kept, sizeof live); }
void FM_CustomSlotsXp4CurrentStock(void) { memcpy(live, page_kept, sizeof live); }
int FM_CustomSlotsXp4CopyStock(unsigned int src, unsigned int dst, unsigned int mode)
{
    return (int)(src + dst + mode) * 0;
}
void custom_setting_reset_edit(void) {}
void custom_setting_reset_all(void) {}
int custom_bank_journal_append(void *store, unsigned int mode, const void *record)
{
    (void)store; (void)mode; (void)record;
    return 0;
}
int custom_bank_journal_readback(void *record, void *reply) { (void)record; (void)reply; return 0; }

/* Three mods' values: a half step that stands on a whole HIGHLIGHT of 0, a strength that takes
 * stock's grain over, and a setting of its own. */
static int half, strength, clarity;
static int half_get(void) { return half && live[0] == 0 ? half : 0; }
static void half_set(int value)
{
    if (value) apply_row(HIGHLIGHT, 0);
    half = value;
}
static int strength_get(void) { return strength; }
static void strength_set(int value)
{
    strength = value;
    if (live[1] != GRAIN_OFF) apply_row(GRAIN, GRAIN_OFF);
}
static const struct FM_CustomExtra clarity_extra;
static void clarity_set(int value) { clarity = value; }
/* Through its record, as an owner of several values. */
static int clarity_read(const struct FM_CustomExtra *extra) { assert(extra == &clarity_extra); return clarity; }
static void clarity_write(const struct FM_CustomExtra *extra, int value)
{
    assert(extra == &clarity_extra);
    clarity_set(value);
}
static const struct FM_CustomExtra half_extra = {"half", 0, half_get, half_set, HIGHLIGHT, 0, 0};
static const struct FM_CustomExtra strength_extra = {"strength", 0, strength_get, strength_set, GRAIN, 0, 0};
static const struct FM_CustomExtra clarity_extra = {.key = "clarity", .read = clarity_read, .write = clarity_write};
static const struct FM_CustomExtra *const extras[] = {&half_extra, &strength_extra, &clarity_extra};
enum { COUNT = sizeof extras / sizeof extras[0] };
static int saved[2][COUNT];

static void user_highlight(int whole) { half = 0; apply_row(HIGHLIGHT, whole); }

/* extras.c without its SD card records. */
static void keep(bool leaving) { FM_CustomExtraBaseKeep(extras, COUNT, leaving); }
static void chosen(unsigned int property) { FM_CustomExtraBaseChosen(extras, COUNT, property); }
static void edit_page(enum FM_CustomSlotsXp4EditPage step)
{
    if (step == FM_CUSTOM_SLOTS_XP4_EDIT_OPENING) FM_CustomExtraEditOpening(extras, COUNT);
    else FM_CustomExtraEditReturn(extras, COUNT);
}
static void none(void) { assert(FM_CustomExtraBaseReturn(extras, COUNT)); }
static enum FM_CustomSlotDisposition recalled(void *context, const struct FM_CustomSlotMoment *moment,
    struct FM_CustomSlotReceipt receipt)
{
    const unsigned int bank = moment->source.bank;
    (void)context; (void)receipt;
    if (moment->kind == FM_CUSTOM_SLOT_SAVE) {
        for (unsigned int i = 0; i < COUNT; ++i) saved[moment->destination.bank][i] = FM_CustomExtraRead(extras[i]);
        return FM_CUSTOM_SLOT_COMPLETE;
    }
    if (moment->kind == FM_CUSTOM_SLOT_EDIT_OPEN) {
        for (unsigned int i = 0; i < COUNT; ++i) FM_CustomExtraWrite(extras[i], saved[bank][i]);
        return FM_CUSTOM_SLOT_COMPLETE;
    }
    const int native = live[1];
    if (native == GRAIN_OFF) strength_set(saved[bank][1]);
    half_set(saved[bank][0]);
    clarity_set(saved[bank][2]);
    if (native != GRAIN_OFF) strength_set(native);       /* film-grain's FM_CustomSettingRecalled handler */
    FM_CustomExtraBaseRecalled(extras, COUNT, (int)bank);
    return FM_CUSTOM_SLOT_COMPLETE;
}
static const struct FM_CustomSlotSubscriber observers[] = {
    {.name = "recalled", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RECALL),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY), .notify = recalled},
    {.name = "saved", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_SAVE), .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE),
        .notify = recalled},
    {.name = "opened", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_EDIT_OPEN),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED), .notify = recalled}};

/* A Q menu that opens on BASE: HIGHLIGHT +0.5, no grain, COLOR 1, clarity 3. C1 and C2 hold other settings. */
static void open(void)
{
    static const int bank_stock[2][STOCK_COUNT] = {{1, GRAIN_STRONG, 2}, {0, GRAIN_OFF, 3}};
    static const int bank_extras[2][COUNT] = {{0, 0, -2}, {0, GRAIN_WEAK, 0}};
    memcpy(banks, bank_stock, sizeof banks);
    memcpy(saved, bank_extras, sizeof saved);
    custom_setting_held = BASE;
    live[0] = 0, live[1] = GRAIN_OFF, live[2] = 1;
    half = HALF, strength = GRAIN_OFF, clarity = 3;
    memcpy(base, live, sizeof base);
}
static void expect(int highlight, int half_step, int grain, int own)
{
    assert(live[0] == highlight && half_get() == half_step);
    assert(strength == grain && live[1] == GRAIN_OFF && clarity == own);
}

/* COLOR is stock's alone: no registered value brings it back. */
static void expect_color(int value) { assert(live[2] == value); }

static void unchanged(void)
{
    open();
    FM_CustomSlotsXp4RecallHook(C1);
    expect(1, 0, GRAIN_STRONG, -2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF, GRAIN_OFF, 3);
    FM_CustomSlotsXp4RecallHook(C1);
    FM_CustomSlotsXp4RecallHook(C2);
    expect(0, 0, GRAIN_WEAK, 0);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF, GRAIN_OFF, 3);
}

static void users_choice(void)
{
    open();
    FM_CustomSlotsXp4RecallHook(C1);
    user_highlight(2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(2, 0, GRAIN_OFF, 3);
    /* The whole step the half step stands on, and through another custom setting. */
    open();
    FM_CustomSlotsXp4RecallHook(C1);
    user_highlight(0);
    clarity_set(5);
    FM_CustomSlotsXp4RecallHook(C2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, 0, GRAIN_OFF, 5);
    /* A half step chosen while C1 is held. */
    open();
    FM_CustomSlotsXp4RecallHook(C1);
    half_set(HALF + 1);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF + 1, GRAIN_OFF, 3);
}

static unsigned int applied;
static void recipe(void)
{
    ++applied;
    apply_row(COLOR, 4);
    user_highlight(-2);
    strength_set(GRAIN_WEAK);
    clarity_set(4);
}

static void finished_later(void)
{
    open();
    applied = 0;
    FM_CustomSlotsXp4RecallHook(C1);
    assert(FM_CustomExtraBaseFinish(extras, COUNT, C1, recipe));
    expect(-2, 0, GRAIN_WEAK, 4);
    expect_color(4);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF, GRAIN_OFF, 3);
    expect_color(1);
    /* The user's change before the work ran stays. */
    FM_CustomSlotsXp4RecallHook(C1);
    clarity_set(5);
    assert(FM_CustomExtraBaseFinish(extras, COUNT, C1, recipe));
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF, GRAIN_OFF, 5);
    /* Work of a setting that is no longer the selected one does not run. */
    FM_CustomSlotsXp4RecallHook(C1);
    FM_CustomSlotsXp4RecallHook(C2);
    assert(!FM_CustomExtraBaseFinish(extras, COUNT, C1, recipe));
    FM_CustomSlotsXp4RecallHook(BASE);
    assert(!FM_CustomExtraBaseFinish(extras, COUNT, C2, recipe));
    assert(applied == 2);
    /* Q opened again before the work ran: the live settings, the work's included, are BASE's. */
    FM_CustomSlotsXp4RecallHook(C1);
    custom_setting_held = BASE;
    memcpy(base, live, sizeof base);
    assert(FM_CustomExtraBaseFinish(extras, COUNT, C1, recipe));
    FM_CustomSlotsXp4RecallHook(C2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(-2, 0, GRAIN_WEAK, 4);
    expect_color(4);
}

/* The return without an opening leaves the live settings alone. */
static void page_never_opened(void)
{
    open();
    FM_CustomExtraEditReturn(extras, COUNT);
    expect(0, HALF, GRAIN_OFF, 3);
}

/* The custom setting page over BASE: its slot's values are live while it is open. */
static void page(void)
{
    /* Opened and left. */
    open();
    custom_setting_slot = C2;
    FM_CustomSlotsXp4EditHook();
    expect(0, 0, GRAIN_WEAK, 0);
    FM_CustomSlotsXp4RestoreHook();
    expect(0, HALF, GRAIN_OFF, 3);
    /* Edited and saved: the slot has the edits, the camera its own settings. */
    FM_CustomSlotsXp4EditHook();
    user_highlight(2);
    clarity_set(5);
    FM_CustomSlotsXp4SaveHook();
    expect(0, HALF, GRAIN_OFF, 3);
    assert(banks[C2][0] == 2 && saved[C2][2] == 5);
    /* The camera's current settings into the open page. */
    FM_CustomSlotsXp4EditHook();
    FM_CustomSlotsXp4CurrentHook();
    expect(0, HALF, GRAIN_OFF, 3);
    FM_CustomSlotsXp4SaveHook();
    assert(banks[C2][0] == 0 && saved[C2][0] == HALF && saved[C2][2] == 3);
    /* While C1 is held, an edit of C2 is neither C1's nor BASE's. */
    open();
    FM_CustomSlotsXp4RecallHook(C1);
    custom_setting_slot = C2;
    FM_CustomSlotsXp4EditHook();
    user_highlight(2);
    strength_set(GRAIN_STRONG);
    FM_CustomSlotsXp4RestoreHook();
    assert(live[0] == 1 && clarity == -2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(0, HALF, GRAIN_OFF, 3);
    /* A choice after the page closed is the user's again. */
    FM_CustomSlotsXp4RecallHook(C1);
    FM_CustomSlotsXp4EditHook();
    FM_CustomSlotsXp4RestoreHook();
    user_highlight(2);
    FM_CustomSlotsXp4RecallHook(BASE);
    expect(2, 0, GRAIN_OFF, 3);
}

int main(void)
{
    struct FM_CustomSlots *slots = FM_CustomSlotsXp4();
    assert(FM_CustomSlotsInit(slots, NULL, observers, sizeof observers / sizeof observers[0], NULL));
    FM_CustomSlotsXp4Bind(NULL, NULL, keep, chosen, none, edit_page, NULL);
    unchanged();
    users_choice();
    finished_later();
    page_never_opened();
    page();
    puts("custom setting BASE: PASS");
    return 0;
}
