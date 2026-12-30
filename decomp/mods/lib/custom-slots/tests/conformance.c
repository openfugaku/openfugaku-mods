#include "fm_custom_slots_host.h"

#include <assert.h>
#include <string.h>

static const enum FM_SettingId film = FM_Setting_FilmSimulation;
static const struct FM_CustomSlotLocation c1 = {FM_CUSTOM_SLOT_BANK, 0};
static const struct FM_CustomSlotLocation c2 = {FM_CUSTOM_SLOT_BANK, 1};
static const struct FM_CustomSlotLocation live = {FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE};
static const struct FM_CustomSlotLocation edit = {FM_CUSTOM_SLOT_EDIT, 1};

static void banks(void)
{
    struct FM_CustomSlotsHost host;
    assert(FM_CustomSlotsHostInit(&host, NULL, 0, NULL));
    host.count.known = false;
    assert(!FM_CustomSlotsCount(&host.slots).known);
    assert(FM_CustomSlotsSelected(&host.slots) == FM_CUSTOM_SLOT_NONE);
    assert(FM_CustomSlotsEdited(&host.slots) == FM_CUSTOM_SLOT_UNKNOWN);
    host.count = (struct FM_CustomSlotCount){true, 0};
    assert(FM_CustomSlotsCount(&host.slots).known && FM_CustomSlotsCount(&host.slots).count == 0);
    host.count.count = 2;
    host.selected = 0;
    host.edited = 1;
    assert(FM_CustomSlotsSelected(&host.slots) == 0 && FM_CustomSlotsEdited(&host.slots) == 1);
    char name[16];
    assert(FM_CustomSlotsLabel(&host.slots, 1, false, name, sizeof name) == FM_CUSTOM_SLOT_READ_OK);
    assert(!strcmp(name, "C2"));
    assert(FM_CustomSlotsLabel(&host.slots, 1, true, name, 2) == FM_CUSTOM_SLOT_READ_CAPACITY);
    assert(FM_CustomSlotsLabel(&host.slots, 1, true, name, sizeof name) == FM_CUSTOM_SLOT_READ_OK);
    assert(!strcmp(name, "Coast"));
    host.banks[1][0] = 9;
    enum FM_SettingId ids[2];
    size_t count;
    assert(FM_CustomSlotsCarried(&host.slots, NULL, 0, &count) == FM_CUSTOM_SLOT_READ_CAPACITY && count == 2);
    assert(FM_CustomSlotsCarried(&host.slots, ids, 2, &count) == FM_CUSTOM_SLOT_READ_OK);
    assert(ids[0] == film && ids[1] == FM_Setting_WhiteBalance);
    struct FM_CustomSlotValue values[2];
    assert(FM_CustomSlotsRead(&host.slots, 1, values, 1, &count) == FM_CUSTOM_SLOT_READ_CAPACITY && count == 2);
    assert(FM_CustomSlotsRead(&host.slots, 1, values, 2, &count) == FM_CUSTOM_SLOT_READ_OK && count == 2);
    assert(values[0].id == film && !strcmp(values[0].value.name, "9") && !strcmp(values[0].fallback.name, "0") && values[0].differs);
    assert(values[1].has_fallback && !values[1].differs);
    assert(host.selected == 0 && !host.changed);
}

static void all_moments(void)
{
    struct FM_CustomSlotsHost host;
    assert(FM_CustomSlotsHostInit(&host, NULL, 0, NULL));
    const struct FM_CustomSlotLocation defaults = {FM_CUSTOM_SLOT_DEFAULTS, FM_CUSTOM_SLOT_NONE};
    const struct FM_CustomSlotMoment cases[] = {
        {.kind = FM_CUSTOM_SLOT_SAVE, .origin = FM_CUSTOM_SLOT_ORIGIN_COMMAND, .source = live, .destination = c1},
        {.kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_MENU, .source = c1, .destination = live},
        {.kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_SELECTION, .source = c2, .destination = live},
        {.kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_Q, .source = c1, .destination = live},
        {.kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_FN, .source = c2, .destination = live},
        {.kind = FM_CUSTOM_SLOT_RESET, .origin = FM_CUSTOM_SLOT_ORIGIN_DEFAULTS, .source = defaults, .destination = c2},
        {.kind = FM_CUSTOM_SLOT_EDIT_OPEN, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT, .source = c2, .destination = edit},
        {.kind = FM_CUSTOM_SLOT_EDIT_CLOSE, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT, .source = edit, .destination = live, .close = FM_CUSTOM_SLOT_KEEP},
        {.kind = FM_CUSTOM_SLOT_EDIT_CLOSE, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT, .source = edit, .destination = live, .close = FM_CUSTOM_SLOT_DISCARD},
        {.kind = FM_CUSTOM_SLOT_COPY, .origin = FM_CUSTOM_SLOT_ORIGIN_BANK_COPY, .source = c1, .destination = c2},
        {.kind = FM_CUSTOM_SLOT_COPY, .origin = FM_CUSTOM_SLOT_ORIGIN_BANK_COPY, .source = c1, .destination = c1},
    };
    FM_CustomSlotIdentity previous = 0;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const size_t index = host.events_count;
        const struct FM_CustomSlotMoment expected = cases[i];
        const FM_CustomSlotIdentity identity = FM_CustomSlotsEnter(&host.slots, expected);
        assert(identity && identity != previous && !FM_CustomSlotsCurrent(&host.slots, previous));
        assert(host.events_count == index + 1 && host.events[index].phase == FM_CUSTOM_SLOT_BEFORE);
        const struct FM_CustomSlotMoment nested = {.kind = FM_CUSTOM_SLOT_COPY, .origin = FM_CUSTOM_SLOT_ORIGIN_BANK_COPY};
        assert(FM_CustomSlotsEnter(&host.slots, nested) == identity);
        FM_CustomSlotsLeave(&host.slots, identity, FM_CUSTOM_SLOT_NATIVE_FAILED, 0);
        assert(host.events_count == index + 1);
        FM_CustomSlotsLeave(&host.slots, identity, FM_CUSTOM_SLOT_NATIVE_DONE, 4);
        assert(host.events_count == index + 2);
        const struct FM_CustomSlotMoment copied = host.events[index + 1];
        assert(copied.phase == FM_CUSTOM_SLOT_COPIED && copied.identity == identity && copied.kind == expected.kind);
        assert(copied.origin == expected.origin && copied.close == expected.close);
        assert(copied.source.kind == expected.source.kind && copied.source.bank == expected.source.bank);
        assert(copied.destination.kind == expected.destination.kind && copied.destination.bank == expected.destination.bank);
        assert(copied.native == FM_CUSTOM_SLOT_NATIVE_DONE && copied.stamp == 4);
        assert(FM_CustomSlotsLiveReady(&host.slots, identity, &film, 1) == (expected.kind == FM_CUSTOM_SLOT_RECALL));
        if (expected.kind == FM_CUSTOM_SLOT_RECALL) {
            assert(host.events[index + 2].phase == FM_CUSTOM_SLOT_LIVE_READY);
            assert(!FM_CustomSlotsLiveReady(&host.slots, identity, &film, 1));
        }
        previous = identity;
    }
    assert(host.changed == 4);
}

struct Ordering { unsigned int extras, recipe; struct FM_CustomSlotReceipt held; };

static enum FM_CustomSlotDisposition recipe(void *context, const struct FM_CustomSlotMoment *moment,
    struct FM_CustomSlotReceipt receipt)
{
    struct Ordering *ordering = context;
    assert(moment->identity == receipt.identity && moment->phase == FM_CUSTOM_SLOT_LIVE_READY);
    ++ordering->recipe;
    return FM_CUSTOM_SLOT_COMPLETE;
}

static enum FM_CustomSlotDisposition extras(void *context, const struct FM_CustomSlotMoment *moment,
    struct FM_CustomSlotReceipt receipt)
{
    struct Ordering *ordering = context;
    assert(moment->identity == receipt.identity && moment->phase == receipt.phase);
    ++ordering->extras;
    ordering->held = receipt;
    return FM_CUSTOM_SLOT_DEFERRED;
}

static void order_and_supersede(void)
{
    struct FM_CustomSlotsHost host;
    struct Ordering trace = {0};
    struct FM_CustomSlotSubscriber declarations[] = {
        {.name = "recipes", .after = "extras", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RECALL),
            .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY), .context = &trace, .notify = recipe},
        {.name = "extras", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RECALL),
            .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY), .context = &trace, .notify = extras},
    };
    assert(FM_CustomSlotsHostInit(&host, declarations, 2, NULL));
    const struct FM_CustomSlotCommand recall = {FM_CUSTOM_SLOT_RECALL_BANK, 0, NULL, 0};
    const struct FM_CustomSlotResult old = FM_CustomSlotsCommand(&host.slots, &recall);
    assert(trace.extras == 1 && !trace.recipe && host.changed == 2);
    const struct FM_CustomSlotReceipt stale = trace.held;
    const struct FM_CustomSlotResult later = FM_CustomSlotsCommand(&host.slots, &recall);
    assert(later.identity != old.identity && trace.extras == 2 && !trace.recipe);
    FM_CustomSlotsComplete(&host.slots, stale);
    assert(!trace.recipe && !FM_CustomSlotsPublish(&host.slots, old.identity, &film, 1));
    assert(FM_CustomSlotsPublish(&host.slots, later.identity, &film, 1));
    FM_CustomSlotsComplete(&host.slots, trace.held);
    assert(trace.recipe == 1 && host.changed == 5);
    FM_CustomSlotsComplete(&host.slots, trace.held);
    assert(trace.recipe == 1);
    declarations[1].phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED);
    trace = (struct Ordering){0};
    assert(FM_CustomSlotsHostInit(&host, declarations, 2, NULL));
    const struct FM_CustomSlotResult across_phases = FM_CustomSlotsCommand(&host.slots, &recall);
    assert(trace.extras == 1 && !trace.recipe && host.events_count == 2);
    assert(trace.held.identity == across_phases.identity && trace.held.phase == FM_CUSTOM_SLOT_COPIED);
    FM_CustomSlotsComplete(&host.slots, trace.held);
    assert(trace.recipe == 1 && host.events_count == 3);
    declarations[1].phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY);
    declarations[1].after = "recipes";
    assert(!FM_CustomSlotsHostInit(&host, declarations, 2, NULL));
    declarations[1].after = NULL;
    declarations[1].kinds |= FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_EDIT_CLOSE);
    assert(!FM_CustomSlotsHostInit(&host, declarations, 2, NULL));
}

struct Override { uint32_t live, opening; unsigned int started, finished; };

static bool preview(void *context, const struct FM_CustomSlotMoment *moment)
{
    struct Override *override = context;
    assert(moment->kind == FM_CUSTOM_SLOT_RECALL);
    if (moment->origin != FM_CUSTOM_SLOT_ORIGIN_Q) return false;
    override->opening = override->live;
    override->live = 99;
    ++override->started;
    return true;
}

static void finish(void *context, bool commit)
{
    struct Override *override = context;
    if (!commit) override->live = override->opening;
    ++override->finished;
}

static void recall_override(void)
{
    struct FM_CustomSlotsHost host;
    struct Override state = {.live = 7};
    const struct FM_CustomSlotOverride policy = {&state, preview, finish};
    assert(FM_CustomSlotsHostInit(&host, NULL, 0, &policy));
    const struct FM_CustomSlotMoment recall = {.kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_Q,
        .source = c1, .destination = live};
    const FM_CustomSlotIdentity first = FM_CustomSlotsEnter(&host.slots, recall);
    assert(FM_CustomSlotsOverridePreview(&host.slots, first) && state.live == 99);
    assert(!FM_CustomSlotsOverridePreview(&host.slots, first));
    FM_CustomSlotsLeave(&host.slots, first, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    assert(host.events[1].override == FM_CUSTOM_SLOT_OVERRIDE_PREVIEW);
    assert(!FM_CustomSlotsLiveReady(&host.slots, first, &film, 1));
    assert(FM_CustomSlotsOverrideFinish(&host.slots, first, false) && state.live == 7);
    assert(FM_CustomSlotsLiveReady(&host.slots, first, &film, 1));
    assert(host.events[2].override == FM_CUSTOM_SLOT_OVERRIDE_CANCEL);
    const FM_CustomSlotIdentity second = FM_CustomSlotsEnter(&host.slots, recall);
    assert(FM_CustomSlotsOverridePreview(&host.slots, second));
    assert(FM_CustomSlotsOverrideFinish(&host.slots, second, true));
    FM_CustomSlotsLeave(&host.slots, second, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    assert(host.events[4].override == FM_CUSTOM_SLOT_OVERRIDE_COMMIT);
    assert(state.live == 99 && state.started == 2 && state.finished == 2);
}

static void commands(void)
{
    struct FM_CustomSlotsHost host;
    assert(FM_CustomSlotsHostInit(&host, NULL, 0, NULL));
    host.live[0] = 10;
    host.live[1] = 11;
    host.next_beside = FM_CUSTOM_SLOT_BESIDE_PENDING;
    const struct FM_CustomSlotCommand live_save = {FM_CUSTOM_SLOT_SAVE_LIVE, 1, NULL, 0};
    struct FM_CustomSlotResult result = FM_CustomSlotsCommand(&host.slots, &live_save);
    assert(result.native == FM_CUSTOM_SLOT_NATIVE_DONE && result.beside == FM_CUSTOM_SLOT_BESIDE_PENDING);
    const FM_CustomSlotStamp first = FM_CustomSlotsStamp(&host.slots, 1);
    result = FM_CustomSlotsCommand(&host.slots, &live_save);
    assert(FM_CustomSlotsStamp(&host.slots, 1) != first);
    host.edited = 1;
    host.edit_opening[0] = 12;
    const struct FM_CustomSlotCommand edit_save = {FM_CUSTOM_SLOT_SAVE_EDIT, 1, NULL, 0};
    host.live[0] = 13;
    result = FM_CustomSlotsCommand(&host.slots, &edit_save);
    assert(result.native == FM_CUSTOM_SLOT_NATIVE_DONE && host.live[0] == 12 && host.banks[1][0] == 13);
    const struct FM_CustomSlotWrite write = {.id = FM_Setting_WhiteBalance, .value = {FM_SETTING_NAME, {.name = "14"}}};
    const struct FM_CustomSlotCommand scoped = {FM_CUSTOM_SLOT_WRITE_BANK, 1, &write, 1};
    result = FM_CustomSlotsCommand(&host.slots, &scoped);
    assert(result.native == FM_CUSTOM_SLOT_NATIVE_DONE && host.banks[1][0] == 13 && host.banks[1][1] == 14);
    assert(host.live[0] == 12 && host.live[1] == 0 && host.selected == FM_CUSTOM_SLOT_NONE);
    host.next_native = FM_CUSTOM_SLOT_NATIVE_FAILED;
    host.next_beside = FM_CUSTOM_SLOT_BESIDE_NONE;
    result = FM_CustomSlotsCommand(&host.slots, &live_save);
    assert(result.native == FM_CUSTOM_SLOT_NATIVE_FAILED && host.banks[1][0] == 13);
    host.next_native = FM_CUSTOM_SLOT_NATIVE_INDETERMINATE;
    result = FM_CustomSlotsCommand(&host.slots, &live_save);
    assert(result.native == FM_CUSTOM_SLOT_NATIVE_INDETERMINATE && host.banks[1][0] == 13);
    const FM_CustomSlotIdentity id = result.identity;
    assert(FM_CustomSlotsOutcome(&host.slots, id, &result) && result.identity == id);
}

int main(void)
{
    banks();
    all_moments();
    order_and_supersede();
    recall_override();
    commands();
    return 0;
}
