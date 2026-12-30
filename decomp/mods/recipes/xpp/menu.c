/* RECIPES (XPP): the X70's RECIPES card pages on lib/menu's dynamic I.Q. pages (XPP_MENU_DYNAMIC, lib/menu
 * README "Dynamic pages"). The flow copies the X70 (recipes/README.md, menu.c, page.c, try.c; X70-vs-X100F
 * comparison and the deviations: X100F research notes, the X100F port notes "RECIPES pages"):
 *
 *   I.Q. > RECIPES          value: the loaded recipe (NAME, NAME* once a setting it sets changed, NONE;
 *                           TRYING while a TRY waits for KEEP or UNDO). OK/RIGHT opens RECIPES (or, while
 *                           trying, the KEEP/UNDO question).
 *   RECIPES                 NEW RECIPE, PASTE (with a copy), SHOW/HIDE RECIPES, then the groups: MY RECIPES
 *                           (always), FAVORITES (with one), one per film in the picker's order with the film's
 *                           full name, OTHER; the value is the count. OK/RIGHT opens a group. The cursor
 *                           starts on the loaded recipe's film group, else NEW RECIPE.
 *   <GROUP>                 every recipe of the group (no splits; the list scrolls). OK loads the recipe (when
 *                           the loaded recipe shows `*`, "Save Changes To NAME?" asks first); RIGHT opens its page.
 *   <RECIPE NAME>           TRY, SAVE CURRENT SETTINGS (SAVE TO MY RECIPES on an original), UPDATE and REVERT
 *                           (the loaded, edited recipe), PIN TO, COPY, RENAME, MOVE, FAVORITE, DELETE (HIDE on an
 *                           original), then the recipe's saved values, read only.
 *   SHOW/HIDE RECIPES       every recipe by group; OK shows or hides one.
 *   a question              the X70's dialogs as a page: its two buttons, then (Save Changes) the review.
 *
 * Loading writes stock settings through stock's own apply (fields.c): only values a stock menu row offers, as
 * choosing them in the I.Q. menu does. Nothing here writes the card while the menu is open: saves, deletes and
 * marks go through lib/settings' idle gate.
 *
 */
#include <string.h>
#ifdef FM_XT20_STOCK_MENU
#include "actions.generated.h"
#include "xpp_stock_feel_icons.h"
#endif
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "fm_event.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_settings.h"
#include "fm_cardio.h"
#include "fm_cardio_shot.h"
#include "recipes_xpp.h"
#include "../receive.h"
#ifdef XPP_RECIPES_FILES
/* The shared recipes API; without files (X100F) its recipes_select() would clash with the RECIPES entry below. */
#include "../recipes.h"
#include "fm_custom_setting.h"
#include "fm_owner.h"
#include "fm_text_entry.h"
#include "x70_settings.h"
#include "../../recipe-qr-export/xpp/page.h"
/* IMPORT RECIPE on Fn: an X-T20 route opens the menu first (lib/menu/navigation). */
#if defined(XPP_TARGET_XT20_211_H) && (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
#define RECIPES_IMPORT_FN 1
#include "xpp_menu_navigation.h"
#endif
#pragma weak FM_RecipeQr_show
#endif

#ifdef XPP_RECIPES_FULL
#ifndef XPP_MENU_RELABEL
#error "recipes/xpp needs lib/menu's XPP_MENU_RELABEL"
#endif
#ifndef XPP_MENU_DYNAMIC
#error "recipes/xpp needs lib/menu's XPP_MENU_DYNAMIC (the X70's RECIPES pages)"
#endif

/* Emulator walks only (scratch builds, -DRX_WALK_STAY=1): the emulator's MENU does not open the menu again after it
 * closed (camera test M too, 2026-11-10), so a walk build keeps the menu open where the X70 closes it (OK's load, TRY); the
 * flow after that (TRYING, KEEP/UNDO, `*`) can then be captured in one run. Never set on a card. */
#ifdef RX_WALK_STAY
#define CLOSE_MENU XPP_MENU_DYN_CONSUME
#else
#define CLOSE_MENU XPP_MENU_DYN_EXIT
#endif
enum { G_MINE = -1, G_FAVORITES = -2, G_OTHER = -3 };
#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
#define CARD_GROUPS XPP_FILM_CARDS      /* a group per card film */
#elif defined(XPP_RECIPES_CARD_FILMS)
#define CARD_GROUPS FILM_USER_CAPACITY
#else
#define CARD_GROUPS 0
#endif
enum { VIEWS = 2, GROUPS = 25 + CARD_GROUPS, TOP = 3, LABEL = 36, MAIN_NAME_MAX = 10 };
enum { P_LIST, P_MANAGE, P_GROUP, P_RECIPE, P_ASK, P_PIN, P_VALUE,
#ifdef XPP_RECIPES_FILES
       P_CONTROL, P_CONTROL_VALUE, P_FAVORITES, P_EDITOR, P_AUTHOR,
#endif
       P_IMPORT, PAGES };
/* A recipe page's actions, in the X70's order (page.c). */
enum { R_TRY, R_DRAFT, R_SAVE, R_UPDATE, R_REVERT, R_PIN, R_UNPIN, R_FAVORITE, R_MOVE, R_RENAME, R_DELETE, R_COPY,
#ifdef XPP_RECIPES_FILES
       R_PROTECT, R_EDIT_CHECK, R_RESET, R_COMPARE, R_AUTHOR, R_HIDE,
#endif
       R_ACTIONS, R_SHOW_QR = R_ACTIONS };

X70_SHARED volatile int rx_loaded = -1;
X70_SHARED volatile unsigned int rx_changed_mask;
X70_SHARED volatile int rx_actions_done[16];             /* per action, tests */
X70_SHARED volatile int rx_trying = -1;                  /* the recipe a TRY applied, -1: not trying */
X70_SHARED volatile int rx_active = -1;                  /* the active C number (recipes_xpp.h), -1: BASE */

extern struct xpp_menu_list ui_shooting_menu_node;
extern char rx_reload_file[13];
extern const struct xpp_menu_item recipes_list;
extern int FM_FocalEditorLive_open(void) __attribute__((weak));
int rec_setparam(void);
int rec_setparam_blocked(void);

/* ---- text helpers ---- */

static void copy_text(char *out, const char *in, int size)
{
    int n = 0;
    while (in[n] && n < size - 1) { out[n] = in[n] >= ' ' && in[n] <= '~' ? in[n] : '?'; ++n; }
    out[n] = 0;
}
static void text_int(char *out, int n)
{
    char d[8];
    int i = 0;
    if (n < 0) { *out++ = '-'; n = -n; }
    do { d[i++] = (char)('0' + n % 10); n /= 10; } while (n && i < 7);
    while (i) *out++ = d[--i];
    *out = 0;
}
static void upper(char *out, const char *in, int size)
{
    int n = 0;
    while (in[n] && n < size - 1) { char c = in[n]; out[n++] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
    out[n] = 0;
}
static int loaded_ok(void) { return rx_loaded >= 0 && rx_loaded < rx_count; }
#ifdef XPP_RECIPES_FILES
unsigned int recipes_current_mark(unsigned int *icon)
{
    const unsigned int slot = (unsigned int)rx_active;
    *icon = slot >= 7u && loaded_ok() ? RECIPES_ICON_LIBRARY : 0;
    return slot < 7u ? slot + 1u : 0;
}
#endif
static int edited(int recipe) { return recipe == rx_loaded && loaded_ok() && rx_changed_mask; }
/* "C1 C3": the recipe's pins (the X70's pin badges, as text). */
static void pin_badges(int recipe, char *out, int size)
{
    unsigned int mask = recipe >= 0 && recipe < rx_count ? rx_pins_of(rx_recipes[recipe].file) : 0;
    int slot, n = 0;
    out[0] = 0;
    for (slot = 0; slot < 7; ++slot) {
        if (!(mask >> slot & 1) || n + 4 > size) continue;
        if (n) out[n++] = ' ';
        out[n++] = 'C';
        out[n++] = (char)('1' + slot);
        out[n] = 0;
    }
}

/* ---- groups (the X70's marks.c: view 0 RECIPES, view 1 SHOW/HIDE) ---- */

/* Groups follow the X70's popularity order (recipes marks.c popular_films; the common films on top, the
 * plain ones at the bottom): CLASSIC CHROME, CLASSIC NEGATIVE, LEICA X, NOSTALGIC NEGATIVE, REALA ACE, ETERNA, ETERNA BLEACH,
 * PROVIA, VELVIA, ASTIA, PRO NEG. HI, PRO NEG. STD, ACROS (+Ye/R/G), MONOCHROME (+Ye/R/G), SEPIA, then NEUTRAL (not in the
 * X70's list), in remote codes (fields.c; Neutral's is RX_FILM_NEUTRAL). Every film with a code has its own group. */
static const short film_order[] = {11, 17, 21, 19, 20, 16, 18, 1, 2, 3, 4, 5, 12, 13, 14, 15, 6, 7, 8, 9, 10, RX_FILM_NEUTRAL};
struct group { int kind, count; unsigned char members[RX_MAX]; };
static struct group groups[VIEWS][GROUPS];
int rx_group_counts[VIEWS];                     /* global: read by the checks */
#define rx_group_count rx_group_counts[0]

/* CARD FILMS: each loaded card film has its group after the stock and added films (the X70's card-film groups), named
 * by the film (rx_film_display); codes XPP_FILM_CARD_FIRST_REMOTE + slot. */
static int card_film_code(int code)
{
#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
    return code >= XPP_FILM_CARD_FIRST_REMOTE && code < XPP_FILM_CARD_FIRST_REMOTE + XPP_FILM_CARDS &&
        rx_film_display(code) != 0;
#elif defined(XPP_RECIPES_CARD_FILMS)
    return FM_XppFilm_isCardId(code) && rx_film_display(code) != 0;
#else
    (void)code;
    return 0;
#endif
}
static int film_listed(int code)
{
    unsigned int i;
    for (i = 0; i < sizeof film_order / sizeof film_order[0]; ++i) if (film_order[i] == code) return 1;
    return card_film_code(code);
}
static int member_of(const struct rx_recipe *r, int kind, int view)
{
    if (!view && r->hidden) return 0;
    if (kind == G_MINE) return !r->credited;
    if (kind == G_FAVORITES) return r->favorite;
    if (kind == G_OTHER) return !(r->present & 1u << RX_FILM) || !film_listed(r->value[RX_FILM]);
    return (r->present & 1u << RX_FILM) && r->value[RX_FILM] == kind;
}
static void add_group(int view, int kind, int always)
{
    struct group *g;
    int i, n = 0, k;
    if (rx_group_counts[view] == GROUPS) return;
    g = &groups[view][rx_group_counts[view]];
    for (i = 0; rx_state == RX_READY && i < rx_count; ++i) {
        int rank;
        if (!member_of(&rx_recipes[i], kind, view)) continue;
        rank = kind == G_FAVORITES ? rx_favorite_rank(i) : rx_rank(i);
        for (k = n; k > 0; --k) {           /* insertion by rank: at most RX_MAX */
            int other = kind == G_FAVORITES ? rx_favorite_rank(g->members[k - 1]) : rx_rank(g->members[k - 1]);
            if (other <= rank) break;
            g->members[k] = g->members[k - 1];
        }
        g->members[k] = (unsigned char)i;
        ++n;
    }
    if (!n && !always) return;
    g->kind = kind;
    g->count = n;
    ++rx_group_counts[view];
}
static void build_groups(void)
{
    unsigned int i;
    int view;
    for (view = 0; view < VIEWS; ++view) {
        rx_group_counts[view] = 0;
        add_group(view, G_MINE, 1);
        if (!view) add_group(view, G_FAVORITES, 0);
        for (i = 0; i < sizeof film_order / sizeof film_order[0]; ++i) add_group(view, film_order[i], 0);
#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
        for (i = 0; i < XPP_FILM_CARDS; ++i)
            if (card_film_code(XPP_FILM_CARD_FIRST_REMOTE + (int)i)) add_group(view, XPP_FILM_CARD_FIRST_REMOTE + (int)i, 0);
#elif defined(XPP_RECIPES_CARD_FILMS)
        for (i = FILM_USER_FIRST; i <= FILM_USER_LAST; ++i)
            if (card_film_code((int)i)) add_group(view, (int)i, 0);
#endif
        add_group(view, G_OTHER, 0);
    }
}
/* MY RECIPES, FAVORITES, the film's full name in capitals (the X70's group_name), OTHER. */
static void group_name(int kind, char *out, int size)
{
    const char *film = kind > 0 ? (card_film_code(kind) ? rx_film_display(kind) : rx_film_name(kind)) : 0;
#ifdef XPP_RECIPES_FILES
    const char *marked = "STARRED";
#else
    const char *marked = "FAVORITES";
#endif
    upper(out, kind == G_MINE ? "MY RECIPES" : kind == G_FAVORITES ? marked : film ? film : "OTHER", size);
}
/* The film group (view 0) listing a recipe, or -1. */
static int film_group_of(int recipe)
{
    int g, k;
    for (g = 0; g < rx_group_counts[0]; ++g) {
        if (groups[0][g].kind < 0) continue;
        for (k = 0; k < groups[0][g].count; ++k) if (groups[0][g].members[k] == recipe) return g;
    }
    return -1;
}

/* ---- film icons (the X70's row icons, enroll_icons): asked by lib/menu at every draw of a row (uilib task: read
 * only), so a reload, regroup or MOVE never leaves a stale icon. A recipe shows its film's picker icon (PROVIA's
 * without a film, as the X70), a film group its film's, OTHER its first recipe's; MY RECIPES and FAVORITES keep an
 * empty column (the X70's person and star are not in this body's art). The ids are the picker's, so the FILM ICONS
 * pack draws them (fields.c rx_film_icon); no memory of their own. ---- */
static unsigned int recipe_icon(int recipe)
{
    unsigned int icon;
    if (recipe < 0 || recipe >= rx_count) return 0;
    icon = rx_recipes[recipe].present & 1u << RX_FILM ? rx_film_icon(rx_recipes[recipe].value[RX_FILM], 0) : 0;
    return icon ? icon : rx_film_icon(1, 0);
}
static unsigned int group_icon(int v, int g)
{
    int kind;
    if (rx_state != RX_READY || g < 0 || g >= rx_group_counts[v]) return 0;
    kind = groups[v][g].kind;
    if (kind > 0) return rx_film_icon(kind, 0);
    if (kind == G_OTHER && groups[v][g].count) return recipe_icon(groups[v][g].members[0]);
    return 0;
}

/* ---- the state the pages share ---- */

static int view;                                /* 0 RECIPES, 1 SHOW/HIDE */
static int open_group = -1;                     /* the group P_GROUP shows */
static char open_title[LABEL];
/* The open group's members, copied when it opens (groups move under it only when RECIPES opens again). */
static unsigned char open_members[RX_MAX];
static int open_count;
#ifdef XPP_RECIPES_FILES
static int shortcut;
#endif
static int page_recipe = -1;                    /* the recipe P_RECIPE shows */
static int moving = -1, move_from;              /* MOVE: the member position carried, and where it came from */
static unsigned char move_saved[RX_MAX];
static struct rx_recipe clipboard;
static int clipboard_valid;
static struct rx_snapshot try_snapshot;         /* RAM only: power off while trying keeps the try (KEEP) */
static char pending_load[13];                   /* a recipe to load after a save lands (Save Changes, then load) */
char rx_status_text[LABEL] = "";                /* the last action's result, on its row; global: read by the checks */
static int status_row = -1, status_page = -1;
static void status(int page, int row, const char *text)
{
    status_page = page;
    status_row = row;
    copy_text(rx_status_text, text, LABEL);
}
static const char *status_of(int page, int row)
{
    return status_page == page && status_row == row && rx_status_text[0] ? rx_status_text : 0;
}
/* A save or delete waits for the menu to close (catalog.c). The row that accepted it reads SAVES/DELETES ON EXIT until
 * the card operation has finished, then shows nothing (done) or SAVE FAILED; a second request meanwhile is refused with
 * WAITING. Without this, the accepted row's text stayed after the save had landed. */
#define WAITING "CLOSE THE MENU FIRST"
static int queued_page = -1, queued_row = -1, queued_delete;
static void queued(int page, int row, const char *text)
{
    status(page, row, text);
    queued_page = page;
    queued_row = row;
    queued_delete = text[0] == 'D';             /* DELETES ON EXIT */
}
/* The waiting operation finished: clear its row's text and any WAITING refusal, or report the failure on its row. */
static void queued_done(int failed)
{
    int page = queued_page, row = queued_row;
    queued_page = queued_row = -1;
    if ((page >= 0 && status_page == page && status_row == row) || !strcmp(rx_status_text, WAITING)) {
        status_page = -1;
        rx_status_text[0] = 0;
    }
    if (failed) status(page >= 0 ? page : P_RECIPE, page >= 0 ? row : R_SAVE,
                       page >= 0 && queued_delete ? "DELETE FAILED" : "SAVE FAILED");
}

/* Settings changed by a load, a TRY, a REVERT or an UNDO: publish them to live view as stock's popups do (not
 * during a shot: stock's own rule is no live-view change from S1 until ready). */
extern volatile unsigned char menu_open;
static int card_busy(void) { return *(struct FM_CardioJob *volatile *)&FM_cardioActive != 0; }
/* 1 from S1 until 2 s after the shot is saved (lib/cardio's shot window: the capture byte, ui m70 S1/S2, the bank-1
 * flag, the DCF counters, then XPP_CARDIO_SHOT_QUIET_MS; timer rule): a deferred change of the settings (the
 * neutral rule, ISO RECIPE's exposure inputs) waits for its end, so it never lands inside a capture. */
int rx_shot_window(void)
{
#ifdef XPP_CARDIO_SHOT_QUIET_MS
    return FM_Cardio_shotWindow();
#else
    return 0;
#endif
}
static void publish(void)
{
#ifndef XPP_RECIPES_FILES
    if (READ(menu_open)) return;                /* with the menu up, stock publishes as it closes */
#ifdef XPP_CARDIO_UI_STATE
    if (FM_Cardio_captureActive()) return;
#endif
    if (!rec_setparam_blocked()) (void)rec_setparam();
#endif
}
/* ---- a recipe page's draft (the X70's edit.c): a value row's choice edits the draft only, never the current
 * settings; the title shows `*` and SAVE CHANGES appears until it is saved or discarded. ---- */
static struct rx_recipe draft;
static int draft_of = -1;                       /* the recipe the draft belongs to (its file checked), -1: none */
static int draft_saved;                         /* SAVE CHANGES asked for: the draft is what the card gets */
static int save_lands = 1;                      /* the next landed save makes its recipe the loaded one */
static struct rx_recipe pending;                /* a SAVE CHANGES not yet written: the values the card gets */
static int pending_of = -1;
static int draft_valid(void)
{
    return draft_of >= 0 && draft_of < rx_count && !strcmp(rx_recipes[draft_of].file, draft.file);
}
static void draft_drop(void) { draft_of = -1; draft_saved = 0; }
static void draft_open(int recipe)
{
    if (recipe == draft_of && draft_valid()) return;
    draft = rx_recipes[recipe];
    draft_of = recipe;
    draft_saved = 0;
}
/* Fields (bit per rx_field, RX_CHROME) whose values differ between two recipes. */
static unsigned int values_changes(const struct rx_recipe *a, const struct rx_recipe *b)
{
    unsigned int mask = 0;
    int f;
    for (f = 0; f < RX_FIELDS; ++f) {
        unsigned int bit = 1u << f;
        if ((a->present ^ b->present) & bit) mask |= bit;
        else if (a->present & bit && a->value[f] != b->value[f]) mask |= bit;
    }
    if (a->chrome_effect != b->chrome_effect || a->chrome_blue != b->chrome_blue) mask |= 1u << RX_CHROME;
    if (a->mist_type != b->mist_type || a->mist_grade != b->mist_grade) mask |= 1u << RX_MIST;
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (a->halo_strength != b->halo_strength || (a->halo_strength && a->halo_color != b->halo_color)) mask |= 1u << RX_HALO;
#endif
    if (a->tone != b->tone) mask |= 1u << RX_TONE;
    return mask;
}
static int draft_dirty(int recipe)
{
    return recipe >= 0 && recipe == draft_of && draft_valid() && !draft_saved && values_changes(&rx_recipes[recipe], &draft);
}
/* What a recipe's page shows (its draft, edits included) and what TRY and COPY take. */
static const struct rx_recipe *page_values(int recipe)
{
    return recipe == draft_of && draft_valid() ? &draft : &rx_recipes[recipe];
}
/* The loaded recipe as the card will hold it: a SAVE CHANGES not yet written counts already (no `*` meanwhile). */
static const struct rx_recipe *loaded_values(void)
{
    return pending_of == rx_loaded && pending_of < rx_count && !strcmp(pending.file, rx_recipes[pending_of].file) ?
        &pending : &rx_recipes[rx_loaded];
}
static void loaded_changed(void) { rx_changed_mask = loaded_ok() ? rx_changes(loaded_values()) : 0; }
/* The recipe's first pin (0..6), -1 when unpinned: the C number a load makes active (the X70's recipes_accept_file). */
static int first_pin(int recipe)
{
    unsigned int mask = recipe >= 0 && recipe < rx_count ? rx_pins_of(rx_recipes[recipe].file) : 0;
    int slot;
    for (slot = 0; slot < 7; ++slot) if (mask >> slot & 1) return slot;
    return -1;
}
/* MENU/OK on a recipe: it becomes the loaded recipe (the X70's recipes_load). */
static int load(int recipe)
{
    if (recipe < 0 || recipe >= rx_count) return 0;
    if (card_busy()) return 0;                  /* never change the settings while a card request is in flight */
    rx_loaded = recipe;
    rx_active = first_pin(recipe);
    (void)rx_apply(&rx_recipes[recipe]);
    rx_isor_apply(&rx_recipes[recipe]);
#ifdef XPP_RECIPES_EDITOR
    rx_active_look_for_recipe(recipe);
#endif
    loaded_changed();
    publish();
    rx_actions_done[0]++;
    return 1;
}
/* ---- C1 to C7 for other mods (lib/recipe-in-use, fm_recipe_slots.h) ---- A slot is the recipe pinned to it, selected
 * as MENU/OK on that recipe does; a slot that names no recipe of the SD card is refused. */
#include "fm_recipe_slots.h"
static int slot_recipe(int slot)
{
    const char *file = rx_state == RX_READY ? rx_pin_file(slot - 1) : "";
    return file[0] ? rx_find(file) : -1;
}
static int slots_idle(void)
{
#ifdef XPP_RECIPES_FILES
    if (rx_selection_pending()) return 0;
#endif
    return rx_state == RX_READY && rx_trying < 0 && !card_busy();
}
static void slots_asked(const struct FM_RecipeSlotsQuery *query)
{
    query->slots->present = true;
    query->slots->idle = slots_idle();
    query->slots->selected = rx_active + 1;
}
FM_ON(FM_RecipeSlotsQuery, slots_asked);
static void slot_name_asked(const struct FM_RecipeSlotNameQuery *query)
{
    int recipe = slot_recipe(query->slot);
    if (recipe >= 0) *query->name = rx_recipes[recipe].name;
}
FM_ON(FM_RecipeSlotNameQuery, slot_name_asked);
static void slot_select_asked(const struct FM_RecipeSlotSelectAsked *asked)
{
    int recipe = slot_recipe(asked->slot);
    if (recipe < 0) { *asked->result = -4; return; }
    if (!slots_idle() || !load(recipe)) return;
    rx_active = asked->slot - 1;                /* a recipe in two slots: the one asked for */
    (void)xpp_menu_relabel(&recipes_list);
    *asked->result = 0;
    if (asked->done) asked->done(0);
}
FM_ON(FM_RecipeSlotSelectAsked, slot_select_asked);
static const char *refusal(void)
{
    return rx_save_pending ? WAITING : rx_count >= RX_MAX ? "RECIPES FULL: 72 ON CARD" : rx_state == RX_NO_CARD ? "NO CARD" : "FILE ERROR";
}
/* "MY RECIPE n" with the first n no recipe uses. */
static void new_name(char *out)
{
    int n, i;
    char num[8];
    for (n = 1; n < 1000; ++n) {
        strcpy(out, "MY RECIPE ");
        text_int(num, n);
        strcat(out, num);
        for (i = 0; i < rx_count; ++i) if (!strcmp(rx_recipes[i].name, out)) break;
        if (i == rx_count) return;
    }
}

/* ---- questions (the X70's dialogs; one page: two buttons, then the review) ---- */

static void recipe_changed(void);
enum { Q_NONE, Q_LOAD, Q_TRY, Q_SAVE, Q_UPDATE, Q_REVERT, Q_DELETE, Q_HIDE, Q_REPIN, Q_UNPIN, Q_PIN, Q_DRAFT, Q_LEAVE, Q_REPLACE_DEST, Q_ERASE_HIDDEN };
static int ask, ask_recipe, ask_from;           /* the question, its recipe, and the page that asked */
#ifdef XPP_RECIPES_FILES
enum destination_mode { DEST_EXISTING, DEST_MOVE, DEST_COPY, DEST_NEW };
static enum destination_mode destination;
static int keyboard_pin = -1, save_pin = -1;
static int start_new_name(int slot);
static int erase_hidden_pending;

static int first_erasable_hidden(void)
{
    for (int i = 0; i < rx_count; ++i)
        if (rx_recipes[i].hidden && !rx_recipes[i].protected_file && !rx_recipes[i].credited)
            return i;
    return -1;
}
static int save_copy_to(int recipe, int slot);
#endif
static int ask_slot;                            /* Q_REPIN: the slot */
static char ask_title[RX_NAME + 24];
static char ask_name[RX_NAME + 1];           /* the question's recipe: the third line (the X70's dialogs) */
/* A review value is "SAVED > NOW": two field texts of at most FIELD_TEXT - 1 characters (the longest film name,
 * "NOSTALGIC NEGATIVE", is cut to 11 as camera test P shows it) and " > ": 25 characters. */
enum { REVIEW = 22, FIELD_TEXT = 12, REVIEW_VALUE = 2 * (FIELD_TEXT - 1) + 3 + 1 };
static char review_label[REVIEW][LABEL], review_value[REVIEW][REVIEW_VALUE];
static int review_count;
/* The X70's names for the review rows (its page's value rows). */
static const char *const review_names[RX_FIELDS] = {
    "FILM SIMULATION", "DYNAMIC RANGE", "WHITE BALANCE", "WHITE BALANCE", "WB SHIFT R", "WB SHIFT B", "HIGHLIGHT TONE",
    "SHADOW TONE", "COLOR", "SHARPNESS", "NOISE REDUCTION", "GRAIN EFFECT", "ISO", "ISO", "ISO",
};
/* review_value[row] = "a > b", bounded by the row's size. */
static void review_put(int row, const char *a, const char *b)
{
    char *o = review_value[row];
    int n;
    copy_text(o, a, REVIEW_VALUE);
    n = (int)strlen(o);
    copy_text(o + n, " > ", REVIEW_VALUE - n);
    n += (int)strlen(o + n);
    copy_text(o + n, b, REVIEW_VALUE - n);
}
static void tone_review(unsigned int before, unsigned int after);
static void build_review(void)
{
    const struct rx_recipe *r;
    int field, now;
    char a[FIELD_TEXT], b[FIELD_TEXT];
    review_count = 0;
    if (!loaded_ok()) return;
    r = &rx_recipes[rx_loaded];
    if (rx_changed_mask & 1u << RX_AUTO3_MAX) {     /* the one ISO setting: ISO-R saved > now */
        unsigned int now_state = rx_isor_get();
        char ia[16], ib[16];                    /* "AUTO " + text_int's at most 8 characters */
        strcpy(review_label[review_count], "ISO");
        strcpy(ia, "AUTO "); text_int(ia + 5, r->value[RX_AUTO3_MAX]);
        if (now_state) { strcpy(ib, "AUTO "); text_int(ib + 5, (int)(now_state >> 16)); } else strcpy(ib, "OFF");
        review_put(review_count++, ia, ib);
    }
    for (field = 0; field < RX_FIELDS && review_count < REVIEW; ++field) {
        if (RX_ISO_FIELDS >> field & 1) continue;
        if (!(rx_changed_mask & 1u << field) || !rx_current_value(field, &now)) continue;
        rx_field_text(field, r->value[field], a, sizeof a);
        rx_field_text(field, now, b, sizeof b);
        if (b[0] == '?') strcpy(b, "OTHER");        /* a film or value with no recipe code (an added film) */
        copy_text(review_label[review_count], review_names[field], LABEL);
        review_put(review_count++, a, b);
    }
    if (rx_changed_mask & 1u << RX_CHROME && review_count < REVIEW) {
        strcpy(review_label[review_count], "COLOR CHROME");
        strcpy(review_value[review_count++], "CHANGED");
    }
    if (rx_changed_mask & 1u << RX_MIST && review_count < REVIEW && RX_MIST_MOD) {
        int type, grade;
        if (!rx_effect_get(FM_CUSTOM_MIST, &type, &grade)) type = grade = 0;
        strcpy(review_label[review_count], "MIST FILTER");
        review_put(review_count++, rx_mist_text(r->mist_type, r->mist_grade), rx_mist_text(type, grade));
    }
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (rx_changed_mask & 1u << RX_HALO && review_count < REVIEW && RX_HALO_MOD) {
        int strength, color;
        if (!rx_effect_get(FM_CUSTOM_HALATION, &strength, &color)) strength = color = 0;
        strcpy(review_label[review_count], "HALATION");
        review_put(review_count++, rx_halo_text(r->halo_strength, r->halo_color), rx_halo_text(strength, color));
    }
#endif
    if (rx_changed_mask & 1u << RX_TONE && RX_TONE_MOD) {
        unsigned int now_word = X70_TONE_RECIPE_OFF;
        (void)x70_tone_recipe_current(&now_word);
        tone_review(r->tone, now_word);
    }
}
/* A draft's review: FIELD saved > edited, for every value the page's edits changed. */
static void review_row(const char *label, const char *a, const char *b)
{
    if (review_count >= REVIEW) return;
    copy_text(review_label[review_count], label, LABEL);
    review_put(review_count++, a, b);
}
/* The tone effects' rows that differ (the X70's recipes_tone_rows: a split tint change with SPLIT TONING ON on both
 * sides reads CHANGED). */
static void tone_review(unsigned int before, unsigned int after)
{
    static char a[4][12], b[4][12];
    int i;
    rx_tone_texts(before, a);
    rx_tone_texts(after, b);
    if ((before ^ after) & 0x7ffc000u && !strcmp(a[3], b[3])) strcpy(b[3], "CHANGED");
    for (i = 0; i < 4; ++i)
        if (strcmp(a[i], b[i])) review_row(rx_tone_labels[i], a[i], b[i]);
}
static void build_draft_review(int recipe)
{
    const struct rx_recipe *r = &rx_recipes[recipe];
    unsigned int mask = values_changes(r, &draft);
    int field;
    char a[FIELD_TEXT], b[FIELD_TEXT];
    review_count = 0;
    for (field = 0; field < RX_FIELDS; ++field) {
        if (!(mask >> field & 1)) continue;
        if (r->present >> field & 1) rx_field_text(field, r->value[field], a, sizeof a); else strcpy(a, "-");
        if (draft.present >> field & 1) rx_field_text(field, draft.value[field], b, sizeof b); else strcpy(b, "-");
        review_row(review_names[field], a, b);
    }
    if (mask & 1u << RX_CHROME) review_row("COLOR CHROME", "SAVED", "EDITED");
    if (mask & 1u << RX_MIST)
        review_row("MIST FILTER", rx_mist_text(r->mist_type, r->mist_grade), rx_mist_text(draft.mist_type, draft.mist_grade));
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (mask & 1u << RX_HALO)
        review_row("HALATION", rx_halo_text(r->halo_strength, r->halo_color), rx_halo_text(draft.halo_strength, draft.halo_color));
#endif
    if (mask & 1u << RX_TONE) tone_review(r->tone, draft.tone);
}
static int question(int kind, int recipe, int from)
{
    const struct rx_recipe *r = recipe >= 0 ? &rx_recipes[recipe] : 0;
    const char *text = "";
    ask = kind;
    copy_text(ask_name, r ? r->name : "", RX_NAME);
    ask_recipe = recipe;
    ask_from = from;
    review_count = 0;
    switch (kind) {
    case Q_LOAD:
        strcpy(ask_title, rx_recipes[rx_loaded].credited ? "SAVE TO MY RECIPES?" : "SAVE CHANGES?");
        copy_text(ask_name, rx_recipes[rx_loaded].name, RX_NAME);
        build_review();
        return XPP_MENU_DYN_OPEN(P_ASK);
    case Q_TRY: strcpy(ask_title, "TRYING - "); copy_text(ask_title + 9, r->name, RX_NAME); return XPP_MENU_DYN_OPEN(P_ASK);
    case Q_SAVE: text = r->credited ? "SAVE TO MY RECIPES?" : "SAVE CHANGES?"; break;
    case Q_UPDATE: text = "UPDATE RECIPE?"; break;
    case Q_REVERT: text = "REVERT CHANGES?"; break;
    case Q_DELETE:
#ifdef XPP_RECIPES_FILES
        text = FM_TextEntry_menuPresenting() ? "ERASE?" : "DELETE RECIPE?";
#else
        text = "DELETE RECIPE?";
#endif
        break;
    case Q_ERASE_HIDDEN: text = "ERASE HIDDEN?"; break;
    case Q_HIDE: text = "HIDE PRESET RECIPE?"; break;
    case Q_REPLACE_DEST: text = "REPLACE?"; break;
    case Q_REPIN: case Q_PIN:                   /* REPLACE C2? over another recipe, PIN TO C2? on a free slot or this recipe's */
        strcpy(ask_title, kind == Q_PIN ? "PIN TO C1?" : "REPLACE C1?");
        ask_title[strlen(ask_title) - 2] = (char)('1' + ask_slot);
        return XPP_MENU_DYN_OPEN(P_ASK);
    case Q_UNPIN: text = "UNPIN RECIPE?"; break;
    case Q_DRAFT: text = "SAVE CHANGES?"; break;    /* the X70's 11a, an original too (it then saves a copy) */
    case Q_LEAVE:                               /* leaving a page with unsaved edits: the X70's Save Changes question */
        strcpy(ask_title, r->credited ? "SAVE TO MY RECIPES?" : "SAVE CHANGES?");
        build_draft_review(recipe);
        return XPP_MENU_DYN_OPEN(P_ASK);
    }
    strcpy(ask_title, text);
    return XPP_MENU_DYN_OPEN(P_ASK);
}
static const char *ask_button(int which)
{
    switch (ask) {
    case Q_LOAD: return which ? "DISCARD" : "SAVE";
    case Q_TRY: return which ? "UNDO" : "KEEP";
    case Q_SAVE: return which ? "CANCEL" : "SAVE";
    case Q_UPDATE: return which ? "CANCEL" : "UPDATE";
    case Q_REVERT: return which ? "CANCEL" : "REVERT";
    case Q_DELETE:
#ifdef XPP_RECIPES_FILES
        return which ? "CANCEL" : FM_TextEntry_menuPresenting() ? "ERASE" : "DELETE";
#else
        return which ? "CANCEL" : "DELETE";
#endif
    case Q_ERASE_HIDDEN: return which ? "CANCEL" : "ERASE";
    case Q_HIDE: return which ? "CANCEL" : "HIDE";
    case Q_PIN: return which ? "CANCEL" : "PIN";
    case Q_REPIN: case Q_REPLACE_DEST: return which ? "CANCEL" : "REPLACE";
    case Q_UNPIN: return which ? "CANCEL" : "UNPIN";
    case Q_DRAFT: return which ? "CANCEL" : "SAVE";
    case Q_LEAVE: return which ? "DISCARD" : "SAVE";
    }
    return " ";
}
/* SAVE CURRENT SETTINGS / UPDATE: the current settings into the recipe; an original saves a copy into MY RECIPES
 * (the X70's rule: credited, no based_on). The copy, or the updated recipe, is then the loaded one. */
static int save_current(int recipe, int page, int row)
{
    struct rx_recipe values = rx_recipes[recipe];
    int copy = values.credited;
#ifdef XPP_RECIPES_FILES
    copy |= values.protected_file;
#endif
    rx_capture(&values);
    if (rx_request_save(recipe, copy ? RX_SAVE_COPY : RX_SAVE_UPDATE, &values) < 0) {
        status(page, row, refusal());
        return 0;
    }
    queued(page, row, "SAVES ON EXIT");
    /* The X70 refreshes every C number pinned to the file (an original's save is a copy: its pins stay). */
#ifndef XPP_RECIPES_FILES
    if (!copy) {
        unsigned int pins = rx_pins_of(rx_recipes[recipe].file);
        int slot;
        for (slot = 0; slot < 7; ++slot) if (pins >> slot & 1) rx_save_slot(slot);
    }
#endif
    return 1;
}
/* SAVE CHANGES: the page's draft into the recipe's file (an original: a copy into MY RECIPES), its name, metadata and
 * other processor layers kept (catalog.c). The X70: saving the loaded recipe's edit also applies the edited fields to
 * the current settings (other changes stay, with their `*`), and the recipe's pinned C slots get the saved values. */
static int save_draft(int recipe, int page, int row)
{
    const struct rx_recipe *saved = &rx_recipes[recipe];
#ifndef XPP_RECIPES_FILES
    unsigned int mask = values_changes(saved, &draft);
#endif
    int loaded = recipe == rx_loaded, copy = saved->credited;
#ifdef XPP_RECIPES_FILES
    copy |= saved->protected_file;
#else
    int slot;
    unsigned int pins = saved->credited ? 0 : rx_pins_of(saved->file);
#endif
    if (card_busy() || rx_request_save(recipe, copy ? RX_SAVE_COPY : RX_SAVE_UPDATE, &draft) < 0) {
        status(page, row, card_busy() ? "BUSY" : refusal());
        return 0;
    }
    save_lands = loaded;                        /* an original's copy is loaded when the original was */
    draft_saved = 1;
    pending = draft;
    pending_of = recipe;
    queued(page, row, "SAVES ON EXIT");
#ifndef XPP_RECIPES_FILES
    if (loaded) {
        struct rx_recipe edited = draft;
        if (mask & 1u << RX_WB) mask |= 1u << RX_KELVIN | 1u << RX_RED | 1u << RX_BLUE;   /* a WB's shift follows it */
        edited.present &= mask;
        if (!(mask & 1u << RX_CHROME)) edited.chrome_effect = edited.chrome_blue = -1;
        if (!(mask & 1u << RX_MIST)) edited.mist_grade = RX_MIST_UNNAMED;
        if (!(mask & 1u << RX_HALO)) edited.halo_strength = RX_HALO_UNNAMED;
        if (!(mask & 1u << RX_TONE)) edited.tone = RX_TONE_UNNAMED;
        (void)rx_apply(&edited);
        if (mask & RX_ISO_FIELDS) rx_isor_apply(&draft);
        loaded_changed();
        publish();
    }
    for (slot = 0; slot < 7; ++slot) if (pins >> slot & 1) (void)rx_write_slot(&draft, slot);
#endif
    rx_actions_done[13]++;
    return 1;
}
/* PIN TO: the recipe into C(slot + 1) and the pin map. */
static int pin_now(int recipe, int slot)
{
    char text[16];
    if (card_busy()) { status(P_RECIPE, R_PIN, "BUSY"); return XPP_MENU_DYN_UP; }
#ifdef XPP_RECIPES_FILES
    if (!rx_pins_ready()) { status(P_RECIPE, R_PIN, "FILE ERROR"); return XPP_MENU_DYN_UP; }
    if (rx_write_slot(&rx_recipes[recipe], slot) < 0 || rx_pin_set(slot, rx_recipes[recipe].file) < 0) {
        status(P_RECIPE, R_PIN, "SAVE FAILED");
        return XPP_MENU_DYN_UP;
    }
#else
    (void)rx_write_slot(&rx_recipes[recipe], slot);
    (void)rx_pin_set(slot, rx_recipes[recipe].file);
#endif
    strcpy(text, "PINNED TO C");
    text[11] = (char)('1' + slot);
    text[12] = 0;
    status(P_RECIPE, R_PIN, text);
    rx_actions_done[4]++;
    recipe_changed();                           /* UNPIN appears */
    return XPP_MENU_DYN_UP;
}
static int answer(int button)
{
    int recipe = ask_recipe, kind = ask;
    ask = Q_NONE;
    rx_actions_done[8 + (kind & 7)]++;
    if (kind == Q_LEAVE) {                      /* SAVE or DISCARD, then the page is left (one LEFT on it) */
        if (button) draft_drop();
        else if (!save_draft(recipe, P_RECIPE, R_DRAFT)) { recipe_changed(); return XPP_MENU_DYN_UP; }   /* BUSY: stay */
        recipe_changed();
        (void)xpp_menu_post_key(4);
        return XPP_MENU_DYN_UP;
    }
    if (button == 1 && kind != Q_LOAD && kind != Q_TRY) return XPP_MENU_DYN_UP;   /* CANCEL */
    switch (kind) {
    case Q_DRAFT:
        (void)save_draft(recipe, P_RECIPE, R_DRAFT);
        recipe_changed();                       /* the `*` and SAVE CHANGES go */
        break;
    case Q_LOAD:
        if (!button) {                          /* Save, then load the chosen recipe */
            if (save_current(rx_loaded, P_GROUP, -1)) strcpy(pending_load, rx_recipes[recipe].file);
        }
        if (!load(recipe)) break;
        return CLOSE_MENU;                      /* loaded: the menu closes, as after OK */
    case Q_TRY:                                 /* the X70 answers in live view: the menu closes */
        if (button) { rx_snapshot_restore(&try_snapshot); loaded_changed(); publish(); }   /* UNDO */
#ifdef XPP_RECIPES_FILES
        else rx_commit_preview(page_values(recipe));
#endif
        rx_trying = -1;
        return CLOSE_MENU;
    case Q_SAVE: case Q_UPDATE:
        (void)save_current(recipe, P_RECIPE, R_SAVE);
        break;
    case Q_REVERT:
        (void)load(recipe);
        recipe_changed();                       /* UPDATE and REVERT go with the `*` */
        break;
    case Q_DELETE:
        if (rx_request_delete(recipe) < 0) status(P_RECIPE, R_DELETE, rx_save_pending ? WAITING : "NO CARD");
        else queued(P_RECIPE, R_DELETE, "DELETES ON EXIT");
        break;
    case Q_HIDE:
#ifdef XPP_RECIPES_FILES
        if (rx_pins_of(rx_recipes[recipe].file) && !rx_unpin(rx_recipes[recipe].file)) break;
#endif
        if (rx_mark(recipe, 1, 1) >= 0) status(P_RECIPE, R_DELETE, "HIDDEN");
        break;
#ifdef XPP_RECIPES_FILES
    case Q_ERASE_HIDDEN:
        erase_hidden_pending = rx_request_delete(first_erasable_hidden()) >= 0;
        break;
    case Q_REPLACE_DEST:
        if (destination == DEST_NEW) (void)start_new_name(ask_slot);
        else if (destination == DEST_COPY) (void)save_copy_to(page_recipe, ask_slot);
        else return pin_now(page_recipe, ask_slot);
        break;
#endif
    case Q_PIN: case Q_REPIN:
        return pin_now(recipe, ask_slot);       /* back to PIN TO, the slot showing the recipe */
    case Q_UNPIN:                               /* the slots keep the recipe (camera-resident, as on the X70) */
        if (rx_unpin(rx_recipes[recipe].file)) status(P_RECIPE, R_PIN, "UNPINNED");
        recipe_changed();                       /* UNPIN goes */
        break;
    }
    return XPP_MENU_DYN_UP;
}

/* ---- P_LIST: RECIPES ---- */

enum { L_NEW, L_PASTE, L_RECEIVE, L_SHOWHIDE, L_CURRENT, L_SETTINGS, L_FAVORITES, L_AUTHOR, L_UNSELECT, L_AUTO_UPDATE, L_BY_NAME, L_BY_FILM, L_BY_AUTHOR,
       L_COLOR, L_MONO, L_CUSTOM_FILM, L_HIDDEN, L_ERASE_HIDDEN, L_MINE,
       L_HEADING_CURRENT, L_HEADING_FAVORITES, L_HEADING_LIBRARY, L_C1, L_C7 = L_C1 + 6 };
static char count_text[VIEWS][GROUPS][8], group_labels[VIEWS][GROUPS][LABEL];
#ifdef XPP_RECIPES_FILES
static const unsigned char focal_root_rows[] = {
    L_HEADING_CURRENT, L_CURRENT, L_NEW, L_AUTO_UPDATE, L_UNSELECT,
    L_HEADING_FAVORITES, L_C1, L_C1 + 1, L_C1 + 2, L_C1 + 3, L_C1 + 4, L_C1 + 5, L_C7,
    L_HEADING_LIBRARY, L_MINE, L_BY_NAME, L_BY_FILM, L_BY_AUTHOR, L_COLOR, L_MONO,
    L_CUSTOM_FILM, L_HIDDEN, L_ERASE_HIDDEN, L_SETTINGS, L_AUTHOR,
};
static int focal_root;
static const char *pin_label(unsigned int row);
#endif

/* The receive row reads IMPORT RECIPE and opens P_IMPORT when QR is linked. */
static int import_with_qr(void)
{
    return recipes_receive_available() && FM_RecipeImport_qrAvailable && FM_RecipeImport_qrAvailable();
}
static int list_special(void)          /* rows before the first group */
{
    return (clipboard_valid ? TOP : TOP - 1) + (recipes_receive_available() ? 1 : 0);
}
static int list_top(void)
{
#ifdef XPP_RECIPES_FILES
    return list_special() + 14;
#else
    return list_special();
#endif
}
#ifdef XPP_RECIPES_FILES
static int focal_root_item(unsigned int row)
{
    /* The list Focal's keyboard presents: RECEIVE BY SOUND follows NEW. */
    const unsigned int count = sizeof focal_root_rows;
    const unsigned int after = 3;               /* heading, current, new */
    if (!recipes_receive_available()) return row < count ? focal_root_rows[row] : -1;
    if (row < after) return focal_root_rows[row];
    if (row == after) return L_RECEIVE;
    return row - 1u < count ? focal_root_rows[row - 1u] : -1;
}
#endif
static int list_item(unsigned int row)          /* L_* or 100 + group */
{
#ifdef XPP_RECIPES_FILES
    static const unsigned char management[] = {
        L_CURRENT, L_AUTO_UPDATE, L_UNSELECT, L_FAVORITES,
        L_BY_NAME, L_BY_FILM, L_BY_AUTHOR, L_COLOR, L_MONO, L_CUSTOM_FILM, L_HIDDEN, L_ERASE_HIDDEN,
        L_SETTINGS, L_AUTHOR,
    };
    if (focal_root) return focal_root_item(row);
    if (row < sizeof management) return management[row];
    row -= sizeof management;
#endif
    if (row == 0) return L_NEW;
    if (clipboard_valid && row == 1) return L_PASTE;
    if (recipes_receive_available() && row == (unsigned int)(clipboard_valid ? 2 : 1)) return L_RECEIVE;
    if (row == (unsigned int)list_special() - 1u) return L_SHOWHIDE;
    return 100 + (int)row - list_special();
}
static unsigned int list_count(void)
{
    view = 0;
    open_group = -1;
    moving = -1;
    if (rx_state == RX_READY) build_groups();
    else { rx_group_counts[0] = 1; groups[0][0].kind = G_MINE; groups[0][0].count = 0; }
#ifdef XPP_RECIPES_FILES
    focal_root = FM_TextEntry_menuPresenting();
    if (focal_root) return sizeof focal_root_rows + (recipes_receive_available() ? 1u : 0u);
#endif
    return (unsigned int)(list_top() + rx_group_counts[0]);
}
static const char *group_label(int v, int g)
{
    group_name(groups[v][g].kind, group_labels[v][g], LABEL);
    return group_labels[v][g];
}
static const char *group_value(int v, int g)
{
    if (rx_state == RX_LOADING) return "LOADING";
    if (rx_state == RX_NO_CARD) return "NO CARD";
    if (!rx_count && groups[v][g].kind == G_MINE) {
        if (rx_source == RX_SOURCE_NO_BUNDLE) return "NO RECIPES";
        if (rx_source == RX_SOURCE_BAD_BUNDLE) return "FILE ERROR";
        if (rx_source == RX_SOURCE_READ_FAILED) return "READ FAILED";
    }
    text_int(count_text[v][g], groups[v][g].count);
    return count_text[v][g];
}
static const char *list_label(unsigned int row)
{
    int item = list_item(row);
#ifdef XPP_RECIPES_FILES
    if (item >= L_C1 && item <= L_C7) return pin_label((unsigned int)(item - L_C1));
#endif
    switch (item) {
    case L_NEW:
#ifdef XPP_RECIPES_FILES
        return "SAVE CURRENT AS NEW";
    case L_CURRENT: return "CURRENT";
    case L_SETTINGS: return "SETTING CONTROL";
    case L_FAVORITES: return "FAVORITES";
    case L_AUTHOR: return "ENTER AUTHOR INFO";
    case L_UNSELECT: return "UNSELECT";
    case L_AUTO_UPDATE: return "AUTO-UPDATE CURRENT";
    case L_BY_NAME: return "BY NAME";
    case L_BY_FILM: return "BY FILM SIMULATION";
    case L_BY_AUTHOR: return "BY AUTHOR";
    case L_COLOR: return "ANY COLOR";
    case L_MONO: return "ANY MONOCHROME";
    case L_CUSTOM_FILM: return "USES CUSTOM FILM";
    case L_HIDDEN: return "HIDDEN";
    case L_ERASE_HIDDEN: return "ERASE HIDDEN";
    case L_HEADING_CURRENT: return "CURRENT";
    case L_HEADING_FAVORITES: return "FAVORITES";
    case L_HEADING_LIBRARY: return "LIBRARY";
    case L_MINE: return "MY RECIPES";
#else
        return "NEW RECIPE";
#endif
    case L_PASTE: return "PASTE";
#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
    case L_RECEIVE: return import_with_qr() ? "IMPORT RECIPE" : "RECEIVE BY SOUND";
#endif
    case L_SHOWHIDE: return "SHOW/HIDE RECIPES";
    }
    return item >= 100 ? group_label(0, item - 100) : "";
}
static const char *list_value(unsigned int row)
{
    int item = list_item(row);
    if (item >= 100) return group_value(0, item - 100);
#ifdef XPP_RECIPES_FILES
    if (item == L_CURRENT) return loaded_ok() ? rx_recipes[rx_loaded].name : "NONE";
    if (item == L_AUTO_UPDATE) return rx_auto_update() ? "ON" : "OFF";
    if (item == L_MINE) return group_value(0, 0);
    if (item >= L_C1 && item <= L_C7) {
        int recipe = rx_find(rx_pin_file(item - L_C1));
        return recipe >= 0 ? rx_recipes[recipe].name : "CREATE NEW";
    }
#endif
    return status_of(P_LIST, item) ? status_of(P_LIST, item) : "";
}
#ifdef XPP_RECIPES_FILES
static int list_heading(unsigned int row)
{
    int item = list_item(row);
    return item >= L_HEADING_CURRENT && item <= L_HEADING_LIBRARY;
}
#endif

static int list_grey(unsigned int row)
{
    int item = list_item(row);
    if (item == L_CURRENT || item == L_UNSELECT) return !loaded_ok();
#ifdef XPP_RECIPES_FILES
    if (list_heading(row)) return 1;
    if (item >= L_C1 && item <= L_C7) return rx_state != RX_READY;
    if (item == L_AUTO_UPDATE) return !rx_pins_ready();
    if (item == L_ERASE_HIDDEN) return first_erasable_hidden() < 0;
    if (item >= L_BY_NAME && item <= L_HIDDEN) return rx_state != RX_READY;
#endif
    if (item == L_SHOWHIDE) return rx_state != RX_READY;
    if (item == L_NEW || item == L_PASTE) return rx_state != RX_READY;
    return 0;
}
static unsigned int list_icon(unsigned int row)
{
    int item = list_item(row);
    return item >= 100 ? group_icon(0, item - 100) : 0;
}
static const char *list_title(void)
{
#ifdef XPP_RECIPES_FILES
    return "EDIT/SAVE CUSTOM SETTING";
#else
    return "RECIPES";
#endif
}
static unsigned int list_initial(void)
{
#ifdef XPP_RECIPES_FILES
    if (focal_root) return loaded_ok() ? 1 : 2;
#endif
    int g = loaded_ok() && rx_state == RX_READY ? film_group_of(rx_loaded) : -1;
    return g >= 0 ? (unsigned int)(list_top() + g) : 0;
}
static int open_group_page(int v, int g)
{
    int k;
    if (rx_state != RX_READY || g < 0 || g >= rx_group_counts[v] || !groups[v][g].count) return XPP_MENU_DYN_CONSUME;
    view = v;
#ifdef XPP_RECIPES_FILES
    shortcut = 0;
#endif
    open_group = g;
    open_count = groups[v][g].count;
    for (k = 0; k < open_count; ++k) open_members[k] = groups[v][g].members[k];
    if (v) strcpy(open_title, "SHOW/HIDE RECIPES");
    else group_name(groups[v][g].kind, open_title, LABEL);
    moving = -1;
    return XPP_MENU_DYN_OPEN(P_GROUP);
}
#ifdef XPP_RECIPES_FILES
static int management_view;

static int matches_library(const struct rx_recipe *recipe, int mode, const char *author)
{
    if (mode == L_HIDDEN) return recipe->hidden;
    if (recipe->hidden) return 0;
    int film = recipe->present & 1u << RX_FILM ? recipe->value[RX_FILM] : 0;
    int monochrome = (film >= 6 && film <= 9) || (film >= 12 && film <= 15);
    switch (mode) {
    case L_BY_AUTHOR: return recipe->author[0] && !strcmp(recipe->author, author);
    case L_MONO: return monochrome;
    case L_COLOR: return film != 0 && !monochrome;
    case L_CUSTOM_FILM: return card_film_code(film);
    default: return 1;
    }
}

static int open_filtered_library(int mode, const char *title, const char *author)
{
    open_count = 0;
    for (int i = 0; i < rx_count; ++i) {
        if (!matches_library(&rx_recipes[i], mode, author)) continue;
        int j = open_count;
        while (j > 0 && strcmp(rx_recipes[open_members[j - 1]].name, rx_recipes[i].name) > 0) {
            open_members[j] = open_members[j - 1];
            --j;
        }
        open_members[j] = (unsigned char)i;
        ++open_count;
    }
    view = 0;
    open_group = moving = -1;
    shortcut = 0;
    copy_text(open_title, title, sizeof open_title);
    return open_count ? XPP_MENU_DYN_OPEN(P_GROUP) : XPP_MENU_DYN_CONSUME;
}

static int valid_recipe_name(const char *text)
{
    if (card_busy()) return 0;
    for (; *text; ++text) if (*text != ' ') return 1;
    return 0;
}

static void save_current_named(const char *text)
{
    struct rx_recipe values;
    if (!text) return;
    memset(&values, 0, sizeof values);
    rx_capture(&values);
    copy_text(values.name, text, sizeof values.name);
    if (rx_request_save(-1, RX_SAVE_NEW, &values) < 0)
        status(P_LIST, L_NEW, refusal());
    else {
        save_pin = keyboard_pin;
        save_lands = 1;
        queued(P_LIST, L_NEW, "SAVES ON EXIT");
    }
    xpp_menu_dynamic_refresh();
}

static int start_new_name(int slot)
{
    char name[RX_NAME + 1];
    new_name(name);
    keyboard_pin = slot;
    return FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = "NEW CUSTOM SETTING",
        .initial = name,
        .maximum = RX_NAME - 1,
        .validate = valid_recipe_name,
        .done = save_current_named,
    });
}
#endif

static int list_activate(unsigned int row, unsigned int key)
{
    struct rx_recipe values;
    int item = list_item(row);
    (void)key;
    rx_actions_done[1]++;
    if (item >= 100) return open_group_page(0, item - 100);
#ifdef XPP_RECIPES_FILES
    if (list_heading(row)) return XPP_MENU_DYN_CONSUME;
    if (item >= L_C1 && item <= L_C7) {
        int slot = item - L_C1;
        int recipe = rx_find(rx_pin_file(slot));
        if (recipe < 0) {
            (void)start_new_name(slot);
            return XPP_MENU_DYN_CONSUME;
        }
        page_recipe = recipe;
        return XPP_MENU_DYN_OPEN(P_RECIPE);
    }
    if (item == L_MINE) return open_group_page(0, 0);
    if (item == L_SETTINGS) return XPP_MENU_DYN_OPEN(P_CONTROL);
    if (item == L_AUTHOR) return XPP_MENU_DYN_OPEN(P_AUTHOR);
    if (item == L_ERASE_HIDDEN) return question(Q_ERASE_HIDDEN, -1, P_LIST);
    if (item == L_AUTO_UPDATE) {
        (void)rx_set_auto_update(!rx_auto_update());
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_CONSUME;
    }
    if (item == L_BY_FILM || item == L_BY_AUTHOR) {
        management_view = item;
        return XPP_MENU_DYN_OPEN(P_MANAGE);
    }
    if (item == L_BY_NAME || item == L_COLOR || item == L_MONO ||
        item == L_CUSTOM_FILM || item == L_HIDDEN)
        return open_filtered_library(item, list_label(row), 0);
    if (item == L_UNSELECT) {
        rx_loaded = rx_active = rx_trying = -1;
#ifdef XPP_RECIPES_EDITOR
        rx_active_look_clear();
#endif
        loaded_changed();
        (void)xpp_menu_relabel(&recipes_list);
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_CONSUME;
    }
    if (item == L_FAVORITES) return XPP_MENU_DYN_OPEN(P_FAVORITES);
    if (item == L_CURRENT && loaded_ok()) {
        page_recipe = rx_loaded;
        return XPP_MENU_DYN_OPEN(P_RECIPE);
    }
#endif
    if (item == L_RECEIVE) {                    /* the acoustic receiver's Focal page */
        if (import_with_qr()) return XPP_MENU_DYN_OPEN(P_IMPORT);
        if (FM_ReceiveBySound_open && FM_ReceiveBySound_open()) return XPP_MENU_DYN_CONSUME;
        return XPP_MENU_DYN_CONSUME;
    }
    if (rx_state != RX_READY) return XPP_MENU_DYN_CONSUME;
    switch (item) {
    case L_SHOWHIDE:
#ifdef XPP_RECIPES_FILES
        management_view = L_SHOWHIDE;
#endif
        view = 1;
        return XPP_MENU_DYN_OPEN(P_MANAGE);
    case L_NEW:                                 /* the current look as a new recipe; the X70 asks its name */
    case L_PASTE:
#ifdef XPP_RECIPES_FILES
        if (item == L_NEW && FM_TextEntry_menuPresenting()) {
            destination = DEST_NEW;
            return XPP_MENU_DYN_OPEN(P_PIN);
        }
#endif
        if (item == L_PASTE) values = clipboard;
        else { memset(&values, 0, sizeof values); rx_capture(&values); }
        values.credited = 0;
        new_name(values.name);
        if (rx_request_save(-1, RX_SAVE_NEW, &values) < 0) status(P_LIST, item, refusal());
        else queued(P_LIST, item, "SAVES ON EXIT");
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_CONSUME;
    }
    return XPP_MENU_DYN_CONSUME;
}
static const struct xpp_menu_dynamic list_page = {
#ifdef XPP_RECIPES_FILES
    /* 14 management rows, and RECEIVE BY SOUND when the build has it. */
    .capacity = TOP + GROUPS + 15, .heading = list_heading,
#else
    .capacity = TOP + GROUPS,
#endif
    .count = list_count, .label = list_label, .value = list_value, .grey = list_grey,
    .title = list_title, .initial = list_initial, .activate = list_activate, .icon = list_icon,
};

#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
static int receive_save_queued;
void FM_ReceiveBySound_saved(void) __attribute__((weak));

/* The received recipe becomes the selected entry when its save completes. */
void rx_receive_queued(void)
{
    receive_save_queued = 1;
    save_lands = 1;
    xpp_menu_dynamic_refresh();
}
#endif

/* ---- P_MANAGE: SHOW/HIDE RECIPES (every recipe, by group, no FAVORITES) ---- */

/* The film and author browsers share the group's list presentation. */
#ifdef XPP_RECIPES_FILES
static unsigned char author_members[GROUPS + 1];
static unsigned int author_group_count;

static unsigned int build_author_groups(void)
{
    author_group_count = 0;
    for (int i = 0; i < rx_count; ++i) {
        if (author_group_count == sizeof author_members) break;
        if (rx_recipes[i].hidden || !rx_recipes[i].author[0]) continue;
        int j = (int)author_group_count;
        while (j > 0 && strcmp(rx_recipes[author_members[j - 1]].author, rx_recipes[i].author) > 0)
            --j;
        if (j > 0 && !strcmp(rx_recipes[author_members[j - 1]].author, rx_recipes[i].author)) continue;
        memmove(&author_members[j + 1], &author_members[j], author_group_count - (unsigned int)j);
        author_members[j] = (unsigned char)i;
        ++author_group_count;
    }
    return author_group_count;
}

static unsigned int manage_count(void)
{
    if (management_view == L_BY_AUTHOR) return build_author_groups();
    if (management_view == L_BY_FILM) return (unsigned int)rx_group_counts[0] - 1;
    return (unsigned int)rx_group_counts[1] + 1;
}

static const char *manage_label(unsigned int row)
{
    if (management_view == L_BY_AUTHOR) return rx_recipes[author_members[row]].author;
    if (management_view == L_BY_FILM) return group_label(0, (int)row + 1);
    return row ? group_label(1, (int)row - 1) : "DONE";
}

static const char *manage_value(unsigned int row)
{
    if (management_view == L_BY_AUTHOR) return "";
    if (management_view == L_BY_FILM) return group_value(0, (int)row + 1);
    return row ? group_value(1, (int)row - 1) : "";
}

static unsigned int manage_icon(unsigned int row)
{
    if (management_view == L_BY_AUTHOR) return 0;
    if (management_view == L_BY_FILM) return group_icon(0, (int)row + 1);
    return row ? group_icon(1, (int)row - 1) : 0;
}

static const char *manage_title(void)
{
    if (management_view == L_BY_AUTHOR) return "BY AUTHOR";
    if (management_view == L_BY_FILM) return "BY FILM SIMULATION";
    return "SHOW/HIDE RECIPES";
}
#else
static unsigned int manage_count(void) { view = 1; open_group = -1; return (unsigned int)rx_group_counts[1] + 1; }
static const char *manage_label(unsigned int row) { return row ? group_label(1, (int)row - 1) : "DONE"; }
static const char *manage_value(unsigned int row) { return row ? group_value(1, (int)row - 1) : ""; }
static unsigned int manage_icon(unsigned int row) { return row ? group_icon(1, (int)row - 1) : 0; }
static const char *manage_title(void) { return "SHOW/HIDE RECIPES"; }
#endif

static int manage_activate(unsigned int row, unsigned int key)
{
#ifdef XPP_RECIPES_FILES
    if (management_view == L_BY_AUTHOR) {
        const char *author = manage_label(row);
        return open_filtered_library(L_BY_AUTHOR, author, author);
    }
    if (management_view == L_BY_FILM) return open_group_page(0, (int)row + 1);
#endif
    if (!row) return key == 1 ? XPP_MENU_DYN_UP : XPP_MENU_DYN_CONSUME;
    return open_group_page(1, (int)row - 1);
}
static const struct xpp_menu_dynamic manage_page = {
    .capacity = GROUPS + 1,
    .count = manage_count, .label = manage_label, .value = manage_value,
    .title = manage_title, .activate = manage_activate, .icon = manage_icon,
};

/* ---- P_GROUP: a group's recipes ---- */

static char member_labels[RX_MAX][RX_NAME + 3];      /* the whole name (63) and " *" */
static char member_values[RX_MAX][24];               /* FAV and the pins */
static int member(unsigned int row) { return (int)row < open_count ? open_members[row] : -1; }
static unsigned int group_count(void)
{
#ifdef XPP_RECIPES_FILES
    if (shortcut && !open_count) return 1;
#endif
    return (unsigned int)open_count;
}
/* The recipe's name, then " *" on the loaded recipe once a setting it sets changed (the X70's catalog_label). */
static const char *group_row_label(unsigned int row)
{
    int recipe = member(row), n;
    char *out = member_labels[row < RX_MAX ? row : 0];
#ifdef XPP_RECIPES_FILES
    if (shortcut && recipe < 0) return rx_state == RX_LOADING ? "LOADING" : "NO RECIPES ON CARD";
#endif
    if (recipe < 0) return " ";
    copy_text(out, rx_recipes[recipe].name, RX_NAME);
    n = (int)strlen(out);
    if (edited(recipe)) { out[n++] = ' '; out[n++] = '*'; out[n] = 0; }
    return out;
}
/* SHOW/HIDE: HIDE or SHOW (the X70's), MOVE on the carried row, FAVORITES' mark (the X70 draws its star glyph). */
static const char *group_row_value(unsigned int row)
{
    int recipe = member(row);
    if (recipe < 0) return "";
    if (view) return rx_recipes[recipe].hidden ? "HIDE" : "SHOW";
    if (moving >= 0 && (int)row == moving) return "MOVE";
    /* The X70: the favorite's star, then the pin badges. */
    {
        char *out = member_values[row < RX_MAX ? row : 0];
        int n = 0;
        if (rx_recipes[recipe].favorite) { strcpy(out, "FAV"); n = 3; }
        if (n) out[n++] = ' ';
        pin_badges(recipe, out + n, 22 - n);
        if (n && !out[n]) out[n - 1] = 0;
        return out;
    }
}
static unsigned int group_row_icon(unsigned int row) { return recipe_icon(member(row)); }
static const char *group_title(void) { return moving >= 0 ? "MOVE RECIPE" : open_title; }
static unsigned int group_initial(void)
{
    int k;
    for (k = 0; k < open_count; ++k) if (open_members[k] == rx_loaded) return (unsigned int)k;
    return 0;
}
/* MOVE: UP and DOWN carry the recipe one row (stock moves the cursor with it), stopping at the group's ends; OK
 * places it (the X70's order: FAVORITES' own, else the shared ranking), BACK or LEFT puts it back. */
static int move_key(unsigned int row, unsigned int key)
{
    int k;
    if (key == 2 || key == 3) {
        int to = (int)row + (key == 2 ? -1 : 1);
        unsigned char t;
        if ((int)row != moving || to < 0 || to >= open_count) return XPP_MENU_DYN_CONSUME;
        t = open_members[row]; open_members[row] = open_members[to]; open_members[to] = t;
        moving = to;
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_STOCK;              /* the cursor follows */
    }
    if (key == 1 || key == 5) {
        int order[RX_MAX];
        if (key == 5) return XPP_MENU_DYN_CONSUME;
        for (k = 0; k < open_count; ++k) order[k] = open_members[k];
        rx_reorder(order, open_count, groups[0][open_group].kind == G_FAVORITES);
        moving = -1;
        rx_actions_done[6]++;
    } else {                                    /* BACK, LEFT: cancel */
        for (k = 0; k < open_count; ++k) open_members[k] = move_saved[k];
        moving = -1;
    }
    xpp_menu_dynamic_refresh();
    return XPP_MENU_DYN_CONSUME;
}
static int group_activate(unsigned int row, unsigned int key)
{
    int recipe = member(row);
    if (moving >= 0) return move_key(row, key);
    if (key != 1 && key != 5) return XPP_MENU_DYN_STOCK;
    if (recipe < 0) return XPP_MENU_DYN_CONSUME;
    rx_actions_done[2]++;
#ifdef XPP_RECIPES_FILES
    if (shortcut) return load(recipe) ? CLOSE_MENU : XPP_MENU_DYN_CONSUME;
    if (!view) {
        page_recipe = recipe;
        return XPP_MENU_DYN_OPEN(P_RECIPE);
    }
#endif
    if (view) {                                 /* SHOW/HIDE: OK toggles, RIGHT opens nothing */
        if (key == 1) (void)rx_mark(recipe, 1, !rx_recipes[recipe].hidden);
#ifdef XPP_RECIPES_PRESERVE_LITE
        (void)x70_menu_refresh_choices(&recipes_list);
#endif
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_CONSUME;
    }
    if (key == 5) { page_recipe = recipe; return XPP_MENU_DYN_OPEN(P_RECIPE); }
    if (edited(rx_loaded) && recipe != rx_loaded) return question(Q_LOAD, recipe, P_GROUP);
    if (!load(recipe)) return XPP_MENU_DYN_CONSUME;   /* a card request in flight: nothing changes */
    return CLOSE_MENU;                          /* the X70 loads and closes the menu */
}
static const struct xpp_menu_dynamic group_page = {
    .capacity = RX_MAX, .keys = 1u << 2 | 1u << 3 | 1u << 4 | 1u << 9,
    .count = group_count, .label = group_row_label, .value = group_row_value,
    .title = group_title, .initial = group_initial, .activate = group_activate, .icon = group_row_icon,
};

/* ---- P_RECIPE: a recipe's page (the X70's actions page, page.c) ---- */

static int value_open(int field);

enum { VALUES = RX_FIELDS + 8 };    /* + COLOR CHROME, FX BLUE, MIST FILTER, the four tone rows, 1 spare */
/* The recipe page's rows change (UNPIN after a pin, UPDATE/REVERT): it is built again once it is the open table. */
static int recipe_dirty, rebuilding;
#ifdef XPP_RECIPES_FILES
static int comparing;
static unsigned int compare_mask;
#endif
static unsigned char recipe_rows[R_ACTIONS + VALUES];   /* row -> action, or 64 + value line */
static int recipe_row_count;
#ifdef XPP_RECIPES_FILES
static const unsigned char focal_recipe_actions[] = {
    R_TRY, R_PIN, R_HIDE, R_EDIT_CHECK, R_DRAFT, R_RESET, R_COMPARE, R_COPY, R_PROTECT, R_DELETE, R_RENAME,
};
#endif
#ifdef XPP_RECIPES_FILES
static char author_heading[RX_NAME + sizeof "by "];
#endif
static void rebuild_recipe(void)
{
    if (!recipe_dirty) return;
    rebuilding = 1;
#ifdef XPP_RECIPES_FILES
    if (xpp_menu_dynamic_open(0) == P_EDITOR) xpp_menu_dynamic_rebuild(P_EDITOR);
#endif
    if (xpp_menu_dynamic_rebuild(P_RECIPE)) recipe_dirty = 0;
    xpp_menu_dynamic_refresh();
    x70_menu_redraw();
    rebuilding = 0;
}
static void recipe_changed(void) { recipe_dirty = 1; (void)x70_menu_post(rebuild_recipe); }
static char value_text[VALUES][24], recipe_title[RX_NAME + 4], pin_value_text[24];
static const char *value_label[VALUES];
static int value_count;
/* A value row's field for its choices (P_VALUE): an rx_field, or one of these; -1 read only (ISO, EXPOSURE: the dials'). */
enum { VF_SHIFT_R = 100, VF_SHIFT_B, VF_CHROME, VF_BLUE };
static signed char value_field_of[VALUES];
static void value_row(const char *label, int field, const struct rx_recipe *r)
{
    if (value_count >= VALUES || !(r->present & 1u << field)) return;
    value_label[value_count] = label;
    value_field_of[value_count] = (signed char)(field == RX_KELVIN ? RX_WB : field);
    rx_field_text(field, r->value[field], value_text[value_count], sizeof value_text[0]);
    ++value_count;
}
/* The X70's value rows (04b-04d): ISO, DYNAMIC RANGE, FILM SIMULATION, WHITE BALANCE, WB SHIFT, COLOR, SHARPNESS,
 * HIGHLIGHT TONE, SHADOW TONE, NOISE REDUCTION; then this body's GRAIN EFFECT and COLOR CHROME / CHROME FX BLUE. */
static void build_values(const struct rx_recipe *r)
{
    char *o;
    value_count = 0;
    if (r->iso) {                               /* one ISO row (the X70's): ISO-R 200-6400 1/125, or the dial's ISO */
        o = value_text[value_count];
        value_label[value_count] = "ISO";
        if (r->iso > 0) text_int(o, r->iso);
        else if (r->present & 1u << RX_AUTO3_MAX) {
            strcpy(o, "ISO-R 200-");
            text_int(o + 10, r->value[RX_AUTO3_MAX]);
            if (r->present & 1u << RX_AUTO3_SHUTTER && r->value[RX_AUTO3_SHUTTER] > 0) {
                strcat(o, " 1/");
                text_int(o + strlen(o), (200000 / r->value[RX_AUTO3_SHUTTER] + 1) / 2);
            }
        } else strcpy(o, "AUTO");
        value_field_of[value_count] = -1;
        ++value_count;
    }
    if (r->present & 1u << RX_DR) {
        o = value_text[value_count];
        value_field_of[value_count] = RX_DR;
        value_label[value_count++] = "DYNAMIC RANGE";
        if (r->value[RX_DR] == 65535) strcpy(o, "AUTO"); else { strcpy(o, "DR"); text_int(o + 2, r->value[RX_DR]); }
    }
    value_row("FILM SIMULATION", RX_FILM, r);
    if (r->present & 1u << RX_WB) {
        if (r->value[RX_WB] == 0x8007 && r->present & 1u << RX_KELVIN) value_row("WHITE BALANCE", RX_KELVIN, r);
        else value_row("WHITE BALANCE", RX_WB, r);
    }
    if (r->present & (1u << RX_RED | 1u << RX_BLUE) && value_count < VALUES) {
        o = value_text[value_count];
        value_field_of[value_count] = VF_SHIFT_R;
        value_label[value_count++] = "WB SHIFT";
        strcpy(o, "R:"); text_int(o + 2, r->present & 1u << RX_RED ? r->value[RX_RED] : 0);
        strcat(o, " B:"); text_int(o + strlen(o), r->present & 1u << RX_BLUE ? r->value[RX_BLUE] : 0);
    }
    value_row("COLOR", RX_COLOR, r);
    value_row("SHARPNESS", RX_SHARPNESS, r);
    value_row("HIGHLIGHT TONE", RX_HIGHLIGHT, r);
    value_row("SHADOW TONE", RX_SHADOW, r);
    value_row("NOISE REDUCTION", RX_NR, r);
    value_row("GRAIN EFFECT", RX_GRAIN, r);
    if (r->ev_present && value_count < VALUES) {
        value_field_of[value_count] = -1;
        value_label[value_count] = "EXPOSURE";
        text_int(value_text[value_count], r->ev_thirds);
        strcat(value_text[value_count], "/3 EV");
        ++value_count;
    }
    if (r->chrome_effect >= 0 && value_count < VALUES - 1) {
        static const char *const level[] = {"OFF", "WEAK", "STRONG"};
        value_field_of[value_count] = VF_CHROME;
        value_label[value_count] = "COLOR CHROME";
        strcpy(value_text[value_count++], level[r->chrome_effect > 2 ? 2 : r->chrome_effect]);
        value_field_of[value_count] = VF_BLUE;
        value_label[value_count] = "CHROME FX BLUE";
        strcpy(value_text[value_count++], level[r->chrome_blue < 0 ? 0 : r->chrome_blue > 2 ? 2 : r->chrome_blue]);
    }
    /* MIST FILTER and HALATION: listed OFF too, since loading the recipe sets them (OFF when it names none). */
    if (RX_MIST_MOD && r->mist_grade <= 4 && value_count < VALUES) {
        value_field_of[value_count] = -1;
        value_label[value_count] = "MIST FILTER";
        strcpy(value_text[value_count++], rx_mist_text(r->mist_type, r->mist_grade));
    }
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
    if (RX_HALO_MOD && r->halo_strength <= 4 && value_count < VALUES) {
        value_field_of[value_count] = -1;
        value_label[value_count] = "HALATION";
        strcpy(value_text[value_count++], rx_halo_text(r->halo_strength, r->halo_color));
    }
#endif
    if (r->tone != RX_TONE_UNNAMED && r->tone != X70_TONE_RECIPE_OFF) {    /* the X70's four rows, those not OFF */
        char t[4][12];
        int i;
        rx_tone_texts(r->tone, t);
        for (i = 0; i < 4 && value_count < VALUES; ++i)
            if (strcmp(t[i], "OFF")) {
                value_field_of[value_count] = -1;
                value_label[value_count] = rx_tone_labels[i];
                strcpy(value_text[value_count++], t[i]);
            }
    }
}
static unsigned int recipe_count(void)
{
    const struct rx_recipe *r;
    int a, n = 0;
    if (page_recipe < 0 || page_recipe >= rx_count) return 0;
    draft_open(page_recipe);
    r = &rx_recipes[page_recipe];
#ifdef XPP_RECIPES_FILES
    if (r->author[0]) {
        strcpy(author_heading, "by ");
        strcat(author_heading, r->author);
        recipe_rows[n++] = R_AUTHOR;
    }
#endif
#ifdef XPP_RECIPES_FILES
    if (FM_TextEntry_menuPresenting()) {
        memcpy(&recipe_rows[n], focal_recipe_actions, sizeof focal_recipe_actions);
        n += sizeof focal_recipe_actions;
        if (FM_RecipeQr_show) recipe_rows[n++] = R_SHOW_QR;
    } else
#endif
    for (a = 0; a < R_ACTIONS; ++a) {
#ifdef XPP_RECIPES_FILES
        if (a == R_AUTHOR || a == R_HIDE) continue;
#endif
        /* SAVE CHANGES: while the page's draft differs (and, greyed, while its save waits for the menu to close). */
        if (a == R_DRAFT && !draft_dirty(page_recipe) && !(draft_saved && draft_of == page_recipe)) continue;
        if ((a == R_UPDATE || a == R_REVERT) && !edited(page_recipe)) continue;   /* the loaded, edited recipe only */
        if (a == R_UNPIN && !rx_pins_of(r->file)) continue;                      /* a pinned recipe only */
        recipe_rows[n++] = (unsigned char)a;
    }
    build_values(page_values(page_recipe));
#ifndef XPP_RECIPES_FILES
    for (int v = 0; v < value_count; ++v) recipe_rows[n++] = (unsigned char)(64 + v);
#endif
    recipe_row_count = n;
    if (status_page == P_RECIPE && !rebuilding) status_page = -1;   /* a page opened afresh shows no old result */
    return (unsigned int)n;
}
static const char *recipe_label(unsigned int row)
{
    const struct rx_recipe *r = &rx_recipes[page_recipe];
    int a = (int)row < recipe_row_count ? recipe_rows[row] : 0;
    if (a >= 64) return value_label[a - 64];
    switch (a) {
#ifdef XPP_RECIPES_FILES
    case R_TRY: return "SELECT AS CURRENT";
#else
    case R_TRY: return "TRY";
#endif
#ifdef XPP_RECIPES_FILES
    case R_DRAFT: return "SAVE THE CHANGES";
#else
    case R_DRAFT: return "SAVE CHANGES";
#endif
    case R_SAVE: return r->credited ? "SAVE TO MY RECIPES" : "SAVE CAMERA SETTINGS";
    case R_UPDATE: return "UPDATE";
    case R_REVERT: return "REVERT";
    case R_PIN:
#ifdef XPP_RECIPES_FILES
        if (FM_TextEntry_menuPresenting())
            return r->hidden || rx_pins_of(r->file) ? "MOVE TO LIBRARY" : "MOVE TO FAVORITES";
#endif
        return "PIN TO";
    case R_UNPIN: return "UNPIN";
    case R_COPY: return "COPY";
#ifdef XPP_RECIPES_FILES
    case R_RENAME: return "EDIT CUSTOM NAME";
    case R_PROTECT: return r->protected_file ? "UNPROTECT" : "PROTECT";
    case R_EDIT_CHECK: return "EDIT/CHECK";
    case R_RESET: return "RESET THE CHANGES";
    case R_COMPARE: return "COMPARE WITH CURRENT";
    case R_SHOW_QR: return "SHOW QR CODE";
    case R_AUTHOR: return author_heading;
    case R_HIDE: return "MOVE TO HIDDEN";
#else
    case R_RENAME: return "RENAME";
#endif
    case R_MOVE: return "MOVE";
    case R_FAVORITE: return r->favorite ? "UNFAVORITE" : "FAVORITE";
    case R_DELETE:
#ifdef XPP_RECIPES_FILES
        if (FM_TextEntry_menuPresenting()) return "ERASE";
#endif
        return r->credited ? "HIDE" : "DELETE";
    }
    return " ";
}
static const char *recipe_value(unsigned int row)
{
    int a = (int)row < recipe_row_count ? recipe_rows[row] : 0;
    if (a >= 64) return value_text[a - 64];
    if (status_of(P_RECIPE, a)) return status_of(P_RECIPE, a);
#ifndef XPP_RECIPES_FILES
    if (a == R_RENAME) return "N/A";
#endif
    if (a == R_PIN) { pin_badges(page_recipe, pin_value_text, sizeof pin_value_text); return pin_value_text; }
    return "";
}
static int recipe_grey(unsigned int row)
{
    int a = (int)row < recipe_row_count ? recipe_rows[row] : 0;
    if (a >= 64) return 0;
#ifdef XPP_RECIPES_FILES
    if (a == R_AUTHOR) return 1;
    if (a == R_HIDE) return rx_recipes[page_recipe].hidden;
    if (a == R_DELETE && FM_TextEntry_menuPresenting())
        return rx_recipes[page_recipe].protected_file || rx_recipes[page_recipe].credited;
    if (a == R_RENAME) return rx_recipes[page_recipe].protected_file;
    if (a == R_RESET) return !draft_dirty(page_recipe);
#else
    if (a == R_RENAME) return 1;
#endif
    if (a == R_DRAFT) return draft_saved || !draft_dirty(page_recipe);       /* its save waits for the menu to close */
    if (a == R_MOVE) return view != 0 || open_group < 0;
    return 0;
}
/* FILM SIMULATION's value: the film's value strip (the X70's value pictogram; the I.Q. row's own strip). */
static unsigned int recipe_value_icon(unsigned int row)
{
    int a = (int)row < recipe_row_count ? recipe_rows[row] : 0;
    const struct rx_recipe *r;
    if (a < 64 || a - 64 >= value_count || value_field_of[a - 64] != RX_FILM || page_recipe < 0 || page_recipe >= rx_count)
        return 0;
    r = page_values(page_recipe);
    return r->present & 1u << RX_FILM ? rx_film_icon(r->value[RX_FILM], 1) : 0;
}
static const char *recipe_page_title(void)
{
    if (page_recipe < 0 || page_recipe >= rx_count) return "RECIPE";
    char *title = recipe_title;
#ifdef XPP_RECIPES_FILES
    int slot = first_pin(page_recipe);
    if (slot >= 0 && FM_TextEntry_menuPresenting()) {
        *title++ = 'C';
        *title++ = (char)('1' + slot);
        *title++ = ' ';
    }
#endif
    copy_text(title, rx_recipes[page_recipe].name, (int)(sizeof recipe_title - (title - recipe_title) - 2));
    if (edited(page_recipe) || draft_dirty(page_recipe)) strcat(recipe_title, " *");
    return recipe_title;
}
#ifdef XPP_RECIPES_FILES
static char rename_file[sizeof rx_recipes[0].file];

static void save_recipe_metadata(int recipe, int action, int operation, const struct rx_recipe *values)
{
    if (rx_request_save(recipe, operation, values) < 0)
        status(P_RECIPE, action, refusal());
    else {
        save_lands = 0;
        queued(P_RECIPE, action, "SAVES ON EXIT");
    }
    xpp_menu_dynamic_refresh();
}

static void rename_recipe(const char *text)
{
    if (!text) return;
    int recipe = rx_find(rename_file);
    if (recipe < 0 || strcmp(text, rx_recipes[recipe].name) == 0) return;
    struct rx_recipe values = rx_recipes[recipe];
    copy_text(values.name, text, sizeof values.name);
    save_recipe_metadata(recipe, R_RENAME, RX_SAVE_RENAME, &values);
}

static void open_recipe_name(int recipe)
{
    strcpy(rename_file, rx_recipes[recipe].file);
    FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = "EDIT CUSTOM NAME",
        .initial = rx_recipes[recipe].name,
        .maximum = RX_NAME - 1,
        .validate = valid_recipe_name,
        .done = rename_recipe,
    });
}
#endif

static int recipe_activate(unsigned int row, unsigned int key)
{
    int recipe = page_recipe, a = (int)row < recipe_row_count ? recipe_rows[row] : 64, k;
    if (recipe < 0) return XPP_MENU_DYN_CONSUME;
    if (key == 4 || key == 9) {                 /* LEFT, BACK: unsaved edits ask first (the X70: Save, Discard, BACK stays) */
        if (draft_dirty(recipe)) return question(Q_LEAVE, recipe, P_RECIPE);
        if (!draft_saved) draft_drop();
        return XPP_MENU_DYN_STOCK;
    }
    if (a >= 64) {                              /* a value row opens its choices; the edit changes the draft */
        int field = a - 64 < value_count ? value_field_of[a - 64] : -1;
        if (field < 0) return XPP_MENU_DYN_CONSUME;
        return value_open(field);
    }
    if (recipe_grey(row)) return XPP_MENU_DYN_CONSUME;
    rx_actions_done[3]++;
    switch (a) {
    case R_DRAFT: return question(Q_DRAFT, recipe, P_RECIPE);
#ifdef XPP_RECIPES_FILES
    case R_SHOW_QR: {
        const char *file = rx_recipes[recipe].file;
        FM_RecipeQr_show(FM_Recipes_savedFolder(file), file);
        return XPP_MENU_DYN_CONSUME;
    }
    case R_HIDE: return question(Q_HIDE, recipe, P_RECIPE);
    case R_EDIT_CHECK:
    case R_COMPARE:
        comparing = a == R_COMPARE;
        return XPP_MENU_DYN_OPEN(P_EDITOR);
    case R_RESET:
        draft_drop();
        recipe_changed();
        return XPP_MENU_DYN_CONSUME;
    case R_RENAME:
        open_recipe_name(recipe);
        return XPP_MENU_DYN_CONSUME;
    case R_PROTECT: {
        struct rx_recipe values = rx_recipes[recipe];
        values.protected_file = !values.protected_file;
        save_recipe_metadata(recipe, R_PROTECT, RX_SAVE_PROTECTION, &values);
        return XPP_MENU_DYN_CONSUME;
    }
#endif
    case R_TRY:
#ifdef XPP_RECIPES_FILES
        if (FM_TextEntry_menuPresenting()) return load(recipe) ? CLOSE_MENU : XPP_MENU_DYN_CONSUME;
#endif
        /* Apply, keep the settings before it, and go to live view. */
        if (card_busy()) { status(P_RECIPE, a, "BUSY"); xpp_menu_dynamic_refresh(); return XPP_MENU_DYN_CONSUME; }
        rx_snapshot_take(&try_snapshot);
        rx_trying = recipe;
        rx_loaded = recipe;
        rx_active = first_pin(recipe);
        /* The X70 tries the recipe as the page shows it, unsaved edits included. */
#ifdef XPP_RECIPES_FILES
        (void)rx_preview(page_values(recipe));
#else
        (void)rx_apply(page_values(recipe));
        rx_isor_apply(page_values(recipe));
#endif
#ifdef XPP_RECIPES_EDITOR
        rx_active_look_for_recipe(recipe);
#endif
        loaded_changed();
        publish();
        return CLOSE_MENU;
    case R_SAVE: return question(Q_SAVE, recipe, P_RECIPE);
    case R_PIN:
#ifdef XPP_RECIPES_FILES
        destination = FM_TextEntry_menuPresenting() ? DEST_MOVE : DEST_EXISTING;
#endif
        return XPP_MENU_DYN_OPEN(P_PIN);
    case R_UNPIN: return question(Q_UNPIN, recipe, P_RECIPE);
    case R_UPDATE: return question(Q_UPDATE, recipe, P_RECIPE);
    case R_REVERT: return question(Q_REVERT, recipe, P_RECIPE);
    case R_COPY:
#ifdef XPP_RECIPES_FILES
        if (FM_TextEntry_menuPresenting()) {
            destination = DEST_COPY;
            return XPP_MENU_DYN_OPEN(P_PIN);
        }
#endif
        /* Copy the recipe as the page shows it, including draft edits. */
        clipboard = *page_values(recipe);
        clipboard_valid = 1;
        status(P_RECIPE, a, "COPIED");
        break;
    case R_MOVE:
        for (k = 0; k < open_count && open_members[k] != recipe; ++k) {}
        if (k == open_count) return XPP_MENU_DYN_CONSUME;
        memcpy(move_saved, open_members, sizeof move_saved);
        moving = move_from = k;
        xpp_menu_dynamic_refresh();
        return XPP_MENU_DYN_UP;                 /* back to the group, the recipe on the cursor */
    case R_FAVORITE:
        (void)rx_mark(recipe, 0, !rx_recipes[recipe].favorite);
        status(P_RECIPE, a, rx_recipes[recipe].favorite ? "FAVORITE" : "UNFAVORITE");
        break;
    case R_DELETE:                              /* Q and Fn name a pinned recipe: the X70 asks to unpin first */
#ifdef XPP_RECIPES_FILES
        if (rx_recipes[recipe].protected_file) { status(P_RECIPE, a, "PROTECTED"); break; }
#endif
        if (rx_recipes[recipe].credited && rx_pins_of(rx_recipes[recipe].file)) { status(P_RECIPE, a, "UNPIN TO HIDE"); break; }
        return question(rx_recipes[recipe].credited ? Q_HIDE : Q_DELETE, recipe, P_RECIPE);
    }
    xpp_menu_dynamic_refresh();
    return XPP_MENU_DYN_CONSUME;
}
#ifdef XPP_RECIPES_FILES
static int recipe_heading(unsigned int row)
{
    return row < (unsigned int)recipe_row_count && recipe_rows[row] == R_AUTHOR;
}
#endif

static const struct xpp_menu_dynamic recipe_page = {
#ifdef XPP_RECIPES_FILES
    .capacity = R_ACTIONS, .heading = recipe_heading,
#else
    .capacity = R_ACTIONS + VALUES,
#endif
    .keys = 1u << 4 | 1u << 9, .count = recipe_count, .label = recipe_label, .value = recipe_value,
    .grey = recipe_grey, .title = recipe_page_title, .activate = recipe_activate, .value_icon = recipe_value_icon,
};

#ifdef XPP_RECIPES_FILES
/* The edit and comparison screens share the same body-specific field rows. */
static unsigned int editor_count(void)
{
    if (page_recipe < 0 || page_recipe >= rx_count) return 0;
    const struct rx_recipe *values = page_values(page_recipe);
    build_values(values);
    compare_mask = comparing ? rx_changes(values) : 0;
    return (unsigned int)value_count + (unsigned int)comparing;
}

static const char *editor_title(void)
{
    return comparing ? "COMPARE WITH CURRENT" : "EDIT/CHECK";
}

static const char *editor_label(unsigned int row)
{
    if (comparing && row == 0) return "SAVE ALL";
    row -= (unsigned int)comparing;
    return row < (unsigned int)value_count ? value_label[row] : "";
}

static const char *editor_value(unsigned int row)
{
    if (comparing && row == 0) return status_of(P_EDITOR, 0);
    row -= (unsigned int)comparing;
    return row < (unsigned int)value_count ? value_text[row] : "";
}

static int editor_grey(unsigned int row)
{
    if (page_recipe < 0 || page_recipe >= rx_count) return 1;
    const struct rx_recipe *saved = &rx_recipes[page_recipe];
    if (comparing) return row == 0 && (saved->protected_file || !compare_mask);
    return row >= (unsigned int)value_count || value_field_of[row] < 0;
}

static int editor_differs(unsigned int row)
{
    if (!comparing || !row || row > (unsigned int)value_count) return 0;
    int field = value_field_of[row - 1];
    if (field == VF_CHROME || field == VF_BLUE) return (compare_mask & 1u << RX_CHROME) != 0;
    if (field == VF_SHIFT_R) return (compare_mask & (1u << RX_RED | 1u << RX_BLUE)) != 0;
    if (field == RX_WB) return (compare_mask & (1u << RX_WB | 1u << RX_KELVIN)) != 0;
    return field >= 0 && field < RX_FIELDS && (compare_mask & 1u << field);
}

static int editor_activate(unsigned int row, unsigned int key)
{
    if (key == 4 || key == 9) {
        recipe_changed();
        return XPP_MENU_DYN_UP;
    }
    if (editor_grey(row)) return XPP_MENU_DYN_CONSUME;
    if (!comparing) return value_open(value_field_of[row]);
    if (row != 0) return XPP_MENU_DYN_CONSUME;
    if (save_current(page_recipe, P_EDITOR, 0)) {
        save_lands = page_recipe == rx_loaded;
        draft_drop();
    }
    xpp_menu_dynamic_refresh();
    return XPP_MENU_DYN_CONSUME;
}

static const struct xpp_menu_dynamic editor_page = {
    .capacity = VALUES + 1,
    .keys = 1u << 4 | 1u << 9,
    .count = editor_count,
    .label = editor_label,
    .value = editor_value,
    .grey = editor_grey,
    .title = editor_title,
    .activate = editor_activate,
    .value_differs = editor_differs,
};
#endif

/* ---- P_ASK: a question ---- */

/* Two buttons, the recipe's name (the third line), then the review rows; TRYING - NAME carries its name in the title. */
static unsigned int ask_extra(void) { return ask == Q_TRY || ask == Q_ERASE_HIDDEN ? 0u : 1u; }
static unsigned int ask_count(void) { return ask == Q_NONE ? 0 : 2 + ask_extra() + (unsigned int)review_count; }
static const char *ask_label(unsigned int row)
{
    if (row < 2) return ask_button((int)row);
    return ask_extra() && row == 2 ? ask_name : review_label[row - 2 - ask_extra()];
}
static const char *ask_value(unsigned int row) { return row < 2 || (ask_extra() && row == 2) ? "" : review_value[row - 2 - ask_extra()]; }
static const char *ask_page_title(void) { return ask_title; }
static int ask_activate(unsigned int row, unsigned int key)
{
    int result;
    if (key == 9 || key == 4) {                 /* BACK, LEFT: no answer (the X70's BACK stays; trying goes on) */
        if (ask == Q_TRY) return key == 9 ? XPP_MENU_DYN_EXIT : XPP_MENU_DYN_CONSUME;
        ask = Q_NONE;
        return XPP_MENU_DYN_UP;
    }
    if (row >= 2 || key != 1) return XPP_MENU_DYN_CONSUME;
    result = answer((int)row);
    xpp_menu_dynamic_refresh();
    x70_menu_redraw();
    return result;
}
static const struct xpp_menu_dynamic ask_page = {
    .capacity = 3 + REVIEW, .keys = 1u << 4 | 1u << 9, .count = ask_count, .label = ask_label, .value = ask_value,
    .title = ask_page_title, .activate = ask_activate,
#ifndef XPP_RECIPES_FILES
    .native_screen = 1,
#endif
};

/* ---- P_PIN: PIN TO (the X70's C1-C7 picker over the page) ---- */

static unsigned int pin_count(void) { return 7; }
static const char *pin_label(unsigned int row)
{
    static const char *const slots[7] = {"C1", "C2", "C3", "C4", "C5", "C6", "C7"};
    return slots[row < 7 ? row : 0];
}
#ifdef XPP_RECIPES_FILES
static unsigned int destination_offset(void) { return destination != DEST_EXISTING; }

static int save_copy_to(int recipe, int slot)
{
    if (recipe < 0 || recipe >= rx_count ||
        rx_request_save(recipe, RX_SAVE_COPY, page_values(recipe)) < 0) {
        status(P_RECIPE, R_COPY, refusal());
        return 0;
    }
    save_pin = slot;
    save_lands = 0;
    queued(P_RECIPE, R_COPY, "SAVES ON EXIT");
    xpp_menu_dynamic_refresh();
    return 1;
}
#else
static unsigned int destination_offset(void) { return 0; }
#endif

static unsigned int destination_count(void) { return pin_count() + destination_offset(); }

static const char *destination_label(unsigned int row)
{
    unsigned int offset = destination_offset();
    return offset && row == 0 ? "LIBRARY" : pin_label(row - offset);
}

static const char *destination_value(unsigned int row)
{
    unsigned int offset = destination_offset();
    if (!offset || row == 0) return "";
    int recipe = rx_find(rx_pin_file((int)(row - offset)));
    return recipe >= 0 ? rx_recipes[recipe].name : "";
}

static const char *pin_title(void)
{
#ifdef XPP_RECIPES_FILES
    if (destination == DEST_NEW) return "SAVE CURRENT AS NEW";
    if (destination == DEST_COPY) return "COPY TO";
    if (destination == DEST_MOVE) return "MOVE TO";
#endif
    return "PIN TO";
}

static unsigned int pin_initial(void)
{
    if (destination_offset()) return 0;
    unsigned int mask = page_recipe >= 0 && page_recipe < rx_count ? rx_pins_of(rx_recipes[page_recipe].file) : 0;
    int slot;
    for (slot = 0; slot < 7; ++slot) if (mask >> slot & 1) return (unsigned int)slot;
    for (slot = 0; slot < 7; ++slot) if (!rx_pin_file(slot)[0]) return (unsigned int)slot;
    return 0;
}

static int pin_activate(unsigned int row, unsigned int key)
{
    if (key == 4 || key == 9) { recipe_changed(); return XPP_MENU_DYN_UP; }
    if (key != 1 && key != 5) return XPP_MENU_DYN_CONSUME;
    int slot = (int)row - (int)destination_offset();
#ifdef XPP_RECIPES_FILES
    if (destination != DEST_EXISTING) {
        int occupied = slot >= 0 ? rx_find(rx_pin_file(slot)) : -1;
        if (occupied >= 0 && (destination != DEST_MOVE || occupied != page_recipe)) {
            ask_slot = slot;
            return question(Q_REPLACE_DEST, occupied, P_PIN);
        }
        if (destination == DEST_NEW) {
            (void)start_new_name(slot);
            return XPP_MENU_DYN_CONSUME;
        }
        if (destination == DEST_COPY) {
            (void)save_copy_to(page_recipe, slot);
            return XPP_MENU_DYN_UP;
        }
        if (page_recipe < 0 || page_recipe >= rx_count) return XPP_MENU_DYN_UP;
        if (slot >= 0) return pin_now(page_recipe, slot);
        (void)rx_unpin(rx_recipes[page_recipe].file);
        (void)rx_mark(page_recipe, 1, 0);
        recipe_changed();
        return XPP_MENU_DYN_UP;
    }
#endif
    if (slot < 0 || slot >= 7 || page_recipe < 0 || page_recipe >= rx_count) return XPP_MENU_DYN_CONSUME;
    const char *file = rx_pin_file(slot);
    ask_slot = slot;
    return question(file[0] && strcmp(file, rx_recipes[page_recipe].file) ? Q_REPIN : Q_PIN,
                    page_recipe, P_PIN);
}

static const struct xpp_menu_dynamic pin_page = {
    .capacity = 8, .keys = 1u << 4 | 1u << 9, .count = destination_count,
    .label = destination_label, .value = destination_value, .title = pin_title,
    .initial = pin_initial, .activate = pin_activate,
};

/* ---- P_VALUE: a value row's choices (the X70 opens the stock choices over the page; here a page of them) ----
 * The values the camera's menu offers for the field (fields.c rx_field_choices), the draft's on the cursor. OK puts the
 * value into the draft and returns to the recipe page; the current settings do not change. WB SHIFT asks R, then B;
 * a white balance of K then asks its Kelvin value, on the same page. */
enum { CHOICES = 48 };
static int value_field, choice_count, choice_values[CHOICES];
static char choice_text[CHOICES][24];
static int choice_field(void)                   /* the rx_field whose codes the page lists */
{
    return value_field == VF_SHIFT_R ? RX_RED : value_field == VF_SHIFT_B ? RX_BLUE : value_field;
}
static int draft_value(void)
{
    if (value_field == VF_CHROME) return draft.chrome_effect < 0 ? 0 : draft.chrome_effect;
    if (value_field == VF_BLUE) return draft.chrome_blue < 0 ? 0 : draft.chrome_blue;
    return draft.present >> choice_field() & 1 ? draft.value[choice_field()] : -0x7fff;
}
static unsigned int value_count_rows(void)
{
    int i;
    static const char *const level[] = {"OFF", "WEAK", "STRONG"};
    if (value_field == VF_CHROME || value_field == VF_BLUE) {
        for (i = 0; i < 3; ++i) { choice_values[i] = i; strcpy(choice_text[i], level[i]); }
        choice_count = 3;
    } else {
        choice_count = rx_field_choices(choice_field(), choice_values, CHOICES);
        for (i = 0; i < choice_count; ++i) rx_field_text(choice_field(), choice_values[i], choice_text[i], sizeof choice_text[0]);
    }
    if (!choice_count) { strcpy(choice_text[0], "N/A"); choice_values[0] = -0x7fff; choice_count = 1; }
    return (unsigned int)choice_count;
}
static const char *value_choice_label(unsigned int row) { return choice_text[(int)row < choice_count ? row : 0]; }
static const char *value_choice_value(unsigned int row) { (void)row; return ""; }
/* FILM SIMULATION's choices: each film's picker icon (the X70's choice pictograms); other fields: no column. */
static unsigned int value_choice_icon(unsigned int row)
{
    if (choice_field() != RX_FILM) return XPP_MENU_DYN_NO_ICON_COLUMN;
    return (int)row < choice_count && choice_values[row] != -0x7fff ? rx_film_icon(choice_values[row], 0) : 0;
}
static const char *value_page_title(void)
{
    switch (value_field) {
    case VF_SHIFT_R: return "WB SHIFT R";
    case VF_SHIFT_B: return "WB SHIFT B";
    case VF_CHROME: return "COLOR CHROME";
    case VF_BLUE: return "CHROME FX BLUE";
    case RX_KELVIN: return "COLOR TEMPERATURE";
    }
    return review_names[value_field >= 0 && value_field < RX_FIELDS ? value_field : 0];
}
static unsigned int value_initial(void)
{
    int i, now = draft_value();
    for (i = 0; i < choice_count; ++i) if (choice_values[i] == now) return (unsigned int)i;
    return 0;
}
static void value_rebuild(void) { if (xpp_menu_dynamic_rebuild(P_VALUE)) { xpp_menu_dynamic_refresh(); x70_menu_redraw(); } }
static int value_open(int field)
{
    if (page_recipe < 0 || draft_of != page_recipe) return XPP_MENU_DYN_CONSUME;
    value_field = field;
    return XPP_MENU_DYN_OPEN(P_VALUE);
}
static int value_activate(unsigned int row, unsigned int key)
{
    int v, field = choice_field();
    if (key == 4 || key == 9) { recipe_changed(); return XPP_MENU_DYN_UP; }
    if ((key != 1 && key != 5) || (int)row >= choice_count || page_recipe < 0 || draft_of != page_recipe)
        return XPP_MENU_DYN_CONSUME;
    v = choice_values[row];
    if (v == -0x7fff) return XPP_MENU_DYN_CONSUME;
    draft_saved = 0;                            /* an edit after SAVE CHANGES is a new draft */
    if (value_field == VF_CHROME) draft.chrome_effect = (signed char)v;
    else if (value_field == VF_BLUE) draft.chrome_blue = (signed char)v;
    else { draft.value[field] = v; draft.present |= 1u << field; }
    if (value_field == VF_CHROME && draft.chrome_blue < 0) draft.chrome_blue = 0;
    if (value_field == VF_BLUE && draft.chrome_effect < 0) draft.chrome_effect = 0;
    rx_actions_done[14]++;
    if (value_field == VF_SHIFT_R) {            /* then B, on this page */
        value_field = VF_SHIFT_B;
        (void)x70_menu_post(value_rebuild);
        return XPP_MENU_DYN_CONSUME;
    }
    if (value_field == RX_WB && v == 0x8007) {  /* K: then its Kelvin value (the camera's, when the recipe names none) */
        int k;
        if (!(draft.present & 1u << RX_KELVIN) && rx_current_value(RX_KELVIN, &k)) { draft.value[RX_KELVIN] = k; draft.present |= 1u << RX_KELVIN; }
        value_field = RX_KELVIN;
        (void)x70_menu_post(value_rebuild);
        return XPP_MENU_DYN_CONSUME;
    }
    recipe_changed();                           /* the value, the title's `*`, SAVE CHANGES */
    return XPP_MENU_DYN_UP;
}
static const struct xpp_menu_dynamic value_page = {
    .capacity = CHOICES, .keys = 1u << 4 | 1u << 9, .count = value_count_rows, .label = value_choice_label,
    .value = value_choice_value, .title = value_page_title, .initial = value_initial, .activate = value_activate,
    .icon = value_choice_icon,
};

#ifdef XPP_RECIPES_FILES
static const char *author_title(void) { return "ENTER AUTHOR INFO"; }
static unsigned int author_count(void) { return 2; }
static const char *author_label(unsigned int row) { return row ? "URL" : "NAME"; }
static const char *author_value(unsigned int row) { return row ? FM_ownerUrl() : FM_ownerName(); }

static void author_named(const char *text)
{
    if (text && FM_setOwnerName(text) == 0) xpp_menu_dynamic_refresh();
}

static void author_url_entered(const char *text)
{
    if (text && FM_setOwnerUrl(text) == 0) xpp_menu_dynamic_refresh();
}

static int author_activate(unsigned int row, unsigned int key)
{
    (void)key;
    FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = author_label(row),
        .initial = author_value(row),
        .maximum = FM_OWNER_TEXT_MAX,
        .validate = FM_ownerTextValid,
        .done = row ? author_url_entered : author_named,
    });
    return XPP_MENU_DYN_CONSUME;
}

static const struct xpp_menu_dynamic author_page = {
    .capacity = 2,
    .count = author_count,
    .label = author_label,
    .value = author_value,
    .title = author_title,
    .activate = author_activate,
};

static unsigned int control_ids[FM_CUSTOM_SETTINGS], control_id;
static const char *const control_values[] = {"FROM CUSTOM SETTING", "GLOBAL"};
static unsigned int control_count(void)
{
    unsigned int id, count = 0;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id)
        if (FM_CustomSetting_owner(id)) control_ids[count++] = id;
    return count;
}
static const char *control_title(void) { return "SETTING CONTROL"; }
static const char *control_label(unsigned int row) { return fm_custom_setting_formats[control_ids[row]].title; }
static const char *control_value(unsigned int row) { return control_values[FM_CustomSetting_isGlobal(control_ids[row])]; }
static int control_activate(unsigned int row, unsigned int key)
{
    (void)key;
    control_id = control_ids[row];
    return XPP_MENU_DYN_OPEN(P_CONTROL_VALUE);
}
static const struct xpp_menu_dynamic control_page = {
    .capacity = FM_CUSTOM_SETTINGS, .count = control_count, .label = control_label,
    .value = control_value, .title = control_title, .activate = control_activate,
};
static unsigned int control_choice_count(void) { return 2; }
static unsigned int control_choice_initial(void) { return FM_CustomSetting_isGlobal(control_id); }
static const char *control_choice_label(unsigned int row) { return control_values[row]; }
static const char *control_choice_title(void) { return fm_custom_setting_formats[control_id].title; }
static int control_choice_activate(unsigned int row, unsigned int key)
{
    (void)key;
    if ((int)row != FM_CustomSetting_isGlobal(control_id)) {
        FM_CustomSetting_global[control_id] = (int)row;
        FM_NativeSettingsRequestSave(&FM_CustomSetting_controlSettings, 0);
        loaded_changed();
        xpp_menu_dynamic_refresh();
    }
    return XPP_MENU_DYN_UP;
}
static const struct xpp_menu_dynamic control_choice_page = {
    .capacity = 2, .count = control_choice_count, .label = control_choice_label,
    .title = control_choice_title, .initial = control_choice_initial, .activate = control_choice_activate,
};
static const char *favorites_title(void) { return "FAVORITES"; }
static const char *favorites_value(unsigned int row)
{
    int recipe = rx_find(rx_pin_file((int)row));
    return recipe >= 0 ? rx_recipes[recipe].name : "NONE";
}
static int favorites_activate(unsigned int row, unsigned int key)
{
    int recipe = rx_find(rx_pin_file((int)row));
    if (recipe < 0) {
        if (FM_TextEntry_menuPresenting()) (void)start_new_name((int)row);
        return XPP_MENU_DYN_CONSUME;
    }
    if (key == 5 || FM_TextEntry_menuPresenting()) { page_recipe = recipe; return XPP_MENU_DYN_OPEN(P_RECIPE); }
    return load(recipe) ? CLOSE_MENU : XPP_MENU_DYN_CONSUME;
}
static const struct xpp_menu_dynamic favorites_page = {
    .capacity = 7, .count = pin_count, .label = pin_label, .value = favorites_value,
    .title = favorites_title, .activate = favorites_activate,
};
#endif

/* ---- P_IMPORT: IMPORT RECIPE, when QR is linked (else the row receives by sound) ---- */
static const char *import_title(void) { return "IMPORT RECIPE"; }
static unsigned int import_count(void) { return 2; }
static const char *import_label(unsigned int row) { return row ? "RECEIVE BY SOUND" : "SCAN QR CODE"; }
static int import_activate(unsigned int row, unsigned int key)
{
    (void)key;
    if (FM_RecipeImport_open) (void)FM_RecipeImport_open(row ? 0 : 1);
    return XPP_MENU_DYN_CONSUME;
}
static const struct xpp_menu_dynamic import_page = {
    .capacity = 2, .count = import_count, .label = import_label,
    .title = import_title, .activate = import_activate,
};

const struct xpp_menu_dynamic *const xpp_menu_dynamic_pages[PAGES] = {
    [P_LIST] = &list_page, [P_MANAGE] = &manage_page, [P_GROUP] = &group_page, [P_RECIPE] = &recipe_page,
    [P_ASK] = &ask_page, [P_PIN] = &pin_page, [P_VALUE] = &value_page,
#ifdef XPP_RECIPES_FILES
    [P_CONTROL] = &control_page, [P_CONTROL_VALUE] = &control_choice_page, [P_FAVORITES] = &favorites_page,
    [P_EDITOR] = &editor_page, [P_AUTHOR] = &author_page,
#endif
    [P_IMPORT] = &import_page,
};
const unsigned int xpp_menu_dynamic_page_count = PAGES;

/* ---- the I.Q. row: RECIPES, its value the loaded recipe ---- */

static char main_value[MAIN_NAME_MAX + 2];
/* NAME, NAME* once a setting it sets changed, NONE (the X70's main_row_value); TRYING while a TRY waits. */
static const char *main_text(const struct xpp_menu_item *item, unsigned int index)
{
    unsigned int n, i;
    (void)item; (void)index;
    if (rx_trying >= 0 || !loaded_ok()) { strcpy(main_value, rx_trying >= 0 ? "TRYING" : "NONE"); return main_value; }
    n = (unsigned int)strlen(rx_recipes[rx_loaded].name);
    if (n > MAIN_NAME_MAX) n = MAIN_NAME_MAX;
    for (i = 0; i < n; ++i) {
        char c = rx_recipes[rx_loaded].name[i];
        main_value[i] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c >= ' ' && c <= '~' ? c : '?';
    }
    if (rx_changed_mask) main_value[n++] = '*';
    main_value[n] = 0;
    return main_value;
}
#ifdef XPP_RECIPES_PRESERVE_LITE
/* The native Fn and Q choosers retain the Lite assignment name and limit. */
enum { ASSIGNABLE_RECIPES = 16 };
static int assigned_recipe(unsigned int index)
{
    int i;
    if (rx_state != RX_READY || index >= ASSIGNABLE_RECIPES) return -1;
    for (i = 0; i < rx_count; ++i)
        if (!rx_recipes[i].hidden && index-- == 0) return i;
    return -1;
}
static unsigned int assigned_count(const struct xpp_menu_item *item)
{
    unsigned int count = 0;
    int i;
    (void)item;
    if (rx_state == RX_READY)
        for (i = 0; i < rx_count && count < ASSIGNABLE_RECIPES; ++i)
            if (!rx_recipes[i].hidden) ++count;
    return count ? count : 1;
}
static const char *assigned_label(const struct xpp_menu_item *item, unsigned int index)
{
    int recipe = assigned_recipe(index);
    (void)item;
    return recipe >= 0 ? rx_recipes[recipe].name : "NONE (SD CARD)";
}
static int assigned_quick_current(const struct xpp_menu_item *item)
{
    int recipe;
    unsigned int index = 0;
    (void)item;
    if (!loaded_ok() || rx_state != RX_READY) return -1;
    for (recipe = 0; recipe <= rx_loaded; ++recipe) {
        if (rx_recipes[recipe].hidden) continue;
        if (recipe == rx_loaded) return index < ASSIGNABLE_RECIPES ? (int)index : -1;
        ++index;
    }
    return -1;
}
static void assigned_apply(const struct xpp_menu_item *item, unsigned int index)
{
    (void)item;
    if (rx_trying < 0) (void)load(assigned_recipe(index));
}
static const struct xpp_menu_choices assigned_choices = {
    .count = assigned_count, .label = assigned_label,
    .apply = assigned_apply, .quick_current = assigned_quick_current,
};
#else
static unsigned int one(const struct xpp_menu_item *item) { (void)item; return 1; }
static int main_current(const struct xpp_menu_item *item) { (void)item; return 0; }
static void main_apply(const struct xpp_menu_item *item, unsigned int index) { (void)item; (void)index; }
static const struct xpp_menu_choices main_choices = {one, main_text, main_current, main_apply, 0};
#endif
#ifdef XPP_RECIPES_FILES
#ifdef XPP_CONTROLS_DIAL_PAGE
/* RECIPE on a dial or lever (lib/bindings): the recipes that are not hidden, in
 * the list's order. None until they are read from the card. */
static int dial_recipe(unsigned int index)
{
    int i;
    if (rx_state != RX_READY) return -1;
    for (i = 0; i < rx_count; ++i)
        if (!rx_recipes[i].hidden && index-- == 0) return i;
    return -1;
}
unsigned int recipes_dial_count(void)
{
    unsigned int count = 0;
    while (dial_recipe(count) >= 0) ++count;
    return count;
}
const char *recipes_dial_name(unsigned int index)
{
    const int recipe = dial_recipe(index);
    return recipe >= 0 ? rx_recipes[recipe].name : 0;
}
int recipes_dial_current(void)
{
    unsigned int index;
    int recipe;
    if (!loaded_ok()) return -1;
    for (index = 0; (recipe = dial_recipe(index)) >= 0; ++index)
        if (recipe == rx_loaded) return (int)index;
    return -1;
}
/* 0 when it could not load now (a card request is in flight, or a TRY waits). */
int recipes_dial_load(unsigned int index)
{
    return rx_trying < 0 && load(dial_recipe(index));
}
#endif
static void shortcut_members(void)
{
    int i;
    open_count = 0;
    for (i = 0; i < rx_count; ++i)
        if (!rx_recipes[i].hidden) open_members[open_count++] = (unsigned char)i;
}
static int management_row(const void *table, unsigned int key)
{
    extern const char recmenu_image_table[];
    return !FM_FocalEditorLive_open && table == recmenu_image_table && key == XPP_RECIPES_EDIT_ROW;
}

#ifdef RECIPES_IMPORT_FN
/* IMPORT RECIPE on Fn (lib/menu direct action): in shooting the press opens the
 * menu (lib/menu/navigation) and the import screen as soon as Focal shows it.
 * In an open menu the screen opens at once. */
static int import_action_visible(const struct xpp_menu_item *item)
{
    (void)item;
    return recipes_receive_available() && FM_RecipeImport_open != 0;
}
static void import_when_shown(void)
{
    if (FM_RecipeImport_openWhenShown) (void)FM_RecipeImport_openWhenShown(1);
}
static void import_action(const struct xpp_menu_item *item)
{
    if (!import_action_visible(item)) return;
    if (!x70_menu_rec_without_active_menu()) {
        (void)FM_RecipeImport_open(1);
        return;
    }
    (void)xpp_menu_open_shown(import_when_shown);
}
X70_MENU_ITEM(import_recipe_action, VALUE) = { .icon_resource = FM_STOCK_ICON(qr_scanner),
    .label = "IMPORT RECIPE", .assignment_list = XPP_MENU_SETUP_IMAGE, .fn_action = import_action, .visible = import_action_visible,
    .fn_action_identity = X70_ACTION_IMPORT_RECIPE,
};
#endif

/* The recipe editor over live view (focal-editor), where the card has it, takes the place of these pages: their row
 * opens it, and its own table of pages, which is empty, wins over the weak one here. */
static int open_management(void)
{
    if (rx_trying >= 0 && rx_trying < rx_count) return question(Q_TRY, rx_trying, -1);
    return XPP_MENU_DYN_OPEN(P_LIST);
}
#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
int FM_Recipes_rowEnabled(unsigned int property, unsigned int key)
{
#ifdef XPP_TARGET_XT20_211_H
    extern volatile unsigned char input_record_mode, movie_drive, ui_mode;
    enum { MENU_ITEMS = 6, REC_MODE = 3, MOVIE_DRIVE = 0x2c };
    /* Stock's editor is disabled in MOV standby. This opener presents the
     * independent recipe library, including the passive capture action. */
    return property == MENU_ITEMS && key == XPP_RECIPES_EDIT_ROW &&
        ui_mode == REC_MODE && input_record_mode == MOVIE_DRIVE &&
        movie_drive == MOVIE_DRIVE && recipes_receive_available();
#else
    (void)property;
    (void)key;
    return 0;
#endif
}
XPP_MENU_STOCK_OPENER(recipes_edit_custom, management_row, open_management, FM_Recipes_rowEnabled);
#else
/* Without the receiver the MOV-standby access to the library has no action. */
XPP_MENU_STOCK_OPENER(recipes_edit_custom, management_row, open_management, 0);
#endif
#endif
static int main_activate(const struct xpp_menu_item *item, int event)
{
    (void)item; (void)event;
#ifdef XPP_RECIPES_FILES
    view = 0;
    open_group = moving = -1;
    shortcut = 1;
    strcpy(open_title, "LOAD RECIPE");
    shortcut_members();
    return XPP_MENU_DYN_OPEN(P_GROUP);
#else
    if (rx_trying >= 0 && rx_trying < rx_count) return question(Q_TRY, rx_trying, -1);   /* KEEP or UNDO first */
    return XPP_MENU_DYN_OPEN(P_LIST);
#endif
}
#ifndef XPP_RECIPES_PRESERVE_LITE
static int without_editor(const struct xpp_menu_item *item) { (void)item; return !FM_FocalEditorLive_open; }
#endif
X70_MENU_ITEM(recipes_list, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(load_recipe),
#endif
    .parent = &ui_shooting_menu_node, .key = 0x68,
#ifdef XPP_RECIPES_PRESERVE_LITE
    .label = "RECIPES",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_RECIPES_EDIT_ROW),
    .dynamic_choices = &assigned_choices, .choice_capacity = ASSIGNABLE_RECIPES,
    .activate = main_activate,
#else
#ifdef XPP_RECIPES_FILES
    .label = "LOAD RECIPE",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_RECIPES_EDIT_ROW),
#else
    .label = "RECIPES",
#endif
    .dynamic_choices = &main_choices, .choice_capacity = 1, .activate = main_activate, .menu_only = 1,
    .visible = without_editor,
#endif
};

/* RECIPES replaces SELECT CUSTOM SETTING and PIN TO replaces EDIT/SAVE CUSTOM SETTING (the X70's): stock I.Q. rows
 * 0x5e and 0x5f leave the list (lib/menu XPP_MENU_ROW_HIDE); C1-C7 are still recalled by the Q tile and Fn as stock. */
#ifndef XPP_RECIPES_FILES
static int hide_custom(unsigned int property, unsigned int value) { return property == 6 && (value == 0x5e || value == 0x5f); }
XPP_MENU_ROW_RULE(recipes_rows, 0, hide_custom);
#endif

/* ---- C1-C7: stock's custom-slot copy (PIN TO writes, a Q/Fn recall loads the pinned recipe) ----
 * custom_profile_copy(src, dst, kind) 0xbeb690 (X100F settings notes 3; x100f-212.json): src 8 = the
 * current settings, dst 0..6 = C1..C7: stock's CUSTOM SET SAVE (ui_custom_set_save 0x14b9594 passes (8, slot byte,
 * 0)) copies the 14 slot fields and writes the slot through ui_backup_write_custom_slot, which appends the custom
 * journal at once (film-sims' custom_journal_save hook puts PROVIA in place of an added film for that NAND copy and
 * keeps the real film in SETTINGS.JSN). A recall is (slot, 8, 0): ui_custom_set_recall 0x14b904c and
 * ui_custom_set_recall_slot 0x14b960c (the Q tile and Fn). */
typedef int copy_fn(unsigned int, unsigned int, unsigned int);
extern copy_fn custom_profile_copy __attribute__((long_call));
int rx_save_slot(int slot)
{
    int result;
    if (slot < 0 || slot >= 7) return -22;
    result = custom_profile_copy(8, (unsigned int)slot, 0);
    return result > 0 ? -5 : result;
}
X70_SHARED volatile int rx_recalled = -1;          /* the last C slot recalled (0..6), tests */
#ifndef XPP_RECIPES_FILES
static volatile int recall_posted;
/* ui task: a slot was recalled. The X70: a Q/Fn recall while trying ends the try and keeps the result; the loaded
 * recipe is the one pinned to that slot (none when the slot names no recipe on this card). */
static void recalled(void)
{
    const char *file;
    recall_posted = 0;
    if (rx_recalled < 0 || rx_recalled > 6) return;
    file = rx_pin_file(rx_recalled);
    rx_trying = -1;
    rx_isor_put(0);                             /* the X70: recalling a camera-resident slot ends ISO RECIPE */
    rx_loaded = file[0] && rx_state == RX_READY ? rx_find(file) : -1;
    rx_active = rx_recalled;
    loaded_changed();
    (void)xpp_menu_relabel(&recipes_list);
    xpp_menu_dynamic_refresh();
}
#endif
/* ui task, once after power on (or a card's first catalog): the stored loaded recipe is loaded again, as stock kept
 * its settings (the X70's resume_active). A recipe loaded meanwhile wins; a file no longer on the card leaves only
 * the C number. */
void rx_loaded_resume(void)
{
    int number, recipe;
    const char *file = rx_loaded_stored(&number);
    if (rx_loaded < 0 && rx_active < 0 && rx_state == RX_READY) {
        recipe = file[0] ? rx_find(file) : -1;
        if (recipe >= 0 || number) {
            rx_loaded = recipe;
            rx_active = number >= 1 && number <= 7 ? number - 1 : -1;
#ifdef XPP_RECIPES_EDITOR
            if (recipe >= 0) rx_active_look_for_recipe(recipe);
#endif
            loaded_changed();
            (void)xpp_menu_relabel(&recipes_list);
            xpp_menu_dynamic_refresh();
        }
    }
    rx_loaded_resume_state = 2;
}
#ifndef XPP_RECIPES_FILES
typedef void rx_stock_profile_copy_observer_fn(unsigned int, unsigned int, unsigned int);
int xpp_menu_stock_profile_copy_observe(rx_stock_profile_copy_observer_fn *observer) __attribute__((weak));
static void custom_profile_copy_observed(unsigned int src, unsigned int dst, unsigned int kind)
{
    if (kind == 0 && dst == 8 && src < 7) {     /* a recall: stock copy has completed on the ui task */
        rx_recalled = (int)src;
        if (!recall_posted) { recall_posted = 1; if (x70_menu_post(recalled) < 0) recall_posted = 0; }
    }
}
static void observe_custom_profile_copy(void)
{
    if (xpp_menu_stock_profile_copy_observe)
        (void)xpp_menu_stock_profile_copy_observe(custom_profile_copy_observed);
}
FM_ON(FM_BootScreenOn, observe_custom_profile_copy);

/* ---- RECIPES on Q and Fn (the X70's SELECT_RECIPE action, actions.def / menu.c recipes_recall) ----
 * An entry of lib/menu's Fn and Q value lists (no I.Q. row): C1-C7 and BASE, as the X70's recall. Assigned to an Fn
 * button it opens the chooser; on the Q screen the front command dial steps it. Each step previews without a question
 * (the X70's recipes_qfn_preview): the settings from before the first step are put back, then the recipe pinned to that
 * slot is applied (a slot whose recipe is not on this card: stock's own recall of the slot; BASE: nothing), and Q's top
 * bar names it. MENU/OK keeps it (the X70's recall commit: the recipe is the loaded one, a try ends); DISP/BACK returns
 * to the settings from before (stock's bank restore, then the engine's set of the value from the open, then our
 * snapshot through recipes_xpp_checkpoint). Stock's own SELECT CUSTOM SETTING tile and Fn stay as they are. */
static const char *const select_labels[8] = {"C1", "C2", "C3", "C4", "C5", "C6", "C7", "BASE"};
static int select_session, select_start;
static struct rx_snapshot select_snapshot;
X70_SHARED volatile unsigned int rx_select_steps[3];  /* tests: previews, cancels, commits */
static unsigned int select_get(void) { return rx_active >= 0 && rx_active < 7 ? (unsigned int)rx_active : 7u; }
static void select_set(unsigned int v)
{
    const char *file;
    int recipe;
    if (v > 7 || card_busy()) return;
    if (!select_session) {
        if (v == select_get()) return;
        select_start = (int)select_get();
        rx_snapshot_take(&select_snapshot);
        select_session = 1;
        rx_trying = -1;                         /* the X70: a Q/Fn recall ends a try and keeps it */
    }
    rx_snapshot_restore(&select_snapshot);
    ++rx_select_steps[0];
    if ((int)v != select_start) {
        rx_active = v < 7 ? (int)v : -1;
        file = v < 7 ? rx_pin_file((int)v) : "";
        recipe = file[0] && rx_state == RX_READY ? rx_find(file) : -1;
        if (recipe >= 0) {
            rx_loaded = recipe;
            (void)rx_apply(&rx_recipes[recipe]);
            rx_isor_apply(&rx_recipes[recipe]);
        } else if (v < 7) {                     /* a camera-resident slot without its recipe here: stock's recall */
            rx_loaded = -1;
            rx_isor_put(0);
            (void)custom_profile_copy(v, 8, 0);
        }
    }
    loaded_changed();
    (void)xpp_menu_relabel(&recipes_list);
}
XPP_MENU_ENTRY(recipes_select, .title = "RECIPES", .count = 8, .values = select_labels, .get = select_get, .set = select_set);
/* lib/menu's bank_snapshot hook, before stock's copy: 0 is a checkpoint (the menu opened, a MENU/OK kept a value): the
 * preview is kept; 1 is DISP/BACK's restore: stock puts its settings bank back, and the preview's other state (the
 * loaded recipe, the C number, ISO RECIPE, COLOR CHROME) goes back here. */
void recipes_xpp_checkpoint(unsigned int restore)
{
    if (!select_session) return;
    select_session = 0;
    if (restore == 1) {
        rx_loaded = select_snapshot.loaded;
        rx_active = select_snapshot.active;
        rx_isor_put(select_snapshot.isor);
        if (select_snapshot.chrome_effect >= 0) rx_chrome_set(select_snapshot.chrome_effect, select_snapshot.chrome_blue);
        if (RX_MIST_MOD) rx_effect_restore(FM_CUSTOM_MIST, select_snapshot.mist);
#ifndef XPP_RECIPES_FILES   /* with custom settings (X-T20), HALATION travels in FM_CustomValues */
        if (RX_HALO_MOD) rx_effect_restore(FM_CUSTOM_HALATION, select_snapshot.halo);
#endif
        if (RX_TONE_MOD) x70_tone_recipe_apply(select_snapshot.tone_effects, 0);
        ++rx_select_steps[1];
    } else ++rx_select_steps[2];
}
/* The menu closed with a preview open (Q left with Q, the Fn chooser with a half-press): kept, as the X70's accept. */
static void select_closed(void) { if (select_session) { select_session = 0; ++rx_select_steps[2]; } }
#else
/* The native SELECT CUSTOM SETTING operation is shared by I.Q., Q and Fn.
 * Only its stock copy call is replaced. Its caller keeps the selected-slot
 * byte and refreshes the REC parameters after this function returns. */
extern char custom_recall_copy_call[];
extern volatile unsigned char ui_mode;
static struct rx_snapshot select_snapshot;
static volatile int select_session, select_cancel_pending;
extern void FM_LutEngine_recallSlot(unsigned int slot) __attribute__((weak));
int rx_selection_pending(void) { return select_session || select_cancel_pending || rx_trying >= 0; }
static void select_cancel(void)
{
    if (!select_cancel_pending || ui_mode != 3u) return;
    select_cancel_pending = 0;
    rx_snapshot_restore(&select_snapshot);
    loaded_changed();
    (void)xpp_menu_relabel(&recipes_list);
    publish();
}

static void select_prepare_preview(int recipe)
{
    if (select_cancel_pending) select_cancel();
    if (!select_session) {
        /* Stock can preview an unpinned slot before the first recipe.
         * Its bank rollback cannot recover the opening recipe metadata. */
        rx_snapshot_take(&select_snapshot);
        select_session = 1;
    } else if (recipe || loaded_ok()) {
        rx_snapshot_restore(&select_snapshot);
    }
}

static int FM_Recipes_recallSlot(unsigned int src, unsigned int dst, unsigned int kind)
{
    const char *file;
    int recipe;
    if (ui_mode != 3u || src >= 7 || dst != 8 || kind != 0)
        return custom_profile_copy(src, dst, kind);
    file = rx_pin_file((int)src);
    recipe = file[0] && rx_state == RX_READY ? rx_find(file) : -1;
    select_prepare_preview(recipe >= 0);
    rx_trying = -1;
    rx_recalled = rx_active = (int)src;
    if (recipe >= 0) {
        rx_loaded = recipe;
        (void)rx_preview(&rx_recipes[recipe]);
#ifdef XPP_RECIPES_EDITOR
        rx_active_look_for_recipe(recipe);
#endif
        loaded_changed();
        (void)xpp_menu_relabel(&recipes_list);
        return 0;
    }
    rx_loaded = -1;
#ifdef XPP_RECIPES_EDITOR
    rx_active_look_clear();
#endif
#ifdef XPP_RECIPES_CARD_FILMS
    if (FM_filmClearChoice) FM_filmClearChoice();
#endif
    return custom_profile_copy(src, dst, kind);
}
X70MOD_RECORD(X70MOD_KIND_BL, &custom_recall_copy_call, &FM_Recipes_recallSlot,
              FM_STOCK_WORD(custom_recall_copy_call), "Custom setting recall");

/* The custom setting in use (0 is C1), or -1. */
int FM_Recipes_customSlot(void) { return rx_active >= 0 && rx_active < 7 ? rx_active : -1; }

/* custom-wb-shift: the slot's recipe brings its own WB shift, so the pair stored for the slot stays out. */
int FM_Recipes_recalledRecipe(void) { return ui_mode == 3u && rx_active >= 0 && rx_loaded >= 0; }

static void select_closed(void)
{
    if (ui_mode != 3u || !select_session) return;
    select_session = 0;
    if (loaded_ok()) {
        rx_commit_preview(&rx_recipes[rx_loaded]);
#ifdef XPP_RECIPES_EDITOR
        if (!rx_recipes[rx_loaded].lut)         /* else the recipe's own is on */
#endif
        if (FM_LutEngine_recallSlot) FM_LutEngine_recallSlot((unsigned int)rx_active);
    } else rx_isor_put(0);
    publish();
}
/* The menu goes on to another page with the slot that was chosen: it is kept now, not when the menu closes. */
void rx_selection_commit(void) { select_closed(); }
void recipes_xpp_checkpoint(unsigned int restore)
{
    if (!select_session) return;
    if (restore == 1) {
        select_session = 0;
        select_cancel_pending = 1;
        (void)x70_menu_post(select_cancel);
    } else if (restore == 0) select_closed();
}
#endif

#ifdef XPP_RECIPES_EDITOR
void rx_editor_loaded(int recipe)
{
    rx_loaded = recipe;
    rx_active = first_pin(recipe);
}

void rx_settings_edited(void)
{
    loaded_changed();
    (void)xpp_menu_relabel(&recipes_list);
}
#endif

/* Q's top bar (the X70's active_text, drawn by banner.c over the Q screen): "C2 Recipe Name", " *" when the current
 * settings differ from it; "C2" alone for a slot without its recipe here; nothing for BASE. */
static char q_header[RX_NAME + 8];
const char *rx_q_header(void)
{
    int n = 2, active = rx_active, loaded = rx_loaded;
    if (active < 0 || active > 6) return 0;
    q_header[0] = 'C';
    q_header[1] = (char)('1' + active);
    q_header[2] = 0;
    if (loaded >= 0 && loaded < rx_count) {
        q_header[n++] = ' ';
        copy_text(q_header + n, rx_recipes[loaded].name, RX_NAME);
        if (rx_changed_mask) strcat(q_header, " *");
    }
    return q_header;
}

/* ---- the neutral rule (, the X70's preview.c film_changed) ----
 * A film chosen by hand (the I.Q. FILM SIMULATION list, the Q menu: stock's own setp_apply_row, which lib/menu's
 * hook reports here) clears the recipe: the neutral look (rx_apply_neutral) and no recipe loaded. LEICA X included.
 * Every film change the mods make (a load, TRY/UNDO, PIN TO, film-sims' boot restore) goes through FM_ENTRY_ARGS_STOCK and
 * never reaches the hook, and a C1-C7 recall writes the slot through custom_profile_copy: that is the origin guard.
 * The same film again is no change; while trying the rule waits (the X70's). No timer: one post per hand change. */
X70_SHARED volatile unsigned int rx_film_clears;
static volatile int film_posted, film_before = -1;
X70_SHARED volatile unsigned int rx_film_checks;   /* tests: committed-change checks started */
static volatile unsigned int film_table;         /* the stock popup/list table open at the first apply: 0 when none is armed */
extern char menu_node[];
static void film_hand_changed(void)
{
#ifndef XPP_RECIPES_FILES
    int rc;
#endif
    film_posted = 0;
    if (rx_shot_window()) return;               /* a shot began after the post: film_poll posts again after it */
    film_table = 0;
    if (rx_trying >= 0 || rx_current_key(RX_FILM) == film_before) return;
#ifndef XPP_RECIPES_FILES
    rc = rx_apply_neutral();
    if (rc < 0) return;                          /* refused as a whole: nothing written (rx_neutral_refused) */
    ++rx_film_clears;
    rx_loaded = -1;
    rx_active = -1;                             /* the X70: BASE (recipes_select_base) */
    loaded_changed();
    if (rc) publish();
#else
    loaded_changed();
#endif
    (void)xpp_menu_relabel(&recipes_list);
    xpp_menu_dynamic_refresh();
    x70_menu_redraw();
}
/* ISO RECIPE ends when the ISO choice is changed by hand to another one (the X70's ui_save_record_mode_iso_code). */
static volatile int iso_posted;
static void iso_hand_changed(void) { iso_posted = 0; rx_isor_put(0); loaded_changed(); (void)xpp_menu_relabel(&recipes_list); }
/* lib/menu's setp_apply_row hook, before stock applies (the caller's task: the menu engine's ui task). */
void recipes_xpp_apply_seen(unsigned int property, unsigned int key)
{
#ifdef XPP_RECIPES_FILES
    if (ui_mode != 3u) return;
    if (property == XPP_SETP_CUSTOM_SELECT) {
        if (key == 7) {
            select_prepare_preview(1);
#ifdef XPP_RECIPES_CARD_FILMS
            if (FM_filmClearChoice) FM_filmClearChoice();
#endif
#ifdef XPP_RECIPES_EDITOR
            rx_active_look_clear();
#endif
            rx_loaded = rx_active = -1;
        }
        return;
    }
#endif
    if (property >= XPP_SETP_ISO && property <= XPP_SETP_ISO + 2u) {
        if (rx_isor_get() && !iso_posted && (int)key != rx_setting_key(property)) {
            iso_posted = 1;
            if (x70_menu_post(iso_hand_changed) < 0) iso_posted = 0;
        }
        return;
    }
    if (property < XPP_SETP_FILM_SIM || property > XPP_SETP_FILM_SIM + 2u || film_posted) return;   /* film, ACROS, MONO */
    /* The FILM SIMULATION popup applies each film as it scrolls: only the first apply records the film from before
     * the popup; the rule is checked when the popup is left (tick), so scrolling then CANCEL keeps the recipe. */
    if (film_table) return;
    film_before = rx_current_key(RX_FILM);
    film_table = *(volatile unsigned int *)menu_node | 1u;     /* | 1: armed even when the table reads 0 */
}
/* Timer task: the popup left (the open table changed, or the menu closed): post the committed check. */
static void film_poll(void)
{
    unsigned int armed = film_table;
    if (!armed || film_posted) return;
    if (READ(menu_open) && (*(volatile unsigned int *)menu_node | 1u) == armed) return;
    if (rx_shot_window()) return;               /* the popup closed by S1 (or a shot follows): after the shot */
    film_posted = 1;
    ++rx_film_checks;
    if (x70_menu_post(film_hand_changed) < 0) film_posted = 0;
}

/* ---- TRY: MENU asks KEEP or UNDO ----
 * The X70 asks over live view; this body has no live-view text layer, so MENU opens the menu where TRY left it (the
 * I.Q. list on RECIPES) and the question is opened at once (one injected OK on RECIPES, whose activate asks). */
static void try_menu_opened(void)
{
    if (rx_trying < 0 || !READ(menu_open) || xpp_menu_dynamic_open(0) >= 0) return;
    if (xpp_menu_cursor_item() == &recipes_list) (void)xpp_menu_post_key(1);
}

/* ---- catalog and settings changes ---- */

#ifdef XPP_RECIPES_FILES
/* A saved recipe's C slot while the card was busy at the save's landing (rx_catalog_ready); the timer posts the retry. */
static char pin_wait_file[sizeof rx_recipes[0].file];
static volatile int pin_wait_slot = -1, pin_posted;
static void pin_retry(void)
{
    int recipe, slot = pin_wait_slot;
    pin_posted = 0;
    if (slot < 0 || card_busy()) return;
    pin_wait_slot = -1;
    recipe = rx_find(pin_wait_file);
    if (recipe < 0) return;
    (void)pin_now(recipe, slot);
    if (recipe == rx_loaded) { rx_active = first_pin(recipe); loaded_changed(); }
}
#endif
#ifdef XPP_CONTROLS_DIAL_PAGE
void bindings_option_lists_changed(void) __attribute__((weak));
#endif
/* ui task: the catalog changed (read, saved, marks loaded). */
void rx_catalog_ready(void)
{
#ifdef XPP_CONTROLS_DIAL_PAGE
    if (bindings_option_lists_changed) bindings_option_lists_changed();
#endif
#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
    if (receive_save_queued && rx_save_result) {
        if (rx_save_result > 0 && rx_save_result <= rx_count && FM_ReceiveBySound_saved)
            FM_ReceiveBySound_saved();
        receive_save_queued = 0;
    }
#endif
    if (rx_save_result && pending_of >= 0) {      /* a SAVE CHANGES landed (or failed): the page shows the card again */
        if (rx_save_result > 0 && draft_saved) draft_drop();
        else draft_saved = 0;                   /* failed: the edits stay, SAVE CHANGES again */
        pending_of = -1;
    }
    if (rx_save_result == RX_DELETED) {
        queued_done(0);
        status(P_RECIPE, -1, "DELETED");
        rx_save_result = 0;
#ifdef XPP_RECIPES_FILES
        if (erase_hidden_pending) erase_hidden_pending = rx_request_delete(first_erasable_hidden()) >= 0;
#endif
    } else if (rx_save_result > 0 && rx_save_result <= rx_count) {
        queued_done(0);
#ifdef XPP_RECIPES_FILES
        if (save_pin >= 0) {
            /* The card is often still busy right after the save (the catalog marks, SETTINGS.JSN after the menu closed):
             * pin_now would refuse with BUSY and the new recipe would miss its C slot. The pin then waits for the card. */
            if (card_busy()) {
                strcpy(pin_wait_file, rx_recipes[rx_save_result - 1].file);
                pin_wait_slot = save_pin;
            } else (void)pin_now(rx_save_result - 1, save_pin);
            save_pin = -1;
        }
#endif
        /* A saved copy or new recipe is the loaded one (the X70 lands there); a page's SAVE CHANGES of a recipe that is
         * not loaded leaves the current settings and the loaded recipe alone (the X70's edit.c). */
        if (save_lands) { rx_loaded = rx_save_result - 1; rx_active = first_pin(rx_loaded); }
        save_lands = 1;
        rx_save_result = 0;
    } else if (rx_save_result < 0) {
        queued_done(1);
#ifdef XPP_RECIPES_FILES
        save_pin = -1;
        erase_hidden_pending = 0;
#endif
        save_lands = 1;
        rx_save_result = 0;
    }
    if (rx_deleted_index >= 0) {                  /* also a delete from an editor, which reports it itself */
        const int gone = rx_deleted_index;
        rx_deleted_index = -1;
        if (rx_loaded == gone) { rx_loaded = -1; rx_active = -1; }
        else if (rx_loaded > gone) --rx_loaded;
    }
    if (rx_reload_file[0]) { rx_loaded = rx_find(rx_reload_file); rx_reload_file[0] = 0; }
    if (pending_load[0]) { int i = rx_find(pending_load); pending_load[0] = 0; if (i >= 0) rx_loaded = i; }
    if (rx_loaded >= rx_count) rx_loaded = -1;
    if (rx_trying >= rx_count) rx_trying = -1;
    loaded_changed();
#ifdef XPP_RECIPES_PRESERVE_LITE
    (void)x70_menu_refresh_choices(&recipes_list);
#else
    (void)xpp_menu_relabel(&recipes_list);
#endif
    /* RECIPES opened while the card was read (READING CARD): its groups appear in place. Opened deeper, the pages stay
     * as they are until RECIPES opens again (the X70's groups also move only when RECIPES is listed again). */
    if (xpp_menu_dynamic_rebuild(P_LIST)) x70_menu_redraw();
#ifdef XPP_RECIPES_FILES
    if (shortcut && xpp_menu_dynamic_open(0) == P_GROUP) {
        shortcut_members();
        if (xpp_menu_dynamic_rebuild(P_GROUP)) x70_menu_redraw();
    }
#endif
    xpp_menu_dynamic_refresh();
}

/* ui task: the settings may have changed (a hand change, a popup closed): the `*`, the RECIPES row, the open page. */
static volatile int poll_posted;
static char shown_main[MAIN_NAME_MAX + 2];
static unsigned int shown_mask = ~0u;
void rx_poll(void)
{
    const char *main;
    poll_posted = 0;
    loaded_changed();
    main = main_text(&recipes_list, 0);
    if (strcmp(main, shown_main) || rx_changed_mask != shown_mask) {
        copy_text(shown_main, main, sizeof shown_main);
        shown_mask = rx_changed_mask;
        (void)xpp_menu_relabel(&recipes_list);
        xpp_menu_dynamic_refresh();
        x70_menu_redraw();
    }
}

/* Timer task: post a poll when something the menu shows may have changed, while the menu is open. Reads only, and
 * nothing at all while no menu is open (house rule: idle features free their ticks). */
extern const unsigned char input_settings[];
extern volatile unsigned char menu_open;
static struct x70_timer timer;
static unsigned int last_print;
static unsigned int fingerprint(void)
{
    unsigned int sum = 0, i;
    int e = -1, b = -1;
    for (i = 0; i < 0x600; ++i) sum = (sum << 1 | sum >> 31) + input_settings[i];
    (void)rx_chrome_get(&e, &b);
#ifndef XPP_RECIPES_FILES
    /* The mod effects a recipe sets that live outside the stock bytes: a change of either posts the poll too. */
    if (RX_MIST_MOD) sum += rx_effect_snapshot(FM_CUSTOM_MIST) * 0x85ebca6bu;
    if (RX_HALO_MOD) sum += rx_effect_snapshot(FM_CUSTOM_HALATION) * 0xc2b2ae35u;
#endif
    return sum + (unsigned int)(e * 3 + b) * 0x9e3779b9u + (unsigned int)rx_generation * 7u +
        (unsigned int)rx_loaded * 131u + (unsigned int)rx_trying * 17u;
}
static unsigned char was_open;
#ifdef XPP_RECIPES_FILES
static void update_after_menu(void)
{
    if (READ(menu_open) || !rx_auto_update() || !loaded_ok() || rx_selection_pending()) return;
    const struct rx_recipe *recipe = &rx_recipes[rx_loaded];
    if (!recipe->credited && !recipe->protected_file &&
        (rx_changes(recipe) & ~RX_ISO_FIELDS) != 0)
        (void)save_current(rx_loaded, P_LIST, L_AUTO_UPDATE);
}
#endif

static void tick(void)
{
    unsigned int print;
    int open = READ(menu_open);
    film_poll();
    rx_isor_tick();
#ifdef XPP_RECIPES_FILES
    if (select_cancel_pending && !xpp_menu_post_pending(select_cancel)) (void)x70_menu_post(select_cancel);
#endif
    if (!open && was_open) {
        (void)x70_menu_post(select_closed);
#ifdef XPP_RECIPES_FILES
        if (rx_auto_update()) (void)x70_menu_post(update_after_menu);
#endif
    }
    if (open && !was_open && rx_trying >= 0) (void)x70_menu_post(try_menu_opened);   /* MENU while trying */
    was_open = (unsigned char)open;
#ifdef XPP_RECIPES_FILES
    if (pin_wait_slot >= 0 && !pin_posted && !card_busy()) {
        pin_posted = 1;
        if (x70_menu_post(pin_retry) < 0) pin_posted = 0;
    }
#endif
    if (!open) return;
    print = fingerprint();
    if (print == last_print || poll_posted) return;
    last_print = print;
    poll_posted = 1;
    if (x70_menu_post(rx_poll) < 0) poll_posted = 0;
}
static void start(void)
{
    (void)x70_timer_start(&timer, X70_TIMER_PERIODIC, 250, tick);
}
X70_INIT_LATE(start);
#endif
