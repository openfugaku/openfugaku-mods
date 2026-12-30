/* Paged recipe chooser for the X-T3 recipes (recipes_xp4.h): one value list on the I.Q. tab
 * whose rows are the current page of the catalog, with PREV and NEXT rows when it has more
 * than the list holds. Moving the cursor stages the highlighted row via apply(); MENU/OK
 * commits that row (applying the recipe, or turning the page with the list kept open) and
 * clears staging, while DISP/BACK restores without applying. The I.Q. row displays the last
 * applied recipe's name (or "---" before any apply, "NONE" when empty) via value_resource_fn
 * so a negative unstaged current() never claims row 0 as current. */
#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "recipes_xp4.h"

extern struct x70_menu_node ui_shooting_menu_node;
/* Focalized UI's menu page keeps a copy of its rows' values, which x70_menu_redraw (stock's menu) does not reach. */
extern void Focalized_xt3RootValuesChanged(void) __attribute__((weak));

#define CAPACITY 16
/* Row 15 is reserved for NEXT. On the X-T30 II, OFF takes the place of
 * PREV on page one, leaving the same 14 recipe positions on every page. */
#ifdef RECIPES_XP4_NATIVE_SETTINGS
#define ONE_PAGE RECIPES_XP4_PAGE
#define IDLE_CAPTION "OFF"
#else
#define ONE_PAGE (RECIPES_XP4_PAGE + 1)
#define IDLE_CAPTION "---"
#endif
/* Unique among the X70_MENU_ITEMs on this node (fujimod page 0x1a0, shape state 2 and 0x1a2);
 * the key only orders those items among themselves. */
#define CHOOSER_KEY 0x1e0
#define SCAN_RETRIES 2

enum { ROW_NONE, ROW_RECIPE, ROW_PREV, ROW_NEXT, ROW_OFF };

static int clamp_page(int n, int page)
{
    int max_page;
    if (n <= ONE_PAGE || page <= 0) return 0;
    max_page = (n - 1) / RECIPES_XP4_PAGE;
    return page > max_page ? max_page : page;
}

/* Layout of `page` of a catalog of n recipes: rows[] role per index and the first
 * recipe on the page. A catalog that fits ONE_PAGE has one page without PREV/NEXT.
 * Returns the row count (at least 1). Pure. */
static unsigned int page_rows(int n, int page, unsigned char *roles, int *first)
{
    unsigned int rows = 0;
    int start = clamp_page(n, page) * RECIPES_XP4_PAGE, shown;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (!start) roles[rows++] = ROW_OFF;
#endif
    if (n <= 0) { roles[rows++] = ROW_NONE; *first = 0; return rows; }
    if (n <= ONE_PAGE) shown = n;
    else {
        shown = n - start < RECIPES_XP4_PAGE ? n - start : RECIPES_XP4_PAGE;
        if (start > 0) roles[rows++] = ROW_PREV;
    }
    *first = start;
    for (int i = 0; i < shown; i++) roles[rows++] = ROW_RECIPE;
    if (start + shown < n) roles[rows++] = ROW_NEXT;
    return rows;
}

static int current_page;
static int scan_retries;
static int staged = -1;
/* Track the file, not its position: a rescan may reorder the catalog. */
static char applied_file[13];
static char applied_name[RECIPES_XP4_NAME_MAX + 1] = IDLE_CAPTION;
static XPP_MENU_TEXT(applied_caption, applied_name);

static void set_applied_name(const char *name)
{
    unsigned int i;
    if (!name || !name[0]) name = IDLE_CAPTION;
    for (i = 0; i < sizeof applied_name - 1 && name[i]; ++i)
        applied_name[i] = name[i];
    applied_name[i] = '\0';
}

#ifdef RECIPES_XP4_NATIVE_SETTINGS
static int active;
#endif
/* A queued SD read can fail or be cancelled. Publish only a completed apply. */
void RecipesXp4_showApplied(const RecipesXp4_Recipe *recipe)
{
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    active = recipe != 0;
#endif
    strcpy(applied_file, recipe ? recipe->file : "");
    set_applied_name(recipe ? RecipesXp4_loadedName() : 0);
}

/* UI task: the file chosen last could not be read or was refused (catalog.c refuses a file with a value
 * this port cannot store, for example a half step of HIGHLIGHT), so nothing was applied. The row goes back
 * to the recipe whose values the camera still holds. */
void RecipesXp4_chooserNotApplied(void)
{
    applied_file[0] = '\0';
    set_applied_name(RecipesXp4_loadedName());
    x70_menu_redraw();
    if (Focalized_xt3RootValuesChanged) Focalized_xt3RootValuesChanged();
}

static unsigned int count(const struct x70_menu_item *item)
{
    unsigned char roles[CAPACITY];
    int first;
    int n = RecipesXp4_catalogCachedCount();
    (void)item;
    return page_rows(n, current_page, roles, &first);
}

static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    unsigned char roles[CAPACITY];
    int first;
    int n = RecipesXp4_catalogCachedCount();
    unsigned int rows = page_rows(n, current_page, roles, &first);
    (void)item;
    if (index >= rows) return "";
    if (roles[index] == ROW_PREV) return "< PREV";
    if (roles[index] == ROW_NEXT) return "NEXT >";
    if (roles[index] == ROW_OFF) return "OFF";
    if (roles[index] == ROW_NONE) return "NONE";
    int recipe = first;
    for (unsigned int i = 0; i < index; i++) recipe += roles[i] == ROW_RECIPE;
    const char *name = RecipesXp4_catalogCachedName(recipe);
    return name ? name : "";
}

static int current(const struct x70_menu_item *item)
{
    unsigned char roles[CAPACITY];
    int first;
    int recipe, applied_recipe;
    unsigned int rows;
    (void)item;
    if (staged >= 0) return staged;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    if (!active && !clamp_page(RecipesXp4_catalogCachedCount(), current_page)) return 0;
#endif
    applied_recipe = applied_file[0] ? RecipesXp4_catalogCachedFind(applied_file) : -1;
    if (applied_recipe < 0) return -1;
    rows = page_rows(RecipesXp4_catalogCachedCount(), current_page, roles, &first);
    recipe = first;
    for (unsigned int i = 0; i < rows; i++) {
        if (roles[i] != ROW_RECIPE) continue;
        if (recipe == applied_recipe) return (int)i;
        recipe++;
    }
    return -1;
}

static void apply(const struct x70_menu_item *item, unsigned int index)
{
    if (index < count(item))
        staged = (int)index;
}

static void unstage(const struct x70_menu_item *item)
{
    (void)item;
    staged = -1;
}

/* The list opens: the one place besides boot and the NONE row that checks for a stale catalog. */
static void open_list(const struct x70_menu_item *item)
{
    unstage(item);
    RecipesXp4_catalogPublish();
    RecipesXp4_catalogRefresh();
}

static void commit(const struct x70_menu_item *item, unsigned int index)
{
    unsigned char roles[CAPACITY];
    int first;
    int n = RecipesXp4_catalogCachedCount();
    int page = clamp_page(n, current_page);
    unsigned int rows = page_rows(n, page, roles, &first);
    current_page = page;
    staged = -1;
    if (index >= rows) return;
    if (roles[index] == ROW_PREV || roles[index] == ROW_NEXT) {
        current_page = clamp_page(n, page + (roles[index] == ROW_NEXT ? 1 : -1));
        x70_menu_refresh_choices(item);
        x70_menu_redraw();
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    } else if (roles[index] == ROW_OFF) {
        RecipesXp4_off();
#endif
    } else if (roles[index] == ROW_NONE) {
        if (RecipesXp4_catalogState() <= 0) {
            scan_retries = 0;
            (void)RecipesXp4_catalogScan();
        }
    } else if (roles[index] == ROW_RECIPE) {
        int recipe = first;
        for (unsigned int i = 0; i < index; i++) recipe += roles[i] == ROW_RECIPE;
        const RecipesXp4_Ref *ref = RecipesXp4_catalogCachedRef(recipe);
#ifdef RECIPES_XP4_NATIVE_SETTINGS
        (void)RecipesXp4_applyRef(ref);
#else
        if (!RecipesXp4_applyRef(ref)) {
            strcpy(applied_file, ref->file);
            set_applied_name(RecipesXp4_catalogCachedName(recipe));
        }
#endif
    }
}

/* PREV and NEXT turn the page and keep the list open; a recipe row applies and stock closes. */
static int keep_open(const struct x70_menu_item *item, unsigned int index)
{
    unsigned char roles[CAPACITY];
    int first;
    (void)item;
    return index < page_rows(RecipesXp4_catalogCachedCount(), current_page, roles, &first) &&
           (roles[index] == ROW_PREV || roles[index] == ROW_NEXT);
}

static unsigned int value_resource(const struct x70_menu_item *item)
{
    (void)item;
#ifndef RECIPES_XP4_NATIVE_SETTINGS
    if (RecipesXp4_catalogCachedCount() <= 0) return 0;
#endif
    return XPP_MENU_TEXT_WORD(applied_caption);
}

static const struct x70_menu_choices choices = {
    .count = count, .label = label, .current = current, .apply = apply,
    .checkpoint = open_list, .restore = unstage, .commit = commit, .keep_open = keep_open
};

X70_MENU_ITEM(recipes_chooser_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = CHOOSER_KEY, .label = "RECIPES",
    .dynamic_choices = &choices, .choice_capacity = CAPACITY,
    .value_resource_fn = value_resource,
};
/* The rows that can hold a recipe, the chooser's options; the other rows only turn pages. */
X70_MENU_CHOICE_KEYS(recipes_chooser_item, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14);

/* UI task. */
static void refresh_list(void)
{
    int n;
    RecipesXp4_catalogPublish();
    n = RecipesXp4_catalogCachedCount();
    current_page = clamp_page(n, current_page);
    staged = -1;
#ifndef RECIPES_XP4_NATIVE_SETTINGS
    if (n <= 0 || (applied_file[0] && RecipesXp4_catalogCachedFind(applied_file) < 0)) {
        applied_file[0] = '\0';
        set_applied_name(0);
    }
#endif
    (void)x70_menu_refresh_choices(&recipes_chooser_item);
    x70_menu_redraw();
}

/* Timer task: a scan ended, so the UI task publishes it and a list opened meanwhile shows the new catalog.
 * Retry transiently if card I/O stayed busy. */
static void catalog_scanned(int status, int n)
{
    (void)n;
    if (status == -16 && scan_retries < SCAN_RETRIES) {
        ++scan_retries;
        (void)RecipesXp4_catalogScan();
    } else if (status == 0 || status == -19) {
        scan_retries = 0;
    }
    if (!xpp_menu_post_pending(refresh_list)) (void)x70_menu_post(refresh_list);
}

static void chooser_boot(void)
{
    RecipesXp4_catalogOnScanned(catalog_scanned);
    RecipesXp4_catalogBoot();
}
FM_ON(FM_BootSettings, chooser_boot);
