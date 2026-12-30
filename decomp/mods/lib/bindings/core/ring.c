/* The control ring's extra choices join the stock CONTROL RING SETTING list
 * (SHOOTING MENU). The extended tables are generated from the stock rows
 * (gen_catalog.py). The framework persists the extra choice on the SD card,
 * never written to the stock setting; applying a stock entry clears it
 * (DESIGN.md). */
#include "x70mod.h"
#include "fm_event.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_action.h"
#include "x70_resources.h"
#include "x70_bitmaps.h"
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
#include "x70_walkthrough_native.h"
#include "fujimod_bindings.h"
#include "fujimod_binding_actions.h"
#include "x70_qfn.h"
#include "bindings_catalog.h"
#include "string.h"

#if FUJIMOD_HAS_CONTROL_RING
#if FUJIMOD_RING_RUNTIME_NODE
extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_menu_child ui_shooting_menu_children[];
#else
extern struct x70_menu_node ui_control_ring_menu_node;
extern const struct x70_menu_child ui_control_ring_menu_children[];
extern const struct x70_menu_record ui_control_ring_menu_records[];
#endif
extern int ui_setting_get_current_profile_value_forward(int setting, int index);

/* The stock rows and ring action slots use the same live registry that backs
 * the controls picker. */
X70_SHARED struct x70_menu_record bindings_ring_records[FUJIMOD_RING_ROWS];
X70_SHARED fujimod_binding_t fujimod_ring_bindings[FUJIMOD_RING_MOD_ACTIONS];
#define RING_CONTROL_VALUE_NAME(identifier, saved_name) , saved_name
const char *const fujimod_ring_value_names[FUJIMOD_RING_MOD_ACTIONS + 1] = {
    "exposure_compensation"
    FM_MOD_CONTROL_ACTIONS(RING_CONTROL_VALUE_NAME)
};
#undef RING_CONTROL_VALUE_NAME

X70_TEXT_RESOURCE(bindings_ring_exposure_label) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text = "EXPOSURE COMP.",
};
X70_TEXT_RESOURCE(bindings_ring_exposure_wheel) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text = "EV",
};

extern const struct x70_text_resource bindings_ring_wheel[];
extern const struct x70_text_resource bindings_ring_caption[];
/* The range below needs a slot even where no mod declares a control action. */
#define RING_TEXTS (FUJIMOD_RING_MOD_ACTIONS ? FUJIMOD_RING_MOD_ACTIONS : 1u)

/* Stock asks each dynamic row for its current title while drawing. */
static char ring_text[48];
static const char *ring_action_text(FM_ActionId id, int compact)
{
    struct FM_Action action;
    if (id == FM_ACTION_NONE ||
        FM_Action_get(id, &action) != FM_Result_DONE) return "";
    if (compact && action.short_label) return action.short_label;
    {
        const char *source = action.label.utf8;
        unsigned int index = 0;
        while (index + 1 < sizeof ring_text && source[index]) {
            ring_text[index] = source[index];
            ++index;
        }
        ring_text[index] = 0;
    }
    return ring_text;
}
static const char *wheel_text(const struct x70_text_resource *resource)
{
    unsigned int slot = (unsigned int)(resource - bindings_ring_wheel);
    return slot < FUJIMOD_RING_MOD_ACTIONS ?
        ring_action_text(bindings_action(fujimod_ring_bindings[slot]), 1) : "";
}
static const char *caption_text(const struct x70_text_resource *resource)
{
    unsigned int slot = (unsigned int)(resource - bindings_ring_caption);
    return slot < FUJIMOD_RING_MOD_ACTIONS ?
        ring_action_text(bindings_action(fujimod_ring_bindings[slot]), 0) : "";
}
const struct x70_text_resource bindings_ring_wheel[RING_TEXTS] __attribute__((used, aligned(4))) = {
    [0 ... RING_TEXTS - 1] = {.magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = wheel_text},
};
const struct x70_text_resource bindings_ring_caption[RING_TEXTS] __attribute__((used, aligned(4))) = {
    [0 ... RING_TEXTS - 1] = {.magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = caption_text},
};

/* The ring's effective CONTROL RING SETTING value: the mod key while the
 * override is active, else the stock value last applied. */
X70_SHARED volatile unsigned int bindings_ring_value;
X70_SHARED volatile int bindings_ring_status;

/* The binding a registry key enrolls, or -1 for the stock exposure entry. */
static int enrolled_binding(unsigned int key)
{
    unsigned int slot;
    if (key < FUJIMOD_RING_MOD_KEY) return -1;
    slot = key - FUJIMOD_RING_MOD_KEY;
    return slot < FUJIMOD_RING_MOD_ACTIONS ? fujimod_ring_bindings[slot] : -1;
}

static unsigned int ring_current(void *context)
{
    int binding = READ(fujimod_bindings[FUJIMOD_CONTROL_CONTROL_RING]);
    unsigned int slot;
    (void)context;
    if (binding == FUJIMOD_BINDING_EXPOSURE_COMPENSATION) return FUJIMOD_RING_EXPOSURE_KEY;
    for (slot = 0; slot < FUJIMOD_RING_MOD_ACTIONS; ++slot)
        if (binding == fujimod_ring_bindings[slot]) return FUJIMOD_RING_MOD_KEY + slot;
    return X70_MOD_VALUE_NONE;
}

static void ring_apply(void *context, unsigned int key)
{
    int binding;
    (void)context;
    if (key == FUJIMOD_RING_EXPOSURE_KEY) binding = FUJIMOD_BINDING_EXPOSURE_COMPENSATION;
    else if (bindings_action_present(enrolled_binding(key))) binding = enrolled_binding(key);
    else return;
    fujimod_binding_set(FUJIMOD_CONTROL_CONTROL_RING, binding);
}

/* A mod action this build does not enroll is hidden. */
static int ring_status(void *context, unsigned int key)
{
    int binding;
    (void)context;
    if (key == FUJIMOD_RING_EXPOSURE_KEY) return 0;
    binding = enrolled_binding(key);
    return binding >= 0 && bindings_action_present(binding) ? 0 : 3;
}

/* The option list's picture for an added choice: the action's own menu icon.
 * The stock wheel draws record word 1, which stays text. */
/* Stock's ring pictures ink a 36x25 plate where a menu row's icon inks 44x30. */
#define RING_ARTWORK_HEIGHT 25u
extern const struct x70_bitmap_resource bindings_ring_exposure_icon;
static unsigned int ring_artwork(void *context, unsigned int key)
{
    (void)context;
    return key == FUJIMOD_RING_EXPOSURE_KEY ? X70_RESOURCE_ID(bindings_ring_exposure_icon) :
        bindings_action_artwork(enrolled_binding(key));
}

struct ring_action_entry { FM_ActionId action; fujimod_binding_t binding; const char *name; };

static int ring_entry_add(struct ring_action_entry *entries, unsigned int *count,
                          FM_ActionId action, fujimod_binding_t binding, const char *name)
{
    unsigned int index;
    if (!name || !*name || binding <= FUJIMOD_BINDING_STOCK || binding >= FUJIMOD_BINDING_COUNT)
        return -1;
    for (index = 0; index < *count; ++index) {
        if (entries[index].binding == binding)
            return entries[index].action == action ? 0 : -1;
        if (action != FM_ACTION_NONE && entries[index].action == action) return -1;
    }
    if (*count >= FUJIMOD_RING_MOD_ACTIONS) return -1;
    entries[*count].action = action;
    entries[*count].binding = binding;
    entries[*count].name = name;
    ++*count;
    return 0;
}

static int ring_collect_actions(void)
{
    struct ring_action_entry entries[FUJIMOD_RING_MOD_ACTIONS];
    FM_ActionId action;
    unsigned int count = 0, index;
    for (action = FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_CONTROL);
         action != FM_ACTION_NONE;
         action = FM_Action_nextAssignable(action, FM_ASSIGN_CONTROL)) {
        const char *name = FM_Action_name(action);
        fujimod_binding_t binding = fujimod_binding_from_name(name);
        if (ring_entry_add(entries, &count, action, binding, name)) return -1;
    }
    if (count != FUJIMOD_RING_MOD_ACTIONS) return -1;
    for (index = 0; index < count; ++index) {
        fujimod_ring_bindings[index] = entries[index].binding;
        if (strcmp(entries[index].name, fujimod_ring_value_names[index + 1])) return -1;
    }
    return 0;
}

static void ring_record_copy(struct x70_menu_record *destination,
                             const struct x70_menu_record *source)
{
    unsigned int word;
    for (word = 0; word < sizeof destination->word / sizeof destination->word[0]; ++word)
        destination->word[word] = source->word[word];
}

static int ring_build_tables(void)
{
    unsigned int row, slot, base = FUJIMOD_RING_STOCK_ROWS;
    if (ring_collect_actions()) return -1;
    for (row = 0; row < FUJIMOD_RING_STOCK_ROWS; ++row) {
        ring_record_copy(&bindings_ring_records[row], &fujimod_ring_record_templates[row]);
    }
    ring_record_copy(&bindings_ring_records[base], &fujimod_ring_record_templates[base]);
    for (slot = 0; slot < FUJIMOD_RING_MOD_ACTIONS; ++slot) {
        struct x70_menu_record *record = &bindings_ring_records[base + 1 + slot];
        ring_record_copy(record, &fujimod_ring_action_template);
#if FUJIMOD_RING_CAPTION_WORD == 3
        record->word[1] = (int)&bindings_ring_wheel[slot];
        record->word[3] = (int)&bindings_ring_caption[slot];
#else
        record->word[1] = (int)&bindings_ring_caption[slot];
#endif
    }
    return 0;
}

/* Called before stock applies `key`, so the profile still holds the old
 * value: write the key after clearing the binding. */
static void ring_clear(void *context, unsigned int key)
{
    (void)context;
    if (READ(fujimod_bindings[FUJIMOD_CONTROL_CONTROL_RING]) != FUJIMOD_BINDING_STOCK) {
        fujimod_binding_set(FUJIMOD_CONTROL_CONTROL_RING, FUJIMOD_BINDING_STOCK);
    }
    WRITE(bindings_ring_value, key);
}

/* Called by fujimod_binding_set for the ring (settings load or a choice). */
void bindings_ring_changed(void)
{
    unsigned int key = ring_current(0);
    WRITE(bindings_ring_value, key != X70_MOD_VALUE_NONE ? key :
          (unsigned int)ui_setting_get_current_profile_value_forward(FUJIMOD_RING_SETTING, 0));
}

X70_STOCK_CHOICE(ring_override, FUJIMOD_RING_SETTING, FUJIMOD_RING_EXPOSURE_KEY,
    "control_ring", fujimod_ring_value_names,
    .current=ring_current, .apply=ring_apply, .clear=ring_clear, .status=ring_status,
    .artwork=ring_artwork, .artwork_height=RING_ARTWORK_HEIGHT);

#if FUJIMOD_RING_RUNTIME_NODE
/* The SHOOTING MENU row opens a kind-0 list of the ring setting that no named
 * stock symbol identifies. Reach it through the named shooting menu's stock
 * row, check it is the generator's node with its stock tables, and attach
 * the extended tables before any menu opens. */
static int ring_attach(void)
{
    const struct x70_menu_child *child;
    struct x70_menu_node *node = 0;
    if ((unsigned int)&ui_shooting_menu_node != FUJIMOD_RING_PARENT_NODE) return -1;
    for (child = ui_shooting_menu_children; child->key != X70_MENU_CHILD_END_KEY; ++child)
        if (child->key == FUJIMOD_RING_PARENT_KEY) { node = child->node; break; }
    if ((unsigned int)node != FUJIMOD_RING_NODE || node->id_8 != FUJIMOD_RING_SETTING
        || (unsigned int)node->children_18 != FUJIMOD_RING_STOCK_CHILDREN
        || (unsigned int)node->records_1c != FUJIMOD_RING_STOCK_RECORDS) return -1;
    node->children_18 = (struct x70_menu_child *)fujimod_ring_children;
    node->records_1c = bindings_ring_records;
    return 0;
}
#endif

static void ring_init(void)
{
    if (ring_build_tables()) {
        WRITE(bindings_ring_status, -1);
        return;
    }
    WRITE(bindings_ring_status, ring_override_register());
#if FUJIMOD_RING_RUNTIME_NODE
    if (ring_attach()) WRITE(bindings_ring_status, -1);
#endif
}
FM_ON(FM_BootScreenOn, ring_init);

static void ring_boot(void)
{
    bindings_ring_changed();
}
FM_ON(FM_BootScreenOn, ring_boot);

#if !FUJIMOD_RING_RUNTIME_NODE
X70_MENU_NODE_WORD(ui_control_ring_menu_node, 0x18, fujimod_ring_children, ui_control_ring_menu_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_control_ring_menu_node, 0x1c, bindings_ring_records, ui_control_ring_menu_records, FM_PHASE_MAIN);
#endif

/* Walkthrough observation of the extended stock list (unloaded). */
NATIVE_LAYOUT;
NATIVE_SETTING(bindings_ring_native, bindings_ring_native, FUJIMOD_RING_NODE, FUJIMOD_RING_SETTING,
               (const unsigned int *)fujimod_ring_children, 0, FUJIMOD_RING_ROWS, 0, 0, 0,
               (unsigned int)&bindings_ring_value, 1, FUJIMOD_RING_PARENT_NODE,
               FUJIMOD_RING_PARENT_KEY);

#endif
