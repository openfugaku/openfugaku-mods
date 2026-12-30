/* Recipe editor rows come from a menu page: links choose their order, value
 * nodes supply their icons, and pages group their custom values. */
#include "fm_recipe_editor.h"
#include "fm_mod_menu.h"
#include "utest.h"

#include <string.h>

/* ---- Actions ---------------------------------------------------------- */

#define STOCK_OPTIONS 8

struct stock {
    const char *name;
    enum FM_ActionKind kind;
    int count;
    const char *captions[STOCK_OPTIONS];
    uint32_t artwork;
    uint32_t icon;
    int current, applies;
};

static struct stock stocks[] = {
    {"film_simulation", FM_ActionKind_CHOICE, 3, {"PROVIA", "Velvia", "ASTIA"}, 0x100, 0x50},
    {"film_grain_graininess", FM_ActionKind_CHOICE, 3, {"OFF", "WEAK", "STRONG"}},
    {"film_grain_size", FM_ActionKind_CHOICE, 2, {"SMALL", "LARGE"}},
    {"color_chrome_effect", FM_ActionKind_CHOICE, 3, {"OFF", "WEAK", "STRONG"}},
    {"color_chrome_blue", FM_ActionKind_CHOICE, 3, {"OFF", "WEAK", "STRONG"}},
    {"drange", FM_ActionKind_CHOICE, 3, {"DR100", "DR200", "DR400"}, 0, 0x51},
    {"highlight", FM_ActionKind_RANGE, 7, {"-2", "-1", "0", "+1", "+2", "+3", "+4"}, 0, 0x52},
    {"shadow", FM_ActionKind_RANGE, 7, {"(-2)SOFT", "(-1)MEDIUM SOFT", "(\xc2\xb1" "0)STANDARD",
                                         "(+1)MEDIUM HARD", "(+2)HARD", "(+3)", "(+4)"}, 0, 0},
    {"sharpness", FM_ActionKind_CHOICE, 5, {"(+2) HARD", "+1", "+0", "-1", "(\xe2\x88\x92" "2) SOFT"},
     0, 0x53},
    {"clarity", FM_ActionKind_RANGE, 11, {"-5", "-4", "-3", "-2", "-1", "0", "+1", "+2"}},
    {"halation_strength", FM_ActionKind_CHOICE, 5, {"OFF", "1", "2", "3", "4"}},
    {"halation_color", FM_ActionKind_CHOICE, 3, {"RED", "ORANGE", "YELLOW"}},
    {"halation_size", FM_ActionKind_CHOICE, 2, {"SMALL", "LARGE"}},
    {"white_balance", FM_ActionKind_CHOICE, 2, {"AUTO", "DAYLIGHT"}, 0, 0x54},
    {"wb_tuning_r", FM_ActionKind_CHOICE, 3, {"+1", "0", "-1"}},
    {"wb_tuning_b", FM_ActionKind_CHOICE, 3, {"+1", "0", "-1"}},
    {"monochromatic_color", FM_ActionKind_CHOICE, 3, {"OFF", "WEAK", "STRONG"}},
};
#define STOCKS (sizeof stocks / sizeof *stocks)
static const uint16_t action_numbers[STOCKS] = {
    FM_ID_ANCHOR_FIRST,
    FM_ID_MOD_FIRST, FM_ID_MOD_FIRST + 1u, FM_ID_MOD_FIRST + 2u, FM_ID_MOD_FIRST + 3u,
    FM_ID_STOCK_MENU_FIRST + 1u, FM_ID_STOCK_MENU_FIRST + 2u, FM_ID_STOCK_MENU_FIRST + 3u,
    FM_ID_STOCK_MENU_FIRST + 4u,
    FM_ID_MOD_FIRST + 4u, FM_ID_MOD_FIRST + 5u, FM_ID_MOD_FIRST + 6u, FM_ID_MOD_FIRST + 7u,
    FM_ID_STOCK_MENU_FIRST + 5u, FM_ID_STOCK_MENU_FIRST + 6u, FM_ID_STOCK_MENU_FIRST + 7u,
    FM_ID_MOD_FIRST + 8u,
};
static int busy;

static struct stock *stock(FM_ActionId id)
{
    const uint16_t number = (uint16_t)FM_Id_number(id);
    for (unsigned int i = 0; i < STOCKS; ++i)
        if (action_numbers[i] == number) return &stocks[i];
    return 0;
}

static enum FM_Result stock_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    struct stock *s = stock(id);
    (void)self;
    if (!s) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->kind = s->kind;
    out->enabled = true;
    out->count = s->count;
    out->current = 10u + (uint32_t)s->current;
    out->name = s->name;
    if (s->icon) out->icon = (struct FM_Icon){FM_IconKind_ARTWORK, s->icon};
    return FM_Result_DONE;
}

static enum FM_Result stock_option(void *self, FM_ActionId id, int index,
                                   struct FM_ActionOption *out)
{
    struct stock *s = stock(id);
    (void)self;
    if (!s || index < 0 || index >= s->count) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->key = 10u + (uint32_t)index;
    out->allowed = true;
    strcpy(out->caption.utf8, s->captions[index]);
    if (s->artwork)
        out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, s->artwork + (uint32_t)index};
    return FM_Result_DONE;
}

static enum FM_Result stock_preview(void *self, FM_ActionId id, uint32_t key)
{
    (void)self; (void)id; (void)key;
    return FM_Result_DONE;
}

static enum FM_Result stock_apply(void *self, FM_ActionId id, uint32_t key)
{
    struct stock *s = stock(id);
    (void)self;
    if (!s || busy || key < 10u || key >= 10u + (uint32_t)s->count)
        return FM_Result_REJECTED;
    s->current = (int)(key - 10u);
    ++s->applies;
    return FM_Result_DONE;
}

static FM_ActionId stock_find(void *self, const char *name)
{
    unsigned int i;
    (void)self;
    for (i = 0; name && i < STOCKS; ++i)
        if (!strcmp(stocks[i].name, name)) return FM_Id_make(action_numbers[i], 0);
    return FM_ACTION_NONE;
}

static const char *stock_name(void *self, FM_ActionId id)
{
    struct stock *s = stock(id);
    (void)self;
    return s ? s->name : 0;
}

static const struct FM_ActionProvider action_provider = {
    .get = stock_get,
    .getOption = stock_option,
    .preview = stock_preview,
    .apply = stock_apply,
    .find = stock_find,
    .name = stock_name,
};

/* ---- Declared menu page ----------------------------------------------- */

enum test_menu_id {
    ROWS_PAGE = 200,
    GRAIN_PAGE,
    HALATION_PAGE,
    LINK_FILM,
    LINK_MISSING,
    LINK_GRAIN,
    LINK_CHROME,
    LINK_BLUE,
    LINK_DRANGE,
    LINK_HIGHLIGHT,
    LINK_SHADOW,
    LINK_SHARPNESS,
    LINK_CLARITY,
    LINK_HALATION,
    LINK_WHITE_BALANCE,
    VALUE_FILM,
    VALUE_GRAIN_ROUGHNESS,
    VALUE_GRAIN_SIZE,
    VALUE_CHROME,
    VALUE_BLUE,
    VALUE_DRANGE,
    VALUE_HIGHLIGHT,
    VALUE_SHADOW,
    VALUE_SHARPNESS,
    VALUE_CLARITY,
    VALUE_HALATION_STRENGTH,
    VALUE_HALATION_COLOR,
    VALUE_HALATION_SIZE,
    VALUE_WHITE_BALANCE,
    MONO_PAGE,
    LINK_MONO,
    VALUE_MONO,
};

struct menu_def {
    FM_MenuId id, parent, target;
    enum FM_MenuKind kind;
    const char *label, *action;
    unsigned int icon;
    int child_count;
};

static const struct menu_def menu_nodes[] = {
    {ROWS_PAGE, FM_MENU_NONE, FM_MENU_NONE, FM_MenuKind_PAGE, "CUSTOM SETTING", 0, 0, 13},
    {GRAIN_PAGE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_PAGE, "GRAIN EFFECT", 0, 0x501, 2},
    {HALATION_PAGE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_PAGE, "HALATION", 0, 0x502, 3},
    {MONO_PAGE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_PAGE, "MONOCHROMATIC COLOR", 0, 0x503, 1},
    {LINK_FILM, ROWS_PAGE, VALUE_FILM, FM_MenuKind_LINK, "FILM SIMULATION", 0, 0, 0},
    {LINK_MISSING, ROWS_PAGE, 9999, FM_MenuKind_LINK, "OPTIONAL MOD", 0, 0, 0},
    {LINK_MONO, ROWS_PAGE, MONO_PAGE, FM_MenuKind_LINK, "MONOCHROMATIC COLOR", 0, 0, 0},
    {LINK_GRAIN, ROWS_PAGE, GRAIN_PAGE, FM_MenuKind_LINK, "GRAIN EFFECT", 0, 0, 0},
    {LINK_CHROME, ROWS_PAGE, VALUE_CHROME, FM_MenuKind_LINK, "COLOR CHROME EFFECT", 0, 0, 0},
    {LINK_BLUE, ROWS_PAGE, VALUE_BLUE, FM_MenuKind_LINK, "COLOR CHROME FX BLUE", 0, 0, 0},
    {LINK_DRANGE, ROWS_PAGE, VALUE_DRANGE, FM_MenuKind_LINK, "DYNAMIC RANGE", 0, 0, 0},
    {LINK_HIGHLIGHT, ROWS_PAGE, VALUE_HIGHLIGHT, FM_MenuKind_LINK, "HIGHLIGHT TONE", 0, 0, 0},
    {LINK_SHADOW, ROWS_PAGE, VALUE_SHADOW, FM_MenuKind_LINK, "SHADOW TONE", 0, 0, 0},
    {LINK_SHARPNESS, ROWS_PAGE, VALUE_SHARPNESS, FM_MenuKind_LINK, "SHARPNESS", 0, 0, 0},
    {LINK_CLARITY, ROWS_PAGE, VALUE_CLARITY, FM_MenuKind_LINK, "CLARITY", 0, 0, 0},
    {LINK_HALATION, ROWS_PAGE, HALATION_PAGE, FM_MenuKind_LINK, "HALATION", 0, 0, 0},
    {LINK_WHITE_BALANCE, ROWS_PAGE, VALUE_WHITE_BALANCE, FM_MenuKind_LINK, "WHITE BALANCE", 0, 0, 0},
    {VALUE_FILM, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "FILM SIMULATION", "film_simulation", 0x510, 0},
    {VALUE_GRAIN_ROUGHNESS, GRAIN_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "GRAIN EFFECT ROUGHNESS", "film_grain_graininess", 0, 0},
    {VALUE_GRAIN_SIZE, GRAIN_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "GRAIN EFFECT SIZE", "film_grain_size", 0, 0},
    {VALUE_CHROME, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "COLOR CHROME EFFECT", "color_chrome_effect", 0x520, 0},
    {VALUE_BLUE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "COLOR CHROME FX BLUE", "color_chrome_blue", 0x521, 0},
    {VALUE_DRANGE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "DYNAMIC RANGE", "drange", 0x530, 0},
    {VALUE_HIGHLIGHT, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "HIGHLIGHT TONE", "highlight", 0x531, 0},
    {VALUE_SHADOW, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "SHADOW TONE", "shadow", 0x532, 0},
    {VALUE_SHARPNESS, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "SHARPNESS", "sharpness", 0x533, 0},
    {VALUE_CLARITY, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "CLARITY", "clarity", 0x540, 0},
    {VALUE_HALATION_STRENGTH, HALATION_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "HALATION STRENGTH", "halation_strength", 0, 0},
    {VALUE_HALATION_COLOR, HALATION_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "HALATION COLOR", "halation_color", 0, 0},
    {VALUE_HALATION_SIZE, HALATION_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "HALATION SIZE", "halation_size", 0, 0},
    {VALUE_WHITE_BALANCE, ROWS_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "WHITE BALANCE", "white_balance", 0x534, 0},
    {VALUE_MONO, MONO_PAGE, FM_MENU_NONE, FM_MenuKind_VALUE, "MONOCHROMATIC COLOR", "monochromatic_color", 0, 0},
};

static const FM_MenuId page_rows[] = {
    LINK_FILM, LINK_MISSING, LINK_MONO, LINK_GRAIN, LINK_CHROME, LINK_BLUE, LINK_DRANGE,
    LINK_HIGHLIGHT, LINK_SHADOW, LINK_SHARPNESS, LINK_CLARITY, LINK_HALATION,
    LINK_WHITE_BALANCE,
};
static const FM_MenuId grain_rows[] = {VALUE_GRAIN_ROUGHNESS, VALUE_GRAIN_SIZE};
static const FM_MenuId halation_rows[] = {
    VALUE_HALATION_STRENGTH, VALUE_HALATION_COLOR, VALUE_HALATION_SIZE,
};
static const FM_MenuId mono_rows[] = {VALUE_MONO};

static const struct menu_def *menu_def_for(FM_MenuId id)
{
    unsigned int i;
    for (i = 0; i < sizeof menu_nodes / sizeof *menu_nodes; ++i)
        if (menu_nodes[i].id == id) return &menu_nodes[i];
    return 0;
}

enum FM_Result FM_ModMenu_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    const struct menu_def *def = menu_def_for(id);
    if (!def || !out) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->id = def->id;
    out->kind = def->kind;
    out->status = FM_MenuStatus_ENABLED;
    out->child_count = def->child_count;
    out->action = def->action ? FM_Action_find(def->action) : FM_ACTION_NONE;
    out->target = def->target;
    out->label.resource = 0;
    strncpy(out->label.utf8, def->label, sizeof out->label.utf8 - 1u);
    if (def->icon) out->icon = (struct FM_Icon){FM_IconKind_ARTWORK, def->icon};
    return FM_Result_DONE;
}

FM_MenuId FM_ModMenu_getChildId(FM_MenuId parent, int index)
{
    if (parent == ROWS_PAGE && index >= 0 && index < (int)(sizeof page_rows / sizeof *page_rows))
        return page_rows[index];
    if (parent == GRAIN_PAGE && index >= 0 && index < (int)(sizeof grain_rows / sizeof *grain_rows))
        return grain_rows[index];
    if (parent == HALATION_PAGE && index >= 0 && index < (int)(sizeof halation_rows / sizeof *halation_rows))
        return halation_rows[index];
    if (parent == MONO_PAGE && index >= 0 && index < (int)(sizeof mono_rows / sizeof *mono_rows))
        return mono_rows[index];
    return FM_MENU_NONE;
}

FM_MenuId FM_ModMenu_getParentId(FM_MenuId id)
{
    const struct menu_def *def = menu_def_for(id);
    return def ? def->parent : FM_MENU_NONE;
}

FM_MenuId FM_ModMenu_getRootId(void)
{
    return ROWS_PAGE;
}

void FM_ModMenu_enter(FM_MenuId id) { (void)id; }
void FM_ModMenu_leave(FM_MenuId id) { (void)id; }

/* ---- Custom settings -------------------------------------------------- */

static int controlled[FM_CUSTOM_SETTINGS];
static int live[FM_CUSTOM_SETTINGS][FM_CUSTOM_SETTING_VALUES_MAX];
static int persisted[FM_CUSTOM_SETTINGS];

static const char *const effects[] = {"OFF", "WEAK", "STRONG"};
static const char *const sizes[] = {"SMALL", "LARGE"};
static const char *const strengths[] = {"OFF", "1", "2", "3", "4"};
static const char *const tints[] = {"RED", "ORANGE", "YELLOW"};
static const struct FM_CustomValue grain[] = {
    {"GRAIN EFFECT ROUGHNESS", "GRAIN EFFECT", effects, 0, "film_grain_graininess"},
    {"GRAIN EFFECT SIZE", "GRAIN SIZE", sizes, 0, "film_grain_size"},
};
static const struct FM_CustomValue chrome[] = {
    {"COLOR CHROME EFFECT", "COLOR CHROME", effects, 0, "color_chrome_effect"},
    {"COLOR CHROME FX BLUE", "FX BLUE", effects, 0, "color_chrome_blue"},
};
static const struct FM_CustomValue halation[] = {
    {"HALATION STRENGTH", "HALATION", strengths, 0, "halation_strength"},
    {"HALATION COLOR", "HALATION COLOR", tints, 0, "halation_color"},
    {"HALATION SIZE", "HALATION SIZE", sizes, 0, "halation_size"},
};
static const struct FM_CustomValue clarity[] = {
    {"CLARITY", "CLARITY", 0, 0, "clarity"},
};
static const struct FM_CustomSetting owners[FM_CUSTOM_SETTINGS] = {
    [FM_CUSTOM_GRAIN_EFFECT] = {.values = grain},
    [FM_CUSTOM_COLOR_CHROME] = {.values = chrome},
    [FM_CUSTOM_HALATION] = {.values = halation},
    [FM_CUSTOM_CLARITY] = {.values = clarity},
};

const struct FM_CustomSetting *FM_CustomSetting_owner(unsigned int id)
{
    return id < FM_CUSTOM_SETTINGS && owners[id].values ? &owners[id] : 0;
}

int FM_CustomSetting_controlled(unsigned int id)
{
    return FM_CustomSetting_owner(id) && controlled[id];
}

int FM_CustomSetting_current(unsigned int id, int *values)
{
    if (!FM_CustomSetting_owner(id)) return 0;
    memcpy(values, live[id], sizeof live[id]);
    return 1;
}

int FM_CustomSetting_apply(unsigned int id, const int *values, int persist)
{
    if (!FM_CustomSetting_owner(id)) return 0;
    memcpy(live[id], values, fm_custom_setting_formats[id].count * sizeof *values);
    persisted[id] += persist;
    return 1;
}

void FM_CustomSettings_snapshot(struct FM_CustomSnapshot *snapshot, enum FM_CustomScope scope)
{
    unsigned int id, i;
    (void)scope;
    memset(snapshot, 0, sizeof *snapshot);
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!FM_CustomSetting_controlled(id)) continue;
        for (i = 0; i < fm_custom_setting_formats[id].count; ++i)
            snapshot->state[id] |= (unsigned int)(live[id][i] -
                fm_custom_value_formats[fm_custom_setting_formats[id].first + i].minimum) << 8 * i;
        snapshot->held |= 1u << id;
    }
}

void FM_CustomSettings_restore(const struct FM_CustomSnapshot *snapshot)
{
    unsigned int id, i;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!(snapshot->held & (1u << id))) continue;
        for (i = 0; i < fm_custom_setting_formats[id].count; ++i)
            live[id][i] = (int)(snapshot->state[id] >> 8 * i & 255u) +
                fm_custom_value_formats[fm_custom_setting_formats[id].first + i].minimum;
    }
}

static const struct FM_RecipeEditorHost host = {.rows_page = ROWS_PAGE};
static struct FM_RecipeEditor editor;

static void setup(void)
{
    static int registered;
    unsigned int i;
    if (!registered) {
        (void)FM_Action_registerProvider(&action_provider,
                                         FM_ID_ANCHOR_FIRST, FM_ID_STOCK_MENU_LAST);
        (void)FM_Action_registerProvider(&action_provider,
                                         FM_ID_MOD_FIRST, FM_ID_MOD_FIRST + 8u);
        FM_ModMenu_publish();
        registered = 1;
    }
    for (i = 0; i < STOCKS; ++i) stocks[i].current = stocks[i].applies = 0;
    stocks[6].current = 2;
    stocks[7].current = 3;
    busy = 0;
    memset(live, 0, sizeof live);
    memset(persisted, 0, sizeof persisted);
    memset(controlled, 0, sizeof controlled);
    controlled[FM_CUSTOM_GRAIN_EFFECT] = controlled[FM_CUSTOM_COLOR_CHROME] = 1;
    controlled[FM_CUSTOM_HALATION] = controlled[FM_CUSTOM_CLARITY] = 1;
    live[FM_CUSTOM_GRAIN_EFFECT][0] = 1;
    live[FM_CUSTOM_CLARITY][0] = -2;
    FM_RecipeEditor_open(&editor, &host, 0);
}

static int action_row(const char *name)
{
    for (unsigned int i = 0; i < editor.count; ++i)
        if (editor.rows[i].source == FM_RecipeRow_ACTION &&
            !strcmp(FM_Action_name(editor.rows[i].action), name)) return (int)i;
    return -1;
}

static int custom_row(unsigned int value)
{
    for (unsigned int i = 0; i < editor.count; ++i)
        if (editor.rows[i].source == FM_RecipeRow_CUSTOM && editor.rows[i].value == value)
            return (int)i;
    return -1;
}

/* ---- Checks ----------------------------------------------------------- */

UTEST(recipe_editor, rows_follow_the_declared_page)
{
    setup();
    ASSERT_EQ(14u, editor.count);
    EXPECT_EQ(0, action_row("film_simulation"));
    EXPECT_EQ(1, custom_row(FM_CUSTOM_VALUE_GRAIN_ROUGHNESS));
    EXPECT_EQ(2, custom_row(FM_CUSTOM_VALUE_GRAIN_SIZE));
    EXPECT_EQ(3, custom_row(FM_CUSTOM_VALUE_COLOR_CHROME_EFFECT));
    EXPECT_EQ(4, custom_row(FM_CUSTOM_VALUE_COLOR_CHROME_FX_BLUE));
    EXPECT_EQ(5, action_row("drange"));
    EXPECT_EQ(6, action_row("highlight"));
    EXPECT_EQ(7, action_row("shadow"));
    EXPECT_EQ(8, action_row("sharpness"));
    EXPECT_EQ(9, custom_row(FM_CUSTOM_VALUE_CLARITY));
    EXPECT_EQ(10, custom_row(FM_CUSTOM_VALUE_HALATION_STRENGTH));
    EXPECT_EQ(11, custom_row(FM_CUSTOM_VALUE_HALATION_COLOR));
    EXPECT_EQ(12, custom_row(FM_CUSTOM_VALUE_HALATION_SIZE));
    EXPECT_EQ(13, action_row("white_balance"));
    EXPECT_EQ(-1, action_row("wb_tuning_r"));
    EXPECT_EQ(-1, action_row("wb_tuning_b"));
    const unsigned char continues[] = {0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0};
    for (unsigned int i = 0; i < sizeof continues; ++i)
        EXPECT_EQ(continues[i], editor.rows[i].continues);
    EXPECT_EQ(0x510u, editor.rows[0].icon.value);
    EXPECT_EQ(0x501u, editor.rows[1].icon.value);
    EXPECT_EQ(0x501u, editor.rows[2].icon.value);
    EXPECT_EQ(0x520u, editor.rows[3].icon.value);
    EXPECT_EQ(0x502u, editor.rows[10].icon.value);
    EXPECT_EQ(0x502u, editor.rows[12].icon.value);
    struct FM_MenuNode menu_node;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(editor.rows[1].menu_node, &menu_node));
    EXPECT_STREQ("GRAIN EFFECT ROUGHNESS", menu_node.label.utf8);
    EXPECT_EQ(FM_Action_find("film_grain_graininess"), editor.rows[1].action);
}

UTEST(recipe_editor, action_lookup_uses_the_same_page)
{
    setup();
    EXPECT_TRUE(FM_RecipeEditor_hasAction(ROWS_PAGE, "film_simulation"));
    EXPECT_TRUE(FM_RecipeEditor_hasAction(ROWS_PAGE, "film_grain_graininess"));
    EXPECT_TRUE(FM_RecipeEditor_hasAction(ROWS_PAGE, "white_balance"));
    EXPECT_FALSE(FM_RecipeEditor_hasAction(ROWS_PAGE, "wb_tuning_r"));
    EXPECT_FALSE(FM_RecipeEditor_hasAction(ROWS_PAGE, "not_installed"));
    EXPECT_FALSE(FM_RecipeEditor_hasAction(ROWS_PAGE, "monochromatic_color"));
    EXPECT_EQ(FM_CUSTOM_VALUE_GRAIN_SIZE,
             FM_RecipeEditor_valueForAction(FM_Action_find("film_grain_size")));
}

UTEST(recipe_editor, global_settings_have_no_rows)
{
    setup();
    controlled[FM_CUSTOM_HALATION] = 0;
    controlled[FM_CUSTOM_LIGHT_LEAKS] = 1;
    FM_RecipeEditor_open(&editor, &host, 0);
    EXPECT_EQ(-1, custom_row(FM_CUSTOM_VALUE_HALATION_STRENGTH));
    EXPECT_EQ(-1, custom_row(FM_CUSTOM_VALUE_LIGHT_LEAKS_LEVEL));
    EXPECT_EQ(11u, editor.count);
    EXPECT_FALSE(FM_RecipeEditor_hasAction(ROWS_PAGE, "halation_strength"));
}

UTEST(recipe_editor, kinds_values_and_names)
{
    setup();
    const struct FM_RecipeRow *film = &editor.rows[0], *highlight = &editor.rows[6];
    const struct FM_RecipeRow *shadow = &editor.rows[7], *clarity_row = &editor.rows[9];
    char name[24];
    struct FM_Icon artwork;
    EXPECT_EQ(FM_RecipeRow_CHOICES, film->kind);
    EXPECT_EQ(FM_IconKind_ARTWORK, film->icon.kind);
    EXPECT_EQ(0x510u, film->icon.value);
    EXPECT_EQ(FM_IconKind_ARTWORK, shadow->icon.kind);
    EXPECT_EQ(0x532u, shadow->icon.value);
    EXPECT_EQ(FM_RecipeRow_SCALE, highlight->kind);
    EXPECT_EQ(2, highlight->zero);
    EXPECT_EQ(2, highlight->current);
    EXPECT_EQ(2, shadow->zero);
    EXPECT_EQ(3, shadow->current);
    EXPECT_EQ(FM_RecipeRow_SCALE, clarity_row->kind);
    EXPECT_EQ(11, clarity_row->count);
    EXPECT_EQ(5, clarity_row->zero);
    EXPECT_EQ(3, clarity_row->current);
    EXPECT_EQ(1, editor.rows[1].current);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 0, 1, name, sizeof name, &artwork));
    EXPECT_STREQ("Velvia", name);
    EXPECT_EQ(FM_IconKind_ARTWORK, artwork.kind);
    EXPECT_EQ(0x101u, artwork.value);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 7, 3, name, sizeof name, &artwork));
    EXPECT_STREQ("+1", name);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 7, 2, name, sizeof name, &artwork));
    EXPECT_STREQ("0", name);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 0, 2, name, sizeof name, &artwork));
    EXPECT_STREQ("ASTIA", name);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 9, 10, name, sizeof name, &artwork));
    EXPECT_STREQ("+5", name);
    EXPECT_EQ(FM_IconKind_NONE, artwork.kind);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 9, 0, name, sizeof name, &artwork));
    EXPECT_STREQ("-5", name);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, 11, 2, name, sizeof name, &artwork));
    EXPECT_STREQ("YELLOW", name);
}

UTEST(recipe_editor, toggle_actions_make_switch_rows)
{
    const enum FM_ActionKind saved_kind = stocks[0].kind;
    const int saved_count = stocks[0].count;
    stocks[0].kind = FM_ActionKind_TOGGLE;
    stocks[0].count = 2;
    setup();
    EXPECT_EQ(FM_RecipeRow_SWITCH, editor.rows[0].kind);
    EXPECT_EQ(2, editor.rows[0].count);
    stocks[0].kind = saved_kind;
    stocks[0].count = saved_count;
}

UTEST(recipe_editor, numeric_scales_use_their_own_order_and_sign)
{
    setup();
    int sharpness = action_row("sharpness");
    ASSERT_GE(sharpness, 0);
    struct FM_RecipeRow *row = &editor.rows[sharpness];
    EXPECT_EQ(FM_RecipeRow_SCALE, row->kind);
    EXPECT_EQ(2, row->zero);
    EXPECT_EQ(4, row->current);
    char caption[24];
    struct FM_Icon artwork;
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, (unsigned int)sharpness, 0, caption, sizeof caption, &artwork));
    EXPECT_STREQ("-2", caption);
    ASSERT_TRUE(FM_RecipeEditor_choice(&editor, (unsigned int)sharpness, 2, caption, sizeof caption, &artwork));
    EXPECT_STREQ("0", caption);
    ASSERT_TRUE(FM_RecipeEditor_set(&editor, (unsigned int)sharpness, 1));
    EXPECT_EQ(3, stocks[8].current);
    EXPECT_EQ(1, row->current);
}

UTEST(recipe_editor, set_changes_the_live_setting)
{
    setup();
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 6, 5));
    EXPECT_EQ(5, stocks[6].current);
    EXPECT_EQ(5, editor.rows[6].current);
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 2, 1));
    EXPECT_EQ(1, live[FM_CUSTOM_GRAIN_EFFECT][1]);
    EXPECT_EQ(1, live[FM_CUSTOM_GRAIN_EFFECT][0]);
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 9, 9));
    EXPECT_EQ(4, live[FM_CUSTOM_CLARITY][0]);
    EXPECT_EQ(0, persisted[FM_CUSTOM_CLARITY]);
    EXPECT_FALSE(FM_RecipeEditor_set(&editor, 9, 11));
}

UTEST(recipe_editor, a_refused_set_is_asked_again)
{
    setup();
    busy = 1;
    EXPECT_FALSE(FM_RecipeEditor_set(&editor, 0, 2));
    EXPECT_TRUE(editor.rows[0].owed);
    EXPECT_TRUE(FM_RecipeEditor_settle(&editor));
    busy = 0;
    EXPECT_FALSE(FM_RecipeEditor_settle(&editor));
    EXPECT_EQ(2, stocks[0].current);
    EXPECT_FALSE(editor.rows[0].owed);
}

/* WB SHIFT's steps count while the camera refuses them, and going back to
 * where the shift still is withdraws them. */
UTEST(recipe_editor, wb_shift_steps_from_the_place_asked_for)
{
    int red, blue;
    setup();
    ASSERT_TRUE(FM_RecipeEditor_setShift(&editor, -1, 0));
    EXPECT_TRUE(FM_RecipeEditor_stepShift(&editor, 1, 0));
    EXPECT_TRUE(FM_RecipeEditor_stepShift(&editor, 1, 0));
    EXPECT_TRUE(FM_RecipeEditor_stepShift(&editor, 0, -1));
    /* Off the grid: nothing moves. */
    EXPECT_TRUE(FM_RecipeEditor_stepShift(&editor, 1, 0));
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &red, &blue));
    EXPECT_EQ(1, red);
    EXPECT_EQ(-1, blue);
    busy = 1;
    EXPECT_FALSE(FM_RecipeEditor_stepShift(&editor, -1, 0));
    EXPECT_FALSE(FM_RecipeEditor_stepShift(&editor, -1, 0));
    busy = 0;
    EXPECT_FALSE(FM_RecipeEditor_settle(&editor));
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &red, &blue));
    EXPECT_EQ(-1, red);
    busy = 1;
    EXPECT_FALSE(FM_RecipeEditor_stepShift(&editor, 1, 0));
    EXPECT_FALSE(FM_RecipeEditor_setShift(&editor, -1, -1));
    busy = 0;
    EXPECT_FALSE(FM_RecipeEditor_settle(&editor));
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &red, &blue));
    EXPECT_EQ(-1, red);
    EXPECT_EQ(-1, blue);
}

UTEST(recipe_editor, accept_saves_custom_settings)
{
    setup();
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 10, 3));
    FM_RecipeEditor_accept(&editor);
    EXPECT_EQ(1, persisted[FM_CUSTOM_HALATION]);
    EXPECT_EQ(3, live[FM_CUSTOM_HALATION][0]);
}

UTEST(recipe_editor, cancel_puts_back_what_it_opened_with)
{
    setup();
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 0, 2));
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 7, 6));
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 9, 10));
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 3, 2));
    FM_RecipeEditor_cancel(&editor);
    EXPECT_EQ(0, stocks[0].current);
    EXPECT_EQ(3, stocks[7].current);
    EXPECT_EQ(0, stocks[8].applies);
    EXPECT_EQ(-2, live[FM_CUSTOM_CLARITY][0]);
    EXPECT_EQ(0, live[FM_CUSTOM_COLOR_CHROME][0]);
    EXPECT_EQ(0, editor.rows[0].current);
    EXPECT_EQ(3, editor.rows[9].current);
}

UTEST(recipe_editor, wb_shift_goes_with_white_balance)
{
    int red, blue, opened_red, opened_blue;
    setup();
    ASSERT_EQ(13, editor.shift_of);
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &opened_red, &opened_blue));
    EXPECT_TRUE(FM_RecipeEditor_setShift(&editor, -1, 0));
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &red, &blue));
    EXPECT_EQ(-1, red);
    EXPECT_EQ(0, blue);
    FM_RecipeEditor_cancel(&editor);
    ASSERT_TRUE(FM_RecipeEditor_shift(&editor, &red, &blue));
    EXPECT_EQ(opened_red, red);
    EXPECT_EQ(opened_blue, blue);
}

UTEST(recipe_editor, text_names_the_row_and_its_value)
{
    struct FM_RecipeRowText text;
    setup();
    ASSERT_TRUE(FM_RecipeEditor_text(&editor, 1, &text));
    EXPECT_STREQ("GRAIN EFFECT ROUGHNESS", text.name);
    EXPECT_STREQ("WEAK", text.value);
}

UTEST(recipe_editor, kept_a_stays_while_b_changes)
{
    setup();
    const unsigned int opened = editor.rows[1].current;
    const unsigned int other = opened ? 0 : 1;
    EXPECT_FALSE(FM_RecipeEditor_setKept(&editor, 1, other));
    FM_RecipeEditor_keep(&editor);
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 1, other));
    EXPECT_EQ(other, editor.rows[1].current);
    EXPECT_EQ(opened, editor.rows[1].kept);
    EXPECT_TRUE(FM_RecipeEditor_setKept(&editor, 1, other));
    EXPECT_EQ(other, editor.rows[1].kept);
    EXPECT_FALSE(FM_RecipeEditor_setKept(&editor, 1, editor.rows[1].count));
}

UTEST(recipe_editor, show_puts_a_on_the_camera_and_back)
{
    setup();
    const unsigned int opened = editor.rows[1].current;
    const unsigned int other = opened ? 0 : 1;
    EXPECT_FALSE(FM_RecipeEditor_show(&editor, 1));
    FM_RecipeEditor_keep(&editor);
    EXPECT_TRUE(FM_RecipeEditor_set(&editor, 1, other));
    EXPECT_TRUE(FM_RecipeEditor_show(&editor, 1));
    EXPECT_EQ((int)opened, editor.store.read(editor.store.context, &editor.rows[1]));
    EXPECT_EQ(other, editor.rows[1].current);
    EXPECT_TRUE(FM_RecipeEditor_show(&editor, 0));
    EXPECT_EQ((int)other, editor.store.read(editor.store.context, &editor.rows[1]));
}

UTEST_MAIN()
