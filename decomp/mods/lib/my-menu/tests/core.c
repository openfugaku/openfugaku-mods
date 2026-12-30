#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "conformance.h"
#include "fake_providers.h"
#include "fm_mod_menu.h"
#include "fm_menu_declarations.h"
#include "fm_mod_declarations.h"
#include "../runtime.c"
#include "../../my-menu-slots/slots.c"

static struct FM_MyMenu scratch, edited;
static jsmntok_t tokens[FM_MY_MENU_TOKENS];
static char bytes[FM_MY_MENU_DOCUMENT_SIZE];
static struct x70_settings_file *enrolled;
static int load_status;
static unsigned int saves;
static bool refuse_save;
static struct decode_workspace decode_storage;
static struct FM_FakeMenuProvider fake;
static FM_MenuId stock_id;
static FM_MenuId requested_focus;
static enum FM_MyMenuViewRequest opened;

int x70_settings_register(struct x70_settings_file *file, int period)
{
    if (file == &my_menu_slots_settings) return 0;
    assert(period == 300 && !strcmp(file->filename, "MYMENU.JSN"));
    enrolled = file;
    return 0;
}

static unsigned int slot_saves;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    assert(file == &my_menu_slots_settings && !ticket);
    ++slot_saves;
}

int x70_settings_load_status(const struct x70_settings_file *file)
{
    assert(file == enrolled);
    return load_status;
}

bool FM_NativeSettingsReadStamp(const struct x70_settings_file *file, struct FM_NativeSettingsStamp *stamp)
{
    assert(file == enrolled);
    *stamp = (struct FM_NativeSettingsStamp){.medium = 7};
    return true;
}

bool FM_NativeSettingsCheckStamp(const struct x70_settings_file *file, struct FM_NativeSettingsStamp stamp)
{
    assert(file == enrolled && stamp.medium == 7);
    return load_status == 1;
}

static int load_document(const char *text, int length)
{
    int status = enrolled->named_document->decode(text, length, &decode_storage);
    if (status != -16) load_status = status ? status : 1;
    return status;
}

bool FM_NativeSettingsSaveOn(struct x70_settings_file *file, FM_SettingsMedium medium)
{
    assert(file == enrolled && medium == 7);
    if (refuse_save) return false;
    ++saves;
    return true;
}

static FM_MenuId resolve(void *context, const char *name)
{
    (void)context;
    return !strcmp(name, "stock:shooting.film_simulation") ? stock_id : FM_MENU_NONE;
}

static const char *name(void *context, FM_MenuId id)
{
    (void)context;
    return id == stock_id ? "stock:shooting.film_simulation" : NULL;
}

static bool pinnable(void *context, FM_MenuId id)
{
    (void)context;
    return id == stock_id;
}

static FM_MenuId focus(void *context)
{
    (void)context;
    return requested_focus;
}

static void open_view_test(void *context, enum FM_MyMenuViewRequest view)
{
    (void)context;
    opened = view;
}

static const struct FM_MyMenuIdentity identity = {NULL, resolve, name, pinnable};
static const struct FM_MyMenuFrontend config = {
    .identity = &identity, .focused = focus, .open = open_view_test,
};

void Lens_text(struct FM_Text *out)
{
    FM_Fake_text(out, "35 mm");
}

static void tree(FM_MenuId id)
{
    stock_id = id;
    FM_FakeMenuProvider_init(&fake);
    struct FM_FakeNode *stock = FM_FakeMenuProvider_add(&fake, id, FM_MENU_NONE);
    stock->node.kind = FM_MenuKind_VALUE;
    FM_Fake_text(&stock->node.label, "FILM SIMULATION");
    struct FM_FakeNode *link = FM_FakeMenuProvider_add(&fake, id + 1, FM_MENU_NONE);
    link->node.kind = FM_MenuKind_LINK;
    link->node.target = id;
    fake.root = FM_MENU_my_menu;
    FM_MenuBody_publish();
    FM_MyMenu_providersChanged();
}

static int encode_to_bytes(const struct FM_MyMenu *model)
{
    struct x70_json_writer w = X70_JSON_WRITER(bytes, sizeof(bytes));
    assert(!FM_MyMenu_encode(model, &w));
    int length = x70_json_finish(&w);
    assert(length > 0);
    return length;
}

#if FM_MY_MENU_PROFILES > 1
/* C2 opens the first profile, every other slot the active second one. */
static void test_slots(const struct FM_MyMenu *model)
{
    static const char saved[] = "{\"c2\":\"default\",\"c7\":\"gone\"}";
    struct x70_json_writer w = X70_JSON_WRITER(bytes, sizeof(bytes));
    assert(!strcmp(FM_MyMenu_slotStep(1, 0), "GLOBAL") && !FM_MyMenu_showSlot(1) && !FM_MyMenu_slotStep(7, 0));
    assert(slots_decode("{\"c8\":\"default\"}", 16) == -22 && slots_decode("{\"c1\":1}", 8) == -22);
    assert(!slots_decode(saved, sizeof saved - 1));
    assert(FM_MyMenu_showSlot(1) && FM_MyMenu_active(model) == &model->profiles[0]);
    assert(!FM_MyMenu_showSlot(6) && !FM_MyMenu_showSlot(-1) && !FM_MyMenu_showSlot(0));
    assert(!slots_encode(&w) && x70_json_finish(&w) > 0 && !strcmp(bytes, saved));
    const unsigned int before = slot_saves;
    assert(!strcmp(FM_MyMenu_slotStep(0, -1), FM_MyMenu_string(model, model->profiles[1].name)));
    assert(!strcmp(FM_MyMenu_slotStep(0, 1), "GLOBAL") && slot_saves == before + 2);
    assert(!strcmp(FM_MyMenu_slotStep(6, 1), FM_MyMenu_string(model, model->profiles[0].name)));
}
#endif

static void test_operations(void)
{
    FM_MyMenu_defaults(&scratch);
    assert(FM_MyMenu_deleteProfile(&scratch) == FM_MY_MENU_LAST_PROFILE);
    assert(FM_MyMenu_renameProfile(&scratch, "PORTRAIT") == FM_MY_MENU_CHANGED);
    assert(!strcmp(FM_MyMenu_string(&scratch, FM_MyMenu_active(&scratch)->id), "default"));
    assert(FM_MyMenu_setIcon(&scratch, "portrait") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setPinShortcut(&scratch, "off") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setPinDots(&scratch, false) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_pin(&scratch, "mod:lens") == FM_MY_MENU_CHANGED);
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(&scratch);
    assert(profile->count == 2 && !strcmp(FM_MyMenu_string(&scratch, profile->entries[0].reference), "#PINNED"));
    assert(FM_MyMenu_pin(&scratch, "mod:lens") == FM_MY_MENU_UNCHANGED);
    unsigned int capacity = 0;
    assert(FM_MyMenu_pinCount(&scratch, profile, &capacity) == 1 && capacity == FM_MY_MENU_ENTRIES - 1);
    assert(FM_MyMenu_unpin(&scratch, "mod:lens") == FM_MY_MENU_CHANGED && !profile->count);
    assert(!FM_MyMenu_pinCount(&scratch, profile, &capacity) && capacity == FM_MY_MENU_ENTRIES - 1);
    assert(FM_MyMenu_pin(&scratch, "mod:lens") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_renameSection(&scratch, profile->entries[0].uid, "LENSES") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_toggle(&scratch, "mod:lens") == FM_MY_MENU_CHANGED);
    assert(profile->count == 1 && !strcmp(FM_MyMenu_string(&scratch, profile->entries[0].reference), "#LENSES"));
    assert(FM_MyMenu_unpin(&scratch, "mod:lens") == FM_MY_MENU_UNCHANGED);

#if FM_MY_MENU_PROFILES > 1
    assert(FM_MyMenu_newProfile(&scratch, "street", "STREET") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setActive(&scratch, "street") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_deleteProfile(&scratch) == FM_MY_MENU_CHANGED);
    assert(!strcmp(FM_MyMenu_string(&scratch, FM_MyMenu_active(&scratch)->id), "default"));
#endif
    for (unsigned int i = 1; i < FM_MY_MENU_ENTRIES; ++i)
        assert(FM_MyMenu_addSection(&scratch, "MORE") == FM_MY_MENU_CHANGED);
    unsigned int revision = scratch.header.revision;
    assert(FM_MyMenu_pin(&scratch, "mod:lens") == FM_MY_MENU_FULL);
    assert(scratch.header.revision == revision);
}

/* Reviewed X-T20 occurrences and declared names from the cap24 selection.
 * Profiles share some favorites and each starts with a section heading. */
static const char *const references[] = {
    "stock:shooting.image_size", "stock:shooting.image_quality",
    "stock:shooting.raw_recording", "stock:shooting.film_simulation",
    "stock:shooting.grain_effect", "stock:shooting.dynamic_range",
    "stock:shooting.white_balance", "stock:shooting.highlight_tone",
    "stock:shooting.shadow_tone", "stock:shooting.noise_reduction",
    "stock:shooting.long_exposure_nr", "stock:shooting.lens_modulation_optimizer",
    "stock:shooting.color_space", "stock:shooting.pixel_mapping",
    "mod:shape_aspect", "mod:shape_desqueeze", "mod:shape_guideline",
    "mod:clarity", "mod:film_grain_effect", "mod:film_grain_size",
    "mod:color_chrome_effect", "mod:halation_strength", "mod:halation_color",
    "mod:halation_size", "mod:monochromatic_warm_cool", "mod:monochromatic_magenta_green",
    "mod:menu_animations", "mod:opacity_menu", "mod:opacity_indicators",
    "mod:date_stamp_format", "mod:date_stamp_corner", "mod:borders_style",
};

static void test_full_file(void)
{
    FM_MyMenu_defaults(&scratch);
    unsigned int reference_count = sizeof(references) / sizeof(*references);
    char id[FM_MY_MENU_KEY_SIZE];
    const char *heading = "LUMIÈRE \"DOUCE\"";
    for (unsigned int i = 0; i < FM_MY_MENU_PROFILES; ++i) {
        snprintf(id, sizeof(id), "profile_%u", i);
        if (i) {
            assert(FM_MyMenu_newProfile(&scratch, id, "PORTRAIT") == FM_MY_MENU_CHANGED);
            assert(FM_MyMenu_setActive(&scratch, id) == FM_MY_MENU_CHANGED);
        }
        assert(FM_MyMenu_addSection(&scratch, heading) == FM_MY_MENU_CHANGED);
        for (unsigned int j = 1; j < FM_MY_MENU_ENTRIES; ++j)
            assert(FM_MyMenu_pin(&scratch, references[(j + i) % reference_count]) == FM_MY_MENU_CHANGED);
    }
    assert(FM_MyMenu_newProfile(&scratch, "overflow", "OVERFLOW") == FM_MY_MENU_FULL);
    int length = encode_to_bytes(&scratch);
    printf("capacity %ux%u: %d of %u document bytes; pool %u of %u; model %zu; tokens %zu\n",
           FM_MY_MENU_PROFILES, FM_MY_MENU_ENTRIES, length, FM_MY_MENU_DOCUMENT_SIZE,
           scratch.header.pool_used, FM_MY_MENU_POOL_SIZE, sizeof scratch, sizeof tokens);
    assert(!FM_MyMenu_decode(&edited, tokens, bytes, length));
    assert(edited.header.count == FM_MY_MENU_PROFILES);
    assert(FM_MyMenu_active(&edited)->count == FM_MY_MENU_ENTRIES);
    assert(!strcmp(FM_MyMenu_string(&edited, FM_MyMenu_active(&edited)->entries[0].reference) + 1,
                   heading));
#if FM_MY_MENU_PROFILES > 1
    assert(edited.profiles[0].entries[0].reference == edited.profiles[1].entries[0].reference);
#endif
}

static void test_distinct_references(void)
{
    FM_MyMenu_defaults(&scratch);
    for (unsigned int i = 0; i < FM_MY_MENU_PROFILES; ++i) {
        char id[FM_MY_MENU_KEY_SIZE];
        snprintf(id, sizeof(id), "unique_%u", i);
        if (i) {
            assert(FM_MyMenu_newProfile(&scratch, id, "FIELD WORK") == FM_MY_MENU_CHANGED);
            assert(FM_MyMenu_setActive(&scratch, id) == FM_MY_MENU_CHANGED);
        }
        assert(FM_MyMenu_addSection(&scratch, "EXPOSURE") == FM_MY_MENU_CHANGED);
        for (unsigned int j = 1; j < FM_MY_MENU_ENTRIES; ++j) {
            char reference[FM_MY_MENU_TEXT_SIZE];
            snprintf(reference, sizeof(reference), "stock:shooting.white_balance_%03u",
                     i * FM_MY_MENU_ENTRIES + j);
            assert(FM_MyMenu_pin(&scratch, reference) == FM_MY_MENU_CHANGED);
        }
    }
    int length = encode_to_bytes(&scratch);
    printf("distinct references: %d bytes; pool %u\n", length, scratch.header.pool_used);
    assert(!FM_MyMenu_decode(&edited, tokens, bytes, length));
    assert(edited.header.pool_used == scratch.header.pool_used);
}

static const char input[] =
    "{\"foreign\":false,\"my_menu\":{\"version\":2,\"active\":\"default\",\"pin_dots\":true,"
    "\"pin_shortcut\":\"af_lock_button\",\"extra\":{ \"opaque\": [1e2, null] },"
    "\"profiles\":[{\"id\":\"default\",\"name\":\"MY MENU\",\"icon\":\"none\",\"other\":\"\\u00e9\","
    "\"entries\":[{\"uid\":11,\"ref\":\"#START\"},{\"uid\":12,\"ref\":\"mod:lens\"},"
    "{\"uid\":13,\"ref\":\"future:opaque\",\"extra\":{ \"odd\": true }},"
    "{\"uid\":14,\"ref\":\"stock:shooting.film_simulation\"}]}"
#if FM_MY_MENU_PROFILES > 1
    ",{\"id\":\"alternate\",\"name\":\"ALTERNATE\",\"icon\":\"none\",\"entries\":[]}"
#endif
    "]}}";

static void test_tree_and_lossless(void)
{
    tree(0x1020);
    FM_MyMenu_configure(&config);
    start();
    assert(!FM_MyMenu_model());
    assert(!load_document(input, sizeof(input) - 1));
    const struct FM_MyMenu *model = FM_MyMenu_model();
    assert(model);
    assert(!strcmp(FM_MyMenu_name(&identity, stock_id + 1), "stock:shooting.film_simulation"));
    assert(!FM_MyMenu_name(&identity, FM_MENU_my_menu));
    assert(!FM_MyMenu_name(&identity, FM_MENU_my_menu__customize__my_menu_open_editor));
    assert(FM_MyMenu_resolve(&identity, "mod:my_menu") == FM_MENU_NONE);
#ifdef FM_MENU_lens
    assert(FM_MyMenu_resolve(&identity, "mod:lens") == FM_MENU_lens);
    assert(!strcmp(FM_MyMenu_name(&identity, FM_MENU_lens), "mod:lens"));
#else
    assert(FM_MyMenu_resolve(&identity, "mod:lens") == FM_MENU_NONE);
#endif
    FM_MenuId group = FM_Menu_getChildId(FM_MENU_my_menu, 1);
    assert(FM_Id_item(group) == 11);
    FM_MenuId stock_row = FM_Id_make(FM_MENU_my_menu__rows, 14);
    assert(FM_Menu_getParentId(stock_row) == group);
    assert(FM_Menu_checkRegistered() == FM_MenuConformance_OK);
    struct FM_MenuNode node;
    assert(FM_Menu_getNode(stock_row, &node) == FM_Result_DONE);
    assert(node.kind == FM_MenuKind_LINK && node.target == stock_id && node.id == stock_row);

    unsigned int pool_before = model->header.pool_used;
    uint32_t revision = model->header.revision;
    struct FM_MyMenu *editing = FM_MyMenu_beginEdit();
    assert(editing && !FM_MyMenu_beginEdit());
    assert(FM_MyMenu_move(editing, 14, 1) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_renameProfile(editing, "CANCELED") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setPinDots(editing, false) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setIcon(editing, "portrait") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setPinShortcut(editing, "off") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setOpenTo(editing, "my_menu") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_setOpenTo(editing, "") == FM_MY_MENU_INVALID);
    assert(FM_MyMenu_rowFocus(current_rows(), 14, 0) == 14);
    assert(model->header.pool_used > pool_before);
#if FM_MY_MENU_PROFILES > 1
    assert(FM_MyMenu_setActive(editing, "alternate") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_renameProfile(editing, "OTHER") == FM_MY_MENU_INVALID);
    assert(FM_MyMenu_setActive(editing, "default") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_deleteProfile(editing) == FM_MY_MENU_CHANGED);
#endif
    FM_MyMenu_cancelEdit();
    assert(model->header.revision == revision && model->header.pool_used == pool_before);
    assert(model->header.pin_dots && !strcmp(FM_MyMenu_string(model, model->header.pin_shortcut),
                                            "af_lock_button"));
    assert(!strcmp(FM_MyMenu_string(model, model->header.open_to), FM_MY_MENU_OPEN_LAST));
    assert(!strcmp(FM_MyMenu_string(model, FM_MyMenu_active(model)->name), "MY MENU"));
    assert(!strcmp(FM_MyMenu_string(model, FM_MyMenu_active(model)->icon), "none"));
    assert(FM_MyMenu_active(model)->entries[3].uid == 14);

    editing = FM_MyMenu_beginEdit();
    assert(editing && FM_MyMenu_move(editing, 14, 1) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_renameProfile(editing, "FIRST") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_renameProfile(editing, "FINAL") == FM_MY_MENU_CHANGED);
    unsigned int grown = model->header.pool_used;
    assert(FM_MyMenu_commitEdit());
    assert(model->header.revision == revision + 1 && model->header.pool_used < grown);
    assert(saves == 1 && FM_MyMenu_rowFocus(current_rows(), 14, 0) == 14);
    assert(FM_Menu_getChildId(group, 0) == stock_row);

    int length = encode_to_bytes(model);
    assert(strstr(bytes, "\"extra\":{ \"opaque\": [1e2, null] }"));
    assert(strstr(bytes, "\"other\":\"\\u00e9\""));
    assert(strstr(bytes, "\"foreign\":false"));
    assert(!FM_MyMenu_decode(&scratch, tokens, bytes, length));
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(&scratch);
    assert(profile->entries[1].uid == 14 && profile->entries[2].uid == 12);
    assert(profile->entries[3].uid == 13 && !strcmp(FM_MyMenu_string(&scratch, profile->entries[3].reference), "future:opaque"));
    assert(strstr(bytes, "\"extra\":{ \"odd\": true }"));

    tree(0x1077);
    assert(FM_Menu_getNode(stock_row, &node) == FM_Result_DONE && node.target == 0x1077);
    assert(FM_MyMenu_rowFocus(current_rows(), 14, 0) == 14);
    refuse_save = true;
    pool_before = model->header.pool_used;
    revision = model->header.revision;
    assert(FM_MyMenu_toggleNode(stock_id) == FM_MY_MENU_INVALID);
    assert(FM_MyMenu_active(model)->entries[1].uid == 14);
    next_profile(0);
    assert(model->header.active == 0 && model->header.revision == revision);
    assert(model->header.pool_used == pool_before && saves == 1);
    refuse_save = false;
    editing = FM_MyMenu_beginEdit();
    assert(editing && FM_MyMenu_remove(editing, 14) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_commitEdit());
#ifdef FM_MENU_lens
    assert(FM_MyMenu_rowFocus(current_rows(), 14, 1) == 12);
#else
    assert(FM_MyMenu_rowFocus(current_rows(), 14, 1) == 0);
#endif
#if FM_MY_MENU_PROFILES > 1
    next_profile(0);
    assert(saves == 3 && FM_MyMenu_rowFocus(current_rows(), 12, 0) == 0);
#endif
    open_editor(0);
    assert(opened == FM_MY_MENU_OPEN_EDITOR);
    open_add_items(0);
    assert(opened == FM_MY_MENU_OPEN_ADD_ITEMS);
    open_settings(0);
    assert(opened == FM_MY_MENU_OPEN_SETTINGS);
    requested_focus = stock_id + 1;
    pin_toggle(0);
    const struct FM_MyMenuProfile *active_profile = FM_MyMenu_active(model);
    assert(FM_MyMenu_resolve(&identity, FM_MyMenu_string(model, active_profile->entries[active_profile->count - 1].reference)) == stock_id);
#if FM_MY_MENU_PROFILES > 1
    /* A shown profile takes the edits; the saved choice stays, until another is chosen. */
    assert(model->header.active == 1 && !FM_MyMenu_show(-1) && FM_MyMenu_show(0));
    assert(FM_MyMenu_active(model) == &model->profiles[0]);
    editing = FM_MyMenu_beginEdit();
    assert(editing && FM_MyMenu_renameProfile(editing, "SHOWN") == FM_MY_MENU_CHANGED && FM_MyMenu_commitEdit());
    assert(!strcmp(FM_MyMenu_string(model, model->profiles[0].name), "SHOWN"));
    assert(model->header.active == 1 && model->header.shown == 1);
    editing = FM_MyMenu_beginEdit();
    assert(editing);
    FM_MyMenu_cancelEdit();
    assert(model->header.active == 1 && model->header.shown == 1);
    next_profile(0);
    assert(model->header.active == 1 && !model->header.shown);
    assert(FM_MyMenu_show(0) && !FM_MyMenu_show(-1) && FM_MyMenu_active(model) == &model->profiles[1]);
    test_slots(model);
    assert(!FM_MyMenu_beginProfileEdit("missing"));
    editing = FM_MyMenu_beginProfileEdit("default");
    assert(editing && FM_MyMenu_renameProfile(editing, "INACTIVE") == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_commitEdit());
    assert(!strcmp(FM_MyMenu_string(model, FM_MyMenu_active(model)->id), "alternate"));
    assert(!strcmp(FM_MyMenu_string(model, model->profiles[0].name), "INACTIVE"));
    editing = FM_MyMenu_beginProfileEdit("default");
    assert(editing && FM_MyMenu_deleteProfile(editing) == FM_MY_MENU_CHANGED);
    FM_MyMenu_cancelEdit();
    assert(model->header.count == 2 && model->header.active == 1);
    editing = FM_MyMenu_beginProfileEdit("default");
    assert(editing && FM_MyMenu_deleteProfile(editing) == FM_MY_MENU_CHANGED);
    assert(FM_MyMenu_commitEdit());
    assert(model->header.count == 1 && model->header.active == 0);
    assert(!strcmp(FM_MyMenu_string(model, FM_MyMenu_active(model)->id), "alternate"));
#endif
    load_status = -27;
    assert(!FM_MyMenu_model() && FM_MyMenu_toggleNode(stock_id) == FM_MY_MENU_INVALID);
    assert(!FM_MyMenu_beginEdit());
}

int main(void)
{
    test_operations();
    test_full_file();
    test_distinct_references();
    test_tree_and_lossless();
    /* A valid file within the I/O limit can exhaust the pool before publication. */
    unsigned int last_revision = live.header.revision;
    unsigned int last_pool = live.header.pool_used;
    unsigned int last_saves = saves;
    const char prefix[] = "{\"foreign\":\"";
    memcpy(bytes, prefix, sizeof(prefix) - 1);
    memset(bytes + sizeof(prefix) - 1, 'a', FM_MY_MENU_POOL_SIZE);
    strcpy(bytes + sizeof(prefix) - 1 + FM_MY_MENU_POOL_SIZE, "\"}");
    assert(strlen(bytes) < FM_MY_MENU_DOCUMENT_SIZE - 1);
    assert(load_document(bytes, (int)strlen(bytes)) == -27);
    assert(FM_MyMenu_loadStatus() == -27 && !FM_MyMenu_model());
    assert(!FM_MyMenu_beginEdit() && FM_MyMenu_toggleNode(stock_id) == FM_MY_MENU_INVALID);
    assert(live.header.revision == last_revision && live.header.pool_used == last_pool);
    assert(saves == last_saves);
    strcpy(bytes, "{\"my_menu\":{\"version\":3}}");
    assert(FM_MyMenu_decode(&scratch, tokens, bytes, (int)strlen(bytes)) == -27);
    assert(FM_MyMenu_decode(&scratch, tokens, "{bad", 4) == -22);
    printf("lens %u; stable MY row %u\n",
           FM_MyMenu_resolve(&identity, "mod:lens"), FM_Id_make(FM_MENU_my_menu__rows, 14));
    return 0;
}
