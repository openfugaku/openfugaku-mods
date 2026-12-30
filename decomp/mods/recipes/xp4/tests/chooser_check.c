/* Host check of the X-T3 recipe chooser (../chooser.c): pure count/label, page clamping
 * in commit and scan-complete listener, and scan triggers only from boot/listener/commit. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../chooser.c"

struct x70_menu_node ui_shooting_menu_node;

static int mock_state;
static int mock_count;
static int scan_calls;
static int post_calls;
static int apply_calls;
static const RecipesXp4_Ref *last_apply_ref;
static int refresh_calls;
static int redraw_calls;
static int focal_refresh_calls;
static const char *mock_loaded_name;
static void (*posted_cb)(void);
static RecipesXp4_ScanDone registered_listener;
static RecipesXp4_Ref mock_refs[RECIPES_XP4_MAX];
static char mock_names[RECIPES_XP4_MAX][RECIPES_XP4_NAME_MAX + 1];

void RecipesXp4_catalogOnScanned(RecipesXp4_ScanDone listener) { registered_listener = listener; }
int RecipesXp4_catalogScan(void) { ++scan_calls; return 0; }
void RecipesXp4_catalogBoot(void) { ++scan_calls; }
static int state_calls;
static int refresh_event_calls;
static int card_ready_calls;
/* Stands for the cardio-touching path; the chooser must reach it only on events. */
int RecipesXp4_catalogState(void) { ++state_calls; ++card_ready_calls; return mock_state; }
void RecipesXp4_catalogRefresh(void) { ++refresh_event_calls; ++card_ready_calls; }
static int publish_calls;
static int publish_order_ok;
void RecipesXp4_catalogPublish(void) { ++publish_calls; publish_order_ok = (refresh_event_calls == 0); }
int RecipesXp4_catalogCachedCount(void) { return mock_count; }
const RecipesXp4_Ref *RecipesXp4_catalogCachedRef(int index)
{
    return index >= 0 && index < mock_count ? &mock_refs[index] : 0;
}
const char *RecipesXp4_catalogCachedName(int index)
{
    return index >= 0 && index < mock_count ? mock_names[index] : 0;
}
int RecipesXp4_catalogCachedFind(const char *file)
{
    for (int i = 0; i < mock_count; ++i) if (!strcmp(mock_refs[i].file, file)) return i;
    return -1;
}
int RecipesXp4_applyRef(const RecipesXp4_Ref *ref)
{
    ++apply_calls;
    last_apply_ref = ref;
    return 0;
}

int x70_menu_refresh_choices(const struct x70_menu_item *item) { (void)item; ++refresh_calls; return 0; }
void x70_menu_redraw(void) { ++redraw_calls; }
void Focalized_xt3RootValuesChanged(void) { ++focal_refresh_calls; }
const char *RecipesXp4_loadedName(void) { return mock_loaded_name; }
int x70_menu_post(void (*callback)(void)) { ++post_calls; posted_cb = callback; return 0; }
int xpp_menu_post_pending(void (*callback)(void)) { return posted_cb == callback; }

static void set_catalog(int n)
{
    int i;
    mock_state = 2;
    mock_count = n;
    for (i = 0; i < n; ++i) {
        sprintf(mock_refs[i].file, "R%03d.JSN", i);
        mock_refs[i].folder = FM_RECIPE_CSETTING;
        sprintf(mock_names[i], "RECIPE %03d", i);
    }
}

static unsigned int sim_get_of(void)
{
    const struct x70_menu_choices *c = recipes_chooser_item.dynamic_choices;
    unsigned int n = c->count(&recipes_chooser_item);
    int cur = c->current(&recipes_chooser_item);
    return cur >= 0 && (unsigned int)cur < n ? (unsigned int)cur : 0;
}

static void sim_set_of(unsigned int index)
{
    const struct x70_menu_choices *c = recipes_chooser_item.dynamic_choices;
    if (index >= c->count(&recipes_chooser_item)) return;
    if (c->current(&recipes_chooser_item) == (int)index) return;
    c->apply(&recipes_chooser_item, index);
}

static void sim_open(unsigned int *saved_out)
{
    const struct x70_menu_choices *c = recipes_chooser_item.dynamic_choices;
    *saved_out = sim_get_of();
    c->checkpoint(&recipes_chooser_item);
}

static void sim_commit(unsigned int *saved_out)
{
    const struct x70_menu_choices *c = recipes_chooser_item.dynamic_choices;
    c->commit(&recipes_chooser_item, sim_get_of());
    sim_open(saved_out);
}

static void sim_back(void)
{
    recipes_chooser_item.dynamic_choices->restore(&recipes_chooser_item);
}

int main(void)
{
    const struct x70_menu_choices *c = recipes_chooser_item.dynamic_choices;
    unsigned int saved = 0;

    assert(c->checkpoint && c->restore);
    assert(recipes_chooser_item.value_resource_fn);

    /* Boot registers listener and triggers initial scan. */
    chooser_boot();
    assert(registered_listener == catalog_scanned);
    assert(scan_calls == 1);
    assert(c->current(&recipes_chooser_item) == -1);
    assert(recipes_chooser_item.value_resource_fn(&recipes_chooser_item) == 0);

    /* Draw callbacks (count/label) are pure: do not start scans when state == 0 or < 0. */
    mock_state = 0;
    assert(c->count(&recipes_chooser_item) == 1);
    assert(!strcmp(c->label(&recipes_chooser_item, 0), "NONE"));
    assert(scan_calls == 1);

    mock_state = -16;
    assert(c->count(&recipes_chooser_item) == 1);
    assert(!strcmp(c->label(&recipes_chooser_item, 0), "NONE"));
    assert(scan_calls == 1);

    /* Committing NONE triggers a scan when state <= 0 (both negative and 0). */
    c->commit(&recipes_chooser_item, 0);
    assert(scan_calls == 2);
    mock_state = 0;
    c->commit(&recipes_chooser_item, 0);
    assert(scan_calls == 3);

    /* Scan-complete listener retries transiently on -16 (bounded) and posts UI refresh. */
    posted_cb = 0;
    catalog_scanned(-16, 0);
    assert(scan_calls == 4 && posted_cb == refresh_list);
    catalog_scanned(-16, 0);
    assert(scan_calls == 5);
    catalog_scanned(-16, 0);
    assert(scan_calls == 5); /* bounded at SCAN_RETRIES == 2 */

    /* Refresh posts coalesce: a second scan end while one is pending posts nothing. */
    posted_cb = 0;
    post_calls = 0;
    catalog_scanned(0, 0);
    catalog_scanned(0, 0);
    assert(post_calls == 1 && posted_cb == refresh_list);

    /* Populate 30 recipes (3 pages: 0..13, 14..27, 28..29). Neutral I.Q. caption before any apply. */
    set_catalog(30);
    catalog_scanned(0, 30);
    assert(posted_cb == refresh_list);
    posted_cb();
    assert(current_page == 0 && refresh_calls == 1 && redraw_calls == 1);
    assert(recipes_chooser_item.value_resource_fn(&recipes_chooser_item) ==
           XPP_MENU_TEXT_WORD(applied_caption));
    assert(!strcmp(applied_caption.text, "---"));
    assert(c->count(&recipes_chooser_item) == 15); /* 14 + NEXT */
    assert(!strcmp(c->label(&recipes_chooser_item, 14), "NEXT >"));

    /* Highlight row 1 (index 1) then commit via get_of -> applies recipe 1, clears staging,
     * updates I.Q. caption, and save_value after commit keeps the next open clean. */
    sim_open(&saved);
    assert(saved == 0 && c->current(&recipes_chooser_item) == -1);
    sim_set_of(1);
    assert(c->current(&recipes_chooser_item) == 1);
    sim_commit(&saved);
    assert(apply_calls == 1 && last_apply_ref == &mock_refs[1]);
    assert(c->current(&recipes_chooser_item) == 1); /* applied row is marked */
    assert(saved == 1);
    assert(!strcmp(applied_caption.text, "RECIPE 001"));

    /* Next open: highlight row 1 then return to row 0 -> applies recipe 0. */
    sim_open(&saved);
    assert(saved == 1 && c->current(&recipes_chooser_item) == 1);
    sim_set_of(1);
    assert(c->current(&recipes_chooser_item) == 1);
    sim_set_of(0);
    assert(c->current(&recipes_chooser_item) == 0);
    sim_commit(&saved);
    assert(apply_calls == 2 && last_apply_ref == &mock_refs[0]);
    assert(c->current(&recipes_chooser_item) == 0);
    assert(!strcmp(applied_caption.text, "RECIPE 000"));

    /* PREV/NEXT navigation through staged cursor moves + commit leaves applied caption intact. */
    sim_open(&saved);
    assert(saved == 0 && c->current(&recipes_chooser_item) == 0);
    sim_set_of(14); /* NEXT > on page 0 -> page 1 */
    sim_commit(&saved);
    assert(current_page == 1 && c->current(&recipes_chooser_item) == -1 && saved == 0);
    assert(c->count(&recipes_chooser_item) == 16); /* PREV + 14 + NEXT */
    assert(!strcmp(applied_caption.text, "RECIPE 000"));

    sim_open(&saved);
    sim_set_of(15); /* NEXT > on page 1 -> page 2 */
    sim_commit(&saved);
    assert(current_page == 2 && c->current(&recipes_chooser_item) == -1);
    assert(c->count(&recipes_chooser_item) == 3); /* PREV + 2 recipes */
    assert(!strcmp(c->label(&recipes_chooser_item, 1), "RECIPE 028"));

    sim_open(&saved);
    sim_set_of(1); /* RECIPE 028 */
    sim_commit(&saved);
    assert(apply_calls == 3 && last_apply_ref == &mock_refs[28]);
    assert(!strcmp(applied_caption.text, "RECIPE 028"));

    sim_open(&saved);
    sim_set_of(0); /* < PREV on page 2 -> page 1 */
    sim_commit(&saved);
    assert(current_page == 1 && c->current(&recipes_chooser_item) == -1);

    sim_open(&saved);
    sim_set_of(0); /* < PREV on page 1 -> page 0 */
    sim_commit(&saved);
    assert(current_page == 0 && c->current(&recipes_chooser_item) == -1);

    /* The load a commit started ended with no recipe: the row names the last applied recipe again, no row is
     * marked, and both menus are told. Before any recipe was applied it is "---". */
    c->commit(&recipes_chooser_item, 2);
    assert(apply_calls == 4 && !strcmp(applied_caption.text, "RECIPE 002"));
    redraw_calls = 0;
    mock_loaded_name = "RECIPE 028";
    RecipesXp4_chooserNotApplied();
    assert(!strcmp(applied_caption.text, "RECIPE 028") && c->current(&recipes_chooser_item) == -1);
    assert(redraw_calls == 1 && focal_refresh_calls == 1);
    mock_loaded_name = 0;
    RecipesXp4_chooserNotApplied();
    assert(!strcmp(applied_caption.text, "---"));
    apply_calls = 3;
    last_apply_ref = &mock_refs[28];
    set_applied_name("RECIPE 028");

    /* Highlight row 2 then BACK (restore): does not apply, clears staging, keeps caption. */
    sim_open(&saved);
    sim_set_of(2);
    assert(c->current(&recipes_chooser_item) == 2);
    sim_back();
    assert(c->current(&recipes_chooser_item) == -1);
    assert(apply_calls == 3 && last_apply_ref == &mock_refs[28]);
    assert(!strcmp(applied_caption.text, "RECIPE 028"));

    /* Catalog shrinks to 5 recipes: count/label remain pure without mutating current_page,
     * and the scan-complete UI callback clamps current_page back to 0. */
    set_catalog(30);
    c->commit(&recipes_chooser_item, 14); /* -> page 1 */
    c->commit(&recipes_chooser_item, 15); /* -> page 2 */
    assert(current_page == 2);
    set_catalog(5);
    assert(c->count(&recipes_chooser_item) == 5);
    assert(current_page == 2); /* unchanged by count() */
    assert(!strcmp(c->label(&recipes_chooser_item, 0), "RECIPE 000"));
    assert(current_page == 2); /* unchanged by label() */

    posted_cb = 0;
    catalog_scanned(0, 5);
    assert(posted_cb == refresh_list);
    posted_cb();
    assert(current_page == 0);

    /* Catalog shrinks while user commits a stale NEXT/PREV or page: commit clamps current_page. */
    set_catalog(30);
    c->commit(&recipes_chooser_item, 14); /* -> page 1 */
    c->commit(&recipes_chooser_item, 15); /* -> page 2 */
    assert(current_page == 2);
    set_catalog(18); /* max_page = 1 */
    c->commit(&recipes_chooser_item, 0); /* PREV on clamped page 1 -> page 0 */
    assert(current_page == 0);

    /* Applied mark: current() is the applied row on its page only, and a rescan keeps it. */
    set_catalog(30);
    posted_cb = 0;
    catalog_scanned(0, 30);
    posted_cb();
    c->commit(&recipes_chooser_item, 3); /* RECIPE 003 on page 0 */
    assert(apply_calls == 4 && last_apply_ref == &mock_refs[3]);
    assert(c->current(&recipes_chooser_item) == 3);
    c->commit(&recipes_chooser_item, 14); /* NEXT > -> page 1 */
    assert(current_page == 1 && c->current(&recipes_chooser_item) == -1);
    c->commit(&recipes_chooser_item, 0); /* < PREV -> page 0 */
    assert(current_page == 0 && c->current(&recipes_chooser_item) == 3);
    c->commit(&recipes_chooser_item, 14); /* NEXT > -> page 1 */
    posted_cb = 0;
    catalog_scanned(0, 30);
    posted_cb();
    assert(c->current(&recipes_chooser_item) == -1); /* page 1 does not hold it */
    c->commit(&recipes_chooser_item, 0); /* < PREV -> page 0 */
    assert(c->current(&recipes_chooser_item) == 3); /* kept across the rescan */
    /* A rescan that no longer lists the applied recipe drops the mark. */
    set_catalog(30);
    strcpy(mock_refs[3].file, "GONE.JSN");
    posted_cb = 0;
    catalog_scanned(0, 30);
    posted_cb();
    assert(c->current(&recipes_chooser_item) == -1);
    assert(!strcmp(applied_caption.text, "---"));

    /* keep_open: only PREV and NEXT keep the list open; recipe, NONE and out-of-range rows
     * let stock close it. */
    assert(c->keep_open);
    set_catalog(30);
    current_page = 0;
    assert(!c->keep_open(&recipes_chooser_item, 0));
    assert(c->keep_open(&recipes_chooser_item, 14));
    assert(!c->keep_open(&recipes_chooser_item, 15));
    current_page = 1;
    assert(c->keep_open(&recipes_chooser_item, 0));
    assert(!c->keep_open(&recipes_chooser_item, 1));
    assert(c->keep_open(&recipes_chooser_item, 15));
    current_page = 2;
    assert(c->keep_open(&recipes_chooser_item, 0));
    assert(!c->keep_open(&recipes_chooser_item, 1));
    assert(!c->keep_open(&recipes_chooser_item, 3));
    set_catalog(5);
    current_page = 0;
    assert(!c->keep_open(&recipes_chooser_item, 0) && !c->keep_open(&recipes_chooser_item, 4));
    set_catalog(0);
    assert(!c->keep_open(&recipes_chooser_item, 0));
    set_catalog(30);
    current_page = 0;

    /* Up to 15 recipes list on one page; 16 page as 14 and NEXT, then PREV and 2. A recipe only
     * ever sits in rows 0..14 (X70_MENU_CHOICE_KEYS). */
    set_catalog(15);
    current_page = 0;
    assert(c->count(&recipes_chooser_item) == 15);
    assert(!strcmp(c->label(&recipes_chooser_item, 14), "RECIPE 014"));
    set_catalog(16);
    assert(c->count(&recipes_chooser_item) == 15);
    assert(!strcmp(c->label(&recipes_chooser_item, 14), "NEXT >"));
    c->commit(&recipes_chooser_item, 14);
    assert(current_page == 1 && c->count(&recipes_chooser_item) == 3);
    assert(!strcmp(c->label(&recipes_chooser_item, 2), "RECIPE 015"));
    current_page = 0;

    /* Empty catalog resets I.Q. caption back to neutral NONE fallback. */
    set_catalog(0);
    catalog_scanned(0, 0);
    posted_cb();
    assert(recipes_chooser_item.value_resource_fn(&recipes_chooser_item) == 0);
    assert(!strcmp(applied_caption.text, "---"));

    /* The list stays the same while a rescan is in flight (state 1) or after a failed one. */
    set_catalog(5);
    current_page = 0;
    mock_state = 1;
    assert(c->count(&recipes_chooser_item) == 5);
    assert(!strcmp(c->label(&recipes_chooser_item, 2), "RECIPE 002"));
    mock_state = -5;
    assert(c->count(&recipes_chooser_item) == 5);
    mock_state = 2;

    /* Draw callbacks never reach the cardio-touching catalog calls. */
    state_calls = refresh_event_calls = card_ready_calls = publish_calls = 0;
    (void)c->count(&recipes_chooser_item);
    (void)c->label(&recipes_chooser_item, 0);
    (void)c->current(&recipes_chooser_item);
    (void)c->keep_open(&recipes_chooser_item, 0);
    (void)recipes_chooser_item.value_resource_fn(&recipes_chooser_item);
    c->apply(&recipes_chooser_item, 1);
    assert(card_ready_calls == 0);
    /* Opening the list is an event: one stale check. */
    c->checkpoint(&recipes_chooser_item);
    assert(refresh_event_calls == 1 && card_ready_calls == 1);
    /* A publish still pending (lost post) is published when the list opens, before the refresh. */
    assert(publish_calls == 1 && publish_order_ok);

    /* A finished scan with zero recipes shows NONE. */
    set_catalog(0);
    mock_state = 2;
    catalog_scanned(0, 0);
    posted_cb();
    assert(c->count(&recipes_chooser_item) == 1);
    assert(!strcmp(c->label(&recipes_chooser_item, 0), "NONE"));

    puts("chooser ok");
    return 0;
}