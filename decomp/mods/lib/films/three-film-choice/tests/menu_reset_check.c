/* The X-S10's FILM SIMULATION choice (lib/films/picker/xpp/choice.c, stock_rows.c) when stock resets its menus
 * (menu-stock-choices' xpp/menu_reset.c): STILL MENU RESET takes an added film or a card film back, from the camera and
 * from the card, at every mode dial position, and the added rows with it; MOVIE MENU RESET and SET-UP RESET leave them
 * alone. A choice of a setting stock lists in another menu stays. The settings SET-UP RESET puts back are saved while
 * START is up. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define XPP_DECLARED_TEXT_BIAS 0u         /* no text is drawn here */
#include "fm_hook.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "fm_film_still.h"
#include "fm_film_engine.h"
#include "fm_films.h"

/* The declarations without their 32-bit words, and the rows in a section whose ends the linker names. */
#ifdef __APPLE__
#define STOCK_ROWS_SECTION "__DATA,stock_rows"
extern const struct xpp_menu_stock_rows __xpp_stock_rows_start[] __asm__("section$start$__DATA$stock_rows");
extern const struct xpp_menu_stock_rows __xpp_stock_rows_end[] __asm__("section$end$__DATA$stock_rows");
#else
#define STOCK_ROWS_SECTION "stock_rows"
#define __xpp_stock_rows_start __start_stock_rows
#define __xpp_stock_rows_end __stop_stock_rows
#endif
#undef XPP_MENU_STOCK_ROWS
#define XPP_MENU_STOCK_ROWS(name, list, first, like_keys, row_labels, ...) \
    extern const struct xpp_stock_binding xpp_stock_list_##list; \
    __attribute__((used, section(STOCK_ROWS_SECTION), no_sanitize("address"))) \
    const struct xpp_menu_stock_rows name = { &xpp_stock_list_##list, (first), \
        sizeof(like_keys) / sizeof((like_keys)[0]), (like_keys), (row_labels), ##__VA_ARGS__ }
#undef X70_STOCK_CHOICE
#define X70_STOCK_CHOICE(name, setting_id, first, persistent_key, names, ...) \
    static const struct x70_persistent_stock_choice name = { .setting = (setting_id), .first_key = (first), \
        .key_count = sizeof(names) / sizeof((names)[0]), .settings_key = (persistent_key), .value_names = (names), \
        __VA_ARGS__ }; \
    static int name##_register(void) { x70_stock_choices[0] = &name; return 0; }
const struct x70_persistent_stock_choice *x70_stock_choices[XPP_STOCK_CHOICES];

#include "../../picker/xpp/choice.c"
#undef FIRST
#undef FILM
#include "../../../menu-stock-choices/stock_rows.c"
#include "../../../menu-stock-choices/xpp/menu_reset.c"

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { ASTIA = 2, REALA = FILM_BODY_FIRST + 1, CARD = FILM_BODY_FIRST + FILM_BODY_COUNT, CARD_FILE = 201 };

const struct xt4_film_recipe xt4_film_recipes[XT4_FILM_COUNT];
const struct xpp_menu_stock_label film_labels[KEYS];
film_body_recipe film_card_recipes[FILM_BODY_CARDS];
volatile unsigned int film_card_shown;
unsigned char film_card_ids[FILM_BODY_CARDS] = { CARD_FILE };
static unsigned int card_files;             /* 1: the card holds film file 201 (cards.c) */
unsigned int FM_filmCardCount(void) { return card_files; }
int FM_filmCardSlot(unsigned int id) { return card_files && id == CARD_FILE ? 0 : -1; }
static const struct xpp_stock_row stock_films[] = { { PROVIA, 0 }, { ASTIA, 0 } };
static const struct xpp_stock_list film_list[] = { { .stock_rows = stock_films, .stock_count = 2 } };
const struct xpp_stock_binding xpp_stock_list_film_simulation = { FILM_BODY_PROPERTY, film_list, .list_count = 1 };
const struct xpp_stock_binding __xpp_stock_lists_start[1], __xpp_stock_lists_end[1];
volatile unsigned char ui_mode = MODE_REC;
char menu_node[4], menu_row_info_shown_return[1], menu_list_cursor_shown_return[1];

static unsigned int film[2], dial, refreshed, saves, resets;    /* stock's film of M and of AUTO */
static unsigned int row_resets, set_up_resets, elsewhere_clears;
static bool save_pending, timer_refused;
static void (*timer)(void);
static char saved[32];

unsigned int stock_setp_effective_get_hook(unsigned int setting) { CHECK(setting == FILM_BODY_PROPERTY); return film[dial]; }
unsigned int stock_setp_apply_row_hook(unsigned int setting, unsigned int key) { (void)setting; return film[dial] = key; }
void FM_FilmXp4_rebuildLive(unsigned int key) { (void)key; ++refreshed; }
void film_user_publish(void) {}
const char *FM_filmCardName(unsigned int id) { (void)id; return 0; }
const char *FM_filmCardFile(unsigned int id) { (void)id; return 0; }
static void still_next(const struct FM_FilmStillNext *next) { (void)next; }
FM_ON(FM_FilmStillNext, still_next);
static void live_developing(const struct FM_FilmLiveDeveloping *live) { (void)live; }
FM_ON(FM_FilmLiveDeveloping, live_developing);
static void live_grade(const struct FM_FilmLiveGradeAsked *asked) { (void)asked; }
FM_ON(FM_FilmLiveGradeAsked, live_grade);
static void mode_changed(const struct FM_FilmMovieModeChanged *change) { (void)change; }
FM_ON(FM_FilmMovieModeChanged, mode_changed);
static void movie_request_changed(void) {}
FM_ON(FM_FilmMovieRequestChanged, movie_request_changed);

const struct x70_persistent_stock_choice *x70_stock_choice_of(unsigned int setting)
{ return x70_stock_choices[0] && x70_stock_choices[0]->setting == setting ? x70_stock_choices[0] : 0; }
unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *choice)
{ return choice->remembered(choice->context); }
void xpp_menu_stock_restore_shown(unsigned int setting, unsigned int from, unsigned int to)
{ (void)setting; (void)from; (void)to; }
void x70_stock_choice_changed(unsigned int setting)
{
    unsigned int key = x70_stock_choice_remembered(x70_stock_choice_of(setting));
    ++saves;
    strcpy(saved, key == X70_MOD_VALUE_NONE ? "" : FM_filmEncodeChoice(key));
}

/* The engine (menu/xpp/tests/host/still_rows_check.c has its own part). */
void xpp_menu_still_rows_reset(void) { ++row_resets; }
void xpp_menu_set_up_rows_reset(void) { CHECK(resets == ++set_up_resets && !x70_settings_power_window); } /* after stock */
int xpp_menu_still_setting(unsigned int property) { return property == FILM_BODY_PROPERTY; }

/* A mod's key of a SET UP setting. */
enum { SET_UP_PROPERTY = 0x1b8 };
static unsigned int elsewhere_now(void *context) { (void)context; return 9; }
static void elsewhere_clear(void *context, unsigned int key) { (void)context; (void)key; ++elsewhere_clears; }
static const struct x70_persistent_stock_choice elsewhere = { .setting = SET_UP_PROPERTY, .first_key = 9, .key_count = 1,
    .settings_key = "elsewhere", .current = elsewhere_now, .remembered = elsewhere_now, .clear = elsewhere_clear };

/* A film picked in the list and kept with MENU/OK. */
static void choose(unsigned int key)
{
    unsigned int args[2] = { FILM_BODY_PROPERTY, key };
    if (!xpp_menu_stock_apply(args)) film[dial] = key;
    xpp_menu_stock_kept();
}

/* Stock's routine writes both films; the mod is told after it. */
void stock_ui_menu_settings_reset_hook(unsigned int menu)
{
    ++resets;
    if (menu == FM_STOCK_MENU_STILL) film[0] = film[1] = PROVIA;
}

void stock_ui_setup_settings_reset_hook(void) { ++resets; }

/* lib/settings and the stock software timer. */
volatile int x70_settings_power_window;
bool FM_NativeSettingsSavePending(void) { return save_pending; }
int x70_timer_start(struct x70_timer *t, unsigned int id, unsigned int ms, void (*callback)(void))
{
    CHECK(id == X70_TIMER_PERIODIC && ms == SAVE_POLL_MS && !timer);
    if (timer_refused) return -1;
    t->running = 1;
    timer = callback;
    return 0;
}
int x70_timer_stop(struct x70_timer *t) { CHECK(t->running && timer); t->running = 0; timer = 0; return 0; }

static void set_up_reset(bool pending)
{
    save_pending = pending;
    CHECK(ui_setup_settings_reset_hook((unsigned int[4]){0}) == 1);
}

/* The settings that went back are saved while START is up. */
static void check_save_window(void)
{
    unsigned int polls;
    set_up_reset(false);                                    /* nothing to save, or no SD card: no window */
    CHECK(!x70_settings_power_window && !timer);

    set_up_reset(true);
    CHECK(x70_settings_power_window && timer);
    timer();
    CHECK(x70_settings_power_window && timer);
    save_pending = false;                                   /* written, or failed */
    timer();
    CHECK(!x70_settings_power_window && !timer);

    set_up_reset(true);                                     /* a save that cannot run: closed after two seconds */
    for (polls = 0; timer; ++polls) { CHECK(x70_settings_power_window && polls < 100); timer(); }
    CHECK(polls * SAVE_POLL_MS == 2000 && !x70_settings_power_window && save_pending);

    timer_refused = true;
    set_up_reset(true);
    CHECK(!x70_settings_power_window && !timer);
    timer_refused = false;

    x70_settings_power_window = 1;                          /* another mod's: left as it is */
    save_pending = true;
    save_now();
    CHECK(x70_settings_power_window && !timer);
    x70_settings_power_window = 0;
    save_pending = false;
    resets = set_up_resets = 0;
}

static void menu_reset(unsigned int menu)
{
    unsigned int args[4] = { menu }, before = resets;
    CHECK(ui_menu_settings_reset_hook(args) == 1 && resets == before + 1);
}

int main(void)
{
    film_register_builtin();
    CHECK(film_choice_status == 0);
    _Static_assert(XPP_STOCK_CHOICES > 1, "room for the second choice");
    ready = 1;
    xpp_menu_stock_kept();
    check_save_window();

    choose(REALA);
    CHECK(film_choice_key == REALA && !strcmp(saved, "reala_ace"));
    CHECK(ui_setup_settings_reset_hook((unsigned int[4]){0}) == 1 && resets == 1 && set_up_resets == 1);
    CHECK(film_choice_key == REALA && FM_filmCurrentKey() == REALA && !strcmp(saved, "reala_ace") && !row_resets);
    menu_reset(FM_STOCK_MENU_MOVIE);
    CHECK(film_choice_key == REALA && FM_filmCurrentKey() == REALA && !strcmp(saved, "reala_ace"));
    CHECK(!row_resets);

    refreshed = 0;
    x70_stock_choices[1] = &elsewhere;
    menu_reset(FM_STOCK_MENU_STILL);
    x70_stock_choices[1] = 0;
    CHECK(row_resets == 1 && !elsewhere_clears);
    CHECK(film_choice_key == 0 && FM_filmCurrentKey() == -1 && !saved[0]);
    CHECK(refreshed == 1);      /* stock's PROVIA did not change, so nothing else rebuilds the picture */
    xpp_menu_stock_kept();
    CHECK(film_choice_key == 0 && !saved[0]);

    /* Reset at AUTO, whose own film was ASTIA while REALA ACE was chosen at M. */
    choose(REALA);
    dial = 1;
    film[1] = ASTIA;
    xpp_menu_stock_kept();
    CHECK(film_choice_key == REALA && FM_filmCurrentKey() == -1 && !strcmp(saved, "reala_ace"));
    menu_reset(FM_STOCK_MENU_STILL);
    CHECK(film_choice_key == 0 && !saved[0]);
    choose(ASTIA);              /* a stock film kept next does not bring the film back */
    dial = 0;
    xpp_menu_stock_kept();
    CHECK(film_choice_key == 0 && FM_filmCurrentKey() == -1 && !saved[0]);

    /* DISP/BACK after the reset keeps it. */
    choose(REALA);
    menu_reset(FM_STOCK_MENU_STILL);
    xpp_menu_stock_checkpoint(1);
    CHECK(film_choice_key == 0 && !saved[0]);

    /* The rest of an apply made outside the hook writes stock's own film and leaves the choice alone. */
    choose(REALA);
    film[0] = ASTIA;
    xpp_menu_stock_forwarded(FILM_BODY_PROPERTY, PROVIA);
    CHECK(film[0] == PROVIA && film_choice_key == REALA && !strcmp(saved, "reala_ace"));

    /* A card film stands on PROVIA too, and is kept by its file number. */
    card_files = film_card_shown = 1;
    CHECK(FM_filmShowChoices(FILM_BODY_COUNT + 1) >= 0);
    choose(CARD);
    CHECK(film_choice_key == CARD && FM_filmCurrentKey() == CARD && !strcmp(saved, "card_201"));
    menu_reset(FM_STOCK_MENU_MOVIE);
    CHECK(FM_filmCurrentKey() == CARD && !strcmp(saved, "card_201"));
    menu_reset(FM_STOCK_MENU_STILL);
    CHECK(film_choice_key == 0 && FM_filmCurrentKey() == -1 && !saved[0]);
    xpp_menu_stock_kept();
    CHECK(FM_filmCurrentKey() == -1 && !saved[0]);

    /* Reset while its file is missing: the film does not come back with the file. */
    choose(CARD);
    card_files = film_card_shown = 0;
    menu_reset(FM_STOCK_MENU_STILL);
    card_files = film_card_shown = 1;
    CHECK(FM_filmCurrentKey() == -1 && !saved[0]);
    CHECK(xpp_menu_stock_status == 0);
    return 0;
}
