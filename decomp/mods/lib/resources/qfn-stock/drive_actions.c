/* DRIVE in Q and Fn through the action "drive" where a body attaches stock
 * DRIVE as an action: its options, mod extensions included, and every change
 * go through lib/actions, so choosing a stock DRIVE clears an extension.
 * Stock choices keep their own captions, artwork and availability. */
#include "qfn_stock_selection.generated.h"

#if FM_QFN_STOCK_DRIVE_ACTION
#include "x70mod.h"
#include "fujimod_actions.h"
#include "fm_actions.h"
#include "fm_event.h"
#include "stock_actions.h"
#include "x70_action_resources.h"
#include "x70_resources.h"
#include "x70_menu.h"
#include "x70_stock_actions.h"
#include "string.h"
#include "fm_stock_display.h"

/* Extension keys are wider than a Q/Fn key: these 32-bit keys stand in. */
#define EXTENSION_BASE (0xffu << 24)
/* Stock DRIVE value of DR BKT, the last bracket. Mod DRIVE modes follow it,
 * where later bodies list FOCUS BKT. */
#define DR_BKT 5u
#define OPTION_LIMIT 16u
#define EXTENSION_LIMIT 4u

static struct FM_ActionRef drive;
X70_SHARED static const struct qfn_stock_action *stock_drive;
/* The options, in Q/Fn order, read on the first Q/Fn use: listing them
 * through lib/actions reads every option's availability, which the provider
 * answers only on the UI task. */
X70_SHARED static FM_ActionKey keys[OPTION_LIMIT];
X70_SHARED static unsigned int key_count;
X70_SHARED static struct FM_ActionChoice extensions[EXTENSION_LIMIT];
X70_SHARED static unsigned int extension_count;
/* Fn and the DRIVE key's list label a row with its column resource. A stock
 * DRIVE choice whose stock caption is its icon alone gets one: the icon, then
 * the name its stock choice text gives (the body's stock-choice-inputs). */
#define NAME_LIMIT 24u
X70_SHARED static char stock_texts[OPTION_LIMIT][NAME_LIMIT + 4];
X70_SHARED static struct x70_stock_prefix_resource stock_rows[OPTION_LIMIT];

static uint32_t narrow(FM_ActionKey key)
{
    return key <= UINT32_MAX ? (uint32_t)key : EXTENSION_BASE | (uint32_t)(key >> 32) << 12 | (uint32_t)(key & 0xfffu);
}

static const struct FM_ActionChoice *extension(unsigned int key)
{
    unsigned int index;
    for (index = 0; index < extension_count; ++index)
        if (narrow(extensions[index].key) == key) return &extensions[index];
    return 0;
}

static int read_options(void);
static void name_stock_rows(const struct qfn_stock_action *stock);

/* Until the options read, Q/Fn falls back to stock's own DRIVE. */
static int ready(void)
{
    if (!key_count && read_options()) name_stock_rows(stock_drive);
    return key_count != 0;
}

static unsigned int count(const struct fujimod_action *a)
{
    return ready() ? key_count : x70_stock_action_native_ops.count(a);
}

static unsigned int key(const struct fujimod_action *a, unsigned int index)
{
    if (!ready()) return x70_stock_action_native_ops.key(a, index);
    return index < key_count ? narrow(keys[index]) : ACTION_VALUE_NONE;
}

static unsigned int current(const struct fujimod_action *a)
{
    FM_ActionKey value;
    (void)a;
    return FM_ActionsCurrent(drive, &value) && value != FM_ACTION_NO_KEY ? narrow(value) : ACTION_VALUE_NONE;
}

static int allowed(const struct fujimod_action *a, unsigned int value)
{
    const struct FM_ActionChoice *choice = extension(value);
    return choice ? choice->allowed : x70_stock_action_native_ops.allowed(a, value);
}

static void apply(const struct fujimod_action *a, unsigned int value)
{
    struct FM_ActionDescription action;
    struct FM_ActionRequest request;
    unsigned int index;
    if (!ready()) {
        x70_stock_action_native_ops.apply(a, value);
        return;
    }
    for (index = 0; index < key_count && narrow(keys[index]) != value; ++index) {}
    if (index == key_count || !FM_ActionsDescribe(drive, &action)) return;
    request = FM_ActionsApply(drive, (struct FM_ActionSelection){keys[index], action.revision});
    if (request.admission == FM_ACTION_ACCEPTED) FM_ActionsRelease(request.token);
}

static void caption(const struct fujimod_action *a, unsigned int value, char *out, unsigned int capacity)
{
    const struct FM_ActionChoice *choice = extension(value);
    unsigned int used = 0;
    const char *text;
    if (!choice) {
        x70_stock_action_native_ops.caption(a, value, out, capacity);
        return;
    }
    if (!out || !capacity) return;
    for (text = choice->caption.utf8 ? choice->caption.utf8 : ""; *text && used + 1 < capacity; ++text)
        out[used++] = *text;
    out[used] = 0;
}

static unsigned int artwork(const struct fujimod_action *a, unsigned int value)
{
    const struct FM_ActionChoice *choice = extension(value);
    if (!choice) return x70_stock_action_native_ops.artwork(a, value);
    return choice->menu_artwork.kind == FM_ACTION_ART_GLYPH ? x70_action_resource_artwork(choice->menu_artwork.glyph) : 0;
}

static const char *name(const struct fujimod_action *a, unsigned int value)
{
    const struct FM_ActionChoice *choice = extension(value);
    return choice ? choice->saved_name : x70_stock_action_native_ops.name(a, value);
}

static unsigned int named(const struct fujimod_action *a, const char *value)
{
    unsigned int index;
    for (index = 0; value && index < extension_count; ++index)
        if (!strcmp(extensions[index].saved_name, value)) return narrow(extensions[index].key);
    return x70_stock_action_native_ops.named(a, value);
}

static const char *label(const struct fujimod_action *a)
{
    return x70_stock_action_native_ops.label(a);
}

static void tile_value(unsigned int value, struct x70_menu_qtile_value *tile)
{
    const struct FM_ActionChoice *choice = extension(value);
    if (!choice || choice->q_value_artwork.kind != FM_ACTION_ART_GLYPH) return;
    tile->primary = choice->q_value_artwork.glyph;
    tile->secondary = 0;
}

/* The edited Q tile and the Fn column draw this, not the tile value. */
static unsigned int column_resource(unsigned int value)
{
    const struct FM_ActionChoice *choice = extension(value);
    unsigned int index;
    (void)ready();
    if (choice)
        return choice->q_value_artwork.kind == FM_ACTION_ART_GLYPH ?
            x70_action_resource_artwork(choice->q_value_artwork.glyph) : 0;
    for (index = 0; index < key_count && narrow(keys[index]) != value; ++index) {}
    return index < key_count && stock_rows[index].suffix ? X70_RESOURCE_ID(stock_rows[index].resource) : 0;
}

static void name_stock_rows(const struct qfn_stock_action *stock)
{
    unsigned int index;
    int at;
    for (index = 0; index < key_count; ++index) {
        const struct qfn_stock_value *value;
        if (extension(narrow(keys[index])) || !stock->values ||
            (at = qfn_stock_index(stock, narrow(keys[index]))) < 0) continue;
        value = &stock->values[at];
        if (!value->text || !value->caption || strlen(value->text) > NAME_LIMIT) continue;
        stock_rows[index] = (struct x70_stock_prefix_resource){
            .resource = {.magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = x70_text_stock_prefix,
                .row_label = X70_TEXT_ROW_LIST},
            .source = value->caption, .suffix = value->text,
            .buffer = stock_texts[index], .capacity = sizeof stock_texts[index]};
    }
}

static uint32_t live_view_artwork(void *self)
{
    (void)self;
    if (!extension_count || !x70_menu_rec_without_active_menu())
        return 0;
    return column_resource(current(0));
}
FM_STOCK_DISPLAY_ADD(160, live_view, FM_STOCK_DISPLAY_PLACE_DRIVE, live_view_artwork, 0);

static const struct fujimod_action_ops ops = {count, key, current, allowed, apply, caption, artwork, name, named, label};
X70_SHARED static struct x70_stock_action_override override = {
    .ops = &ops, .column_resource = column_resource, .tile_value = tile_value};

/* lib/actions lists stock options, then extensions; Q/Fn lists the
 * extensions after DR BKT. */
static int read_options(void)
{
    struct FM_ActionDescription action;
    struct FM_ActionChoice choice;
    unsigned int index, split = 0, stock = 0;
    extension_count = 0;
    if (!drive.declaration || !FM_ActionsDescribe(drive, &action) || action.option_count > OPTION_LIMIT) return 0;
    for (index = 0; index < action.option_count; ++index) {
        if (!FM_ActionsOption(drive, action.revision, index, &choice)) return 0;
        if (!choice.extension) {
            keys[stock++] = choice.key;
            if (choice.key == DR_BKT) split = stock;
        } else if (extension_count < EXTENSION_LIMIT) {
            extensions[extension_count++] = choice;
        } else {
            return 0;
        }
    }
    if (!split) split = stock;
    memmove(&keys[split + extension_count], &keys[split], (stock - split) * sizeof keys[0]);
    for (index = 0; index < extension_count; ++index) keys[split + index] = extensions[index].key;
    key_count = stock + extension_count;
    return 1;
}

/* After FM_BootScreenOn, where a body attaches the action and its
 * extensions join it. */
static void attach(void)
{
    unsigned int index;
    drive = FM_ActionsFind("drive");
    if (!drive.declaration) return;
    for (index = 0; index < qfn_stock_action_count; ++index)
        if (qfn_stock_actions[index].current == qfn_stock_drive_current) {
            stock_drive = &qfn_stock_actions[index];
            override.setting = stock_drive->setting;
            (void)x70_stock_action_override_register(&override);
            return;
        }
}
FM_ON(FM_BootBackground, attach);
#endif
