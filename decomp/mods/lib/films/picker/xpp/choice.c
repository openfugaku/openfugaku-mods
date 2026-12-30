/* lib/films: the added films as a FILM SIMULATION stock choice (README.md), shared by the
 * bodies that select films this way. The body's film_body.h gives the property, the first
 * extra key, the added films and the recipe type.
 *
 * Each added film (the body's recipes) is an extra key of the FILM SIMULATION property, from
 * FILM_BODY_FIRST, standing on PROVIA (lib/menu-stock-choices and its film binding): the I.Q.
 * picker, the Fn chooser and the Q list offer it, the stock setting keeps PROVIA, and
 * FUJIMOD/SETTINGS.JSN keeps the film by its stable name. No film value reaches a settings
 * bank, a custom slot or flash, so no exception is needed (film-sims-x100f's stored values need
 * one).
 *
 * Processing (the body's lib/films/<body> hooks): a build whose stored film is PROVIA (stored
 * value 0, conversion row 0) while a film is selected takes the film's recipe. The stock film
 * underneath decides, as the choice's current() does: another stock film, a recalled custom
 * setting with another film or a stock row picked over the film all leave stock processing.
 *
 * Card films (cards.c) are the keys after the added films, one per loaded film in slot order
 * (film_users' ID order). SETTINGS.JSN uses the file number (card_200 through
 * card_215) and still reads the old slot names. A restored file number stays
 * pending until the film publishes and uses PROVIA while the film is missing.
 *
 * film_register_builtin (the shared film-sims mod's FM_BootSettings) and film_register_cards
 * (card-films') enroll the choice once; card films need the added films' rows before theirs,
 * so card-films registers both. */
#include <string.h>
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "fm_film_queries.h"
#include "film_sims.h"
#include "fm_film_xpp_choices.h"
#include "fm_films.h"
#include "fm_film_names.h"
#include "fm_film_list_rows.h"
#include "target/fm_film_look.h"
#ifdef XPP_FILM_CARD_SNAPSHOTS
#include "fm_film_xpp.h"
#endif

FM_EVENT_DEFINE(FM_LutFilmAsked);
FM_EVENT_DEFINE(FM_FilmConversionAsked);

#ifdef XPP_FILM_STOCK_EDITOR
extern int xpp_film_stock_context(void);
#endif

/* Tries for a catalog copy: many on a body whose build latches it once, one where stock builds again. */
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
#define SNAPSHOT_TRIES 1
#else
#define SNAPSHOT_TRIES 64
#endif

#define FILM FILM_BODY_PROPERTY
#define PROVIA 0u               /* its menu key and its stored value */
#define FIRST FILM_BODY_FIRST

X70_SHARED volatile unsigned int film_builtin_enabled, film_cards_enabled;
/* Enrollment result (0 enrolled), -2 before film_register_builtin. */
X70_SHARED volatile int film_choice_status = -2;
/* Last applied picker key, or 0. A selected SD card film is resolved again
 * from its file number when a profile or a menu reads the selection. */
X70_SHARED volatile unsigned int film_choice_key;

#define CARDS FILM_CHOICE_CARD_FIRST
#define KEYS FILM_CHOICE_COUNT

extern void FM_filmBracketRegister(void) __attribute__((weak));
extern int FM_filmBracketShow(unsigned int count) __attribute__((weak));
#if FILM_BODY_CARDS
extern film_body_recipe film_card_recipes[FILM_BODY_CARDS];   /* cards.c */
extern unsigned char film_card_ids[FILM_BODY_CARDS] __attribute__((weak));
extern unsigned int FM_filmCardCount(void) __attribute__((weak));
extern int FM_filmCardSlot(unsigned int id) __attribute__((weak));
#endif
static X70_SHARED volatile unsigned int selected_card_id;
#ifdef XPP_FILM_CARD_SNAPSHOTS
static X70_SHARED unsigned int selected_identity;
#endif

static int added(unsigned int key) { return key >= FIRST && key < CARDS; }

#ifdef FILM_BODY_SET_OF
/* Bit s: set s of the added films is enabled. Set 0 is film-sims' (film_builtin_enabled says whether it runs); a later
 * set is enabled by its own mod (film_register_set), so a build without that mod never offers its films. */
X70_SHARED volatile unsigned int film_sets_enabled = 1;
static int set_enabled(unsigned int key) { return film_sets_enabled >> FILM_BODY_SET_OF(key - FIRST) & 1u; }
/* The rows shown: the added films through the last enabled set (the sets follow each other in key order). */
static unsigned int added_shown(void)
{
    unsigned int n = FILM_BODY_COUNT;
    while (n && !(film_sets_enabled >> FILM_BODY_SET_OF(n - 1) & 1u)) --n;
    return n;
}
#else
static int set_enabled(unsigned int key) { (void)key; return 1; }
static unsigned int added_shown(void) { return FILM_BODY_COUNT; }
#endif

int FM_filmAddedEnabled(unsigned int key)
{
    return added(key) && film_builtin_enabled && set_enabled(key);
}
static int card(unsigned int key) { return key >= CARDS && key < FIRST + KEYS; }
static int card_id(unsigned int id)
{
    return FILM_BODY_CARDS && id >= FILM_USER_FIRST && id <= FILM_USER_LAST;
}

#if FILM_BODY_CARDS
static unsigned int card_count(void) { return FM_filmCardCount ? FM_filmCardCount() : 0; }
int FM_filmCardIdForKey(unsigned int key)
{
    return card(key) && key - CARDS < card_count() ? film_card_ids[key - CARDS] : -1;
}

int FM_filmCardKeyForId(unsigned int id)
{
    int slot = FM_filmCardSlot ? FM_filmCardSlot(id) : -1;
    return slot < 0 ? -1 : (int)CARDS + slot;
}
#else
int FM_filmCardIdForKey(unsigned int key) { (void)key; return -1; }
int FM_filmCardKeyForId(unsigned int id) { (void)id; return -1; }
#endif

int FM_filmIdForKey(unsigned int key)
{
#ifdef FILM_BODY_BUILTINS
#define FILM_ID_ENTRY(index, id, name) { index, id },
    static const unsigned int ids[][2] = { FILM_BODY_BUILTINS(FILM_ID_ENTRY) };
#undef FILM_ID_ENTRY
    unsigned int i;
    if (!added(key)) return -1;
    for (i = 0; i < sizeof ids / sizeof ids[0]; ++i)
        if (ids[i][0] == key - FIRST) return (int)ids[i][1];
#else
    (void)key;
#endif
    return -1;
}

int FM_filmKeyForId(unsigned int id)
{
#ifdef FILM_BODY_BUILTINS
#define FILM_ID_ENTRY(index, film_id, name) { film_id, index },
    static const unsigned int ids[][2] = { FILM_BODY_BUILTINS(FILM_ID_ENTRY) };
#undef FILM_ID_ENTRY
    unsigned int i;
    for (i = 0; i < sizeof ids / sizeof ids[0]; ++i)
        if (ids[i][0] == id) return (int)FIRST + (int)ids[i][1];
#else
    (void)id;
#endif
    return -1;
}

unsigned int FM_filmChoiceIdentity(unsigned int key)
{
    return card(key) ? (unsigned int)FM_filmCardIdForKey(key) : key;
}

unsigned int FM_filmChoiceKey(unsigned int identity)
{
    return card_id(identity) ? (unsigned int)FM_filmCardKeyForId(identity) : identity;
}

unsigned int FM_filmPublishedKey(unsigned int key)
{
    if (added(key) && !set_enabled(key)) return X70_MOD_VALUE_NONE;     /* a set whose mod is not in this build */
#if FILM_BODY_CARDS
    if (card(key) && (key - CARDS >= film_card_shown || key - CARDS >= card_count()))
        return X70_MOD_VALUE_NONE;
#endif
    return key;
}

static unsigned int selected_key(void)
{
    unsigned int id = selected_card_id;
    return id ? FM_filmChoiceKey(id) : film_choice_key;
}

/* The chosen film's picker key, whatever stock's film is. The menu reader searches only the published rows. */
static unsigned int chosen(void)
{
    unsigned int key = selected_key();
    return added(key) || card(key) ? FM_filmPublishedKey(key) : X70_MOD_VALUE_NONE;
}

#ifdef FILM_BODY_POSITION_FILMS
/* Whether the dial position in use holds PROVIA, as the choice last read it: at each of stock's reads of the film
 * (current()) and when a film is applied. A build's stored film does not tell: stock builds a position's own
 * automatic film as PROVIA. The builds run on their own tasks and read this, not stock's reader. */
static volatile unsigned char position_provia;
#endif

static unsigned int stock_provia(void)
{
    unsigned int provia = x70_settings_current_stock(FILM) == PROVIA;
#ifdef FILM_BODY_POSITION_FILMS
    position_provia = (unsigned char)provia;
#endif
    return provia;
}

#if !defined(XPP_FILM_XE3_PROFILE_OWNERS) || defined(XPP_STILL_CAPTURE_FILM_OFFSET)
/* The chosen key for a build whose stored film is PROVIA: none where the position's own film is not PROVIA. */
static unsigned int build_key(void)
{
#ifdef FILM_BODY_POSITION_FILMS
    if (!position_provia) return 0;
#endif
    return selected_key();
}
#endif

static unsigned int current(void *unused)
{
    (void)unused;
    return stock_provia() ? chosen() : X70_MOD_VALUE_NONE;
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
static unsigned int remembered(void *unused)
{
    unsigned int identity = __atomic_load_n(&selected_identity, __ATOMIC_ACQUIRE);
    return card_id(identity) && x70_settings_current_stock(FILM) == PROVIA ? identity : current(unused);
}
#define FILM_REMEMBERED remembered
#elif defined(FILM_BODY_POSITION_FILMS)
/* Stock keeps a film for each group of mode dial positions, and FILM_BODY_PROPERTY reads the one of the position
 * in use. Where a film was chosen stock's film stays PROVIA while the dial is elsewhere, as a stock film chosen
 * there would stay. So the chosen film is what is remembered, and saved to the card, at every position, while
 * current() answers none where the position's own film is not PROVIA: a dial turn changes nothing that is saved,
 * and the film is in use again where stock's film is PROVIA. lib/menu-stock-choices puts a remembered film that
 * is not current back when a stock film is kept at such a position (its checkpoint). */
static unsigned int remembered(void *unused)
{
    (void)unused;
    return chosen();
}
#define FILM_REMEMBERED remembered
#else
#define FILM_REMEMBERED 0
#endif

static void record_selection(unsigned int key, unsigned int id)
{
    film_choice_key = key;
    selected_card_id = id;
#ifdef XPP_FILM_CARD_SNAPSHOTS
    __atomic_store_n(&selected_identity, id ? id : key, __ATOMIC_RELEASE);
#endif
}

static void select_card(unsigned int id)
{
    int key = FM_filmCardKeyForId(id);
    record_selection(key < 0 ? 0 : (unsigned int)key, id);
}

#ifdef XPP_FILM_CARD_SNAPSHOTS
void FM_filmCardCatalogChanged(void)
{
    unsigned int identity = __atomic_load_n(&selected_identity, __ATOMIC_ACQUIRE);
    if (card_id(identity)) {
        int key = FM_filmCardKeyForId(identity);
        film_choice_key = key < 0 ? 0 : (unsigned int)key;
    }
}

#endif

static void apply(void *unused, unsigned int key)
{
    int id;
    (void)unused;
    /* The native apply can wake the live service on another core. */
    if (card_id(key)) select_card(key);             /* restored file identity */
    else if (added(key) || card(key)) {
        id = FM_filmCardIdForKey(key);
#ifdef XPP_FILM_CARD_SNAPSHOTS
        if (card(key) && id < 0) return;
#endif
        record_selection(key, id < 0 ? 0 : (unsigned int)id);
    } else return;
    x70_settings_apply_stock(FILM, PROVIA);
#ifdef FILM_BODY_POSITION_FILMS
    (void)stock_provia();       /* a film put back where the position's own film is not PROVIA is not in use */
#endif
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
#ifdef XPP_FILM_CARD_SNAPSHOTS
    unsigned int identity = __atomic_load_n(&selected_identity, __ATOMIC_ACQUIRE);
    /* The stock picker reapplies the already displayed PROVIA on close.
     * While a saved card film is unavailable, keep that dormant choice. */
    if (key == PROVIA && card_id(identity) && FM_filmCardKeyForId(identity) < 0)
        return;
#else
    (void)key;
#endif
    record_selection(0, 0);
}

const unsigned int film_choice_likes[KEYS] = { [0 ... KEYS - 1] = PROVIA };
XPP_MENU_STOCK_ROWS(film_rows, film_simulation, FIRST, film_choice_likes, film_labels,
    .refresh = FILM_BODY_REFRESH);

const char *const film_choice_names[KEYS] = {
#ifdef FILM_BODY_NAMES
    FILM_BODY_NAMES,
#else
    FILM_BODY_BUILTINS(FILM_BODY_NAME)
#endif
#if FILM_BODY_CARDS
    "card_1", "card_2", "card_3", "card_4", "card_5", "card_6", "card_7", "card_8", "card_9", "card_10"
#endif
};
X70_STOCK_CHOICE(film_choice, FILM, FIRST, "film_simulation", film_choice_names,
    .current = current, .apply = apply, .clear = clear, .remembered = FILM_REMEMBERED);

/* Shared by the ordinary and bracket film settings. */
#define CARD_NAME(id) "card_" #id
static const char *const card_names[] = {
    CARD_NAME(200), CARD_NAME(201), CARD_NAME(202), CARD_NAME(203),
    CARD_NAME(204), CARD_NAME(205), CARD_NAME(206), CARD_NAME(207),
    CARD_NAME(208), CARD_NAME(209), CARD_NAME(210), CARD_NAME(211),
    CARD_NAME(212), CARD_NAME(213), CARD_NAME(214), CARD_NAME(215)
};
#undef CARD_NAME
_Static_assert(sizeof card_names / sizeof card_names[0] == FILM_USER_LAST - FILM_USER_FIRST + 1,
               "Choice names must cover all SD card film IDs");

const char *FM_filmEncodeChoice(unsigned int key)
{
    unsigned int identity = card_id(key) ? key : FM_filmChoiceIdentity(key);
    if (card_id(identity)) return card_names[identity - FILM_USER_FIRST];
    return added(identity) ? film_choice_names[identity - FIRST] : 0;
}

unsigned int FM_filmDecodeChoice(const char *name)
{
    for (unsigned int i = 0; i < FILM_BODY_COUNT; ++i)
        if (!strcmp(name, film_choice_names[i])) return FIRST + i;
    for (unsigned int i = 0; FILM_BODY_CARDS && i < sizeof card_names / sizeof card_names[0]; ++i)
        if (!strcmp(name, card_names[i])) return FILM_USER_FIRST + i;
    return X70_MOD_VALUE_NONE;
}

unsigned int FM_filmDecodeStillChoice(const char *name)
{
    unsigned int identity = FM_filmDecodeChoice(name);
    if (identity != X70_MOD_VALUE_NONE) return identity;
    /* Older ordinary film settings used picker positions for SD card films. */
    for (unsigned int i = FILM_BODY_COUNT; i < KEYS; ++i)
        if (!strcmp(name, film_choice_names[i])) return FIRST + i;
    return X70_MOD_VALUE_NONE;
}

int FM_filmShowChoices(unsigned int count)
{
    if (xpp_menu_stock_show(FILM, count) < 0) return -1;
    return FM_filmBracketShow ? FM_filmBracketShow(count) : 0;
}

/* Once, whichever mod registers first: the card rows start hidden. */
static void enroll(void)
{
    if (film_choice_status != -2) return;
    film_choice_status = film_choice_register();
#ifdef FILM_BODY_POSITION_FILMS
    xpp_menu_stock_positions(FILM);
#endif
    if (FM_filmBracketRegister) FM_filmBracketRegister();
    FM_filmShowChoices(added_shown());
}

void film_register_builtin(void)
{
    film_builtin_enabled = 1;
    enroll();
    FM_Films_publish();
}

void film_offer_builtin(int offered)
{
    film_builtin_enabled = offered != 0;
    film_user_publish();
}

#ifdef FILM_BODY_SET_OF
/* A later set's mod, at boot: its rows join the lists. Before film-sims' film_register_builtin, enroll() shows them;
 * after it, they are shown here. Without film-sims (no enroll) they never show. */
void film_register_set(unsigned int set)
{
    if (!set || set >= FILM_BODY_SETS) return;
    film_sets_enabled |= 1u << set;
    if (film_choice_status != -2) FM_filmShowChoices(added_shown());
}

/* HIDE FEATURES: a hidden set's films develop as PROVIA, as film-sims' do when it is hidden; the rows stay until the
 * next boot (stock lays its lists out outside the menus only). */
void film_set_enabled(unsigned int set, int enabled)
{
    if (!set || set >= FILM_BODY_SETS) return;
    if (enabled) film_sets_enabled |= 1u << set;
    else film_sets_enabled &= ~(1u << set);
}
#endif

void film_register_cards(void)
{
#if FILM_BODY_CARDS
    film_builtin_enabled = 1;           /* their rows follow the added films' rows */
    film_cards_enabled = 1;
    enroll();
    film_user_publish();
#endif
}

#if !FILM_BODY_CARDS
void film_user_publish(void)
{
    FM_filmShowChoices(film_builtin_enabled ? FILM_BODY_COUNT : 0);
    FM_Films_publish();
}
#endif

int FM_filmCurrentKey(void)
{
    unsigned int key = current(0);
    return key == X70_MOD_VALUE_NONE ? -1 : (int)key;
}

/* Unlike the picker, a transaction must remember an absent SD card film. */
int FM_filmCurrentIdentity(void)
{
    if (x70_settings_current_stock(FILM) != PROVIA) return -1;
    unsigned int id = selected_card_id;
    unsigned int key = film_choice_key;
    if (id) return (int)id;
    return added(key) ? (int)key : FM_filmCardIdForKey(key);
}

void FM_filmApplyCard(unsigned int id)
{
#if FILM_BODY_CARDS
    select_card(id);
    x70_settings_apply_stock(FILM, PROVIA);
#else
    (void)id;
#endif
}

void FM_filmRestoreBuiltin(unsigned int key)
{
    if (added(key)) apply(0, key);
}

void FM_filmClearChoice(void)
{
    if (film_choice_key || selected_card_id) record_selection(0, 0);
}

const film_body_recipe *FM_filmRecipeForKey(unsigned int key)
{
    if (added(key)) return film_builtin_enabled && set_enabled(key) ? &FILM_BODY_RECIPES[key - FIRST] : 0;
#if FILM_BODY_CARDS
    if (card(key) && film_cards_enabled && key - CARDS < card_count()) return &film_card_recipes[key - CARDS];
#endif
    return 0;
}

/* lib/films' id of a film whose SD card number is `id`: the number itself, where the body has no film of its own
 * under it. */
#ifndef FILM_BODY_SD_CARD_FILM
#define FILM_BODY_SD_CARD_FILM(id) (id)
#endif
enum { SD_CARD_FILMS = FILM_BODY_SD_CARD_FILM(FILM_USER_FIRST) };
static int is_sd_card_film(FM_FilmId film)
{
    return FILM_BODY_CARDS && film - SD_CARD_FILMS <= FILM_USER_LAST - FILM_USER_FIRST;
}

/* A key's film id, -1 for a key that is not an added film. */
static int id_for_key(unsigned int key)
{
    int id = card(key) ? FM_filmCardIdForKey(key) : -1;
    return id < 0 ? FM_filmIdForKey(key) : (int)FILM_BODY_SD_CARD_FILM((unsigned int)id);
}

#ifdef XPP_STILL_CAPTURE_FILM_OFFSET
/* The XPP RAW MakerNote carries the same stable IDs as FILM SIMULATION DISPLAY. */
int FM_filmCaptureId(unsigned int stored)
{
    if (stored != PROVIA) return -1;
    unsigned int key = build_key();
    return FM_filmRecipeForKey(key) ? id_for_key(key) : -1;
}
#endif

/* ---- lib/films: the sets and the camera's setting. ---- */

/* The chosen film of a build whose stored film is PROVIA, by id. */
static int build_film(void)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    unsigned int identity = __atomic_load_n(&selected_identity, __ATOMIC_ACQUIRE);
    return card_id(identity) ? (int)identity : FM_filmIdForKey(identity);
#else
    return id_for_key(build_key());
#endif
}

extern unsigned int FM_filmBracketIdentity(unsigned int ordinal) __attribute__((weak));

/* A bracket frame's film: PROVIA for a frame that has PROVIA, even if live view has an added film. */
static int bracket_film(unsigned int ordinal)
{
    unsigned int identity = FM_filmBracketIdentity ? FM_filmBracketIdentity(ordinal) : X70_MOD_VALUE_NONE;
    return card_id(identity) ? (int)identity : FM_filmIdForKey(identity);
}

static bool conversion_film(FM_FilmId *film)
{
    bool answered = false;
    const struct FM_FilmConversionAsked asked = { film, &answered };
    FM_FilmConversionAsked_emit(&asked);
    return answered || FM_FilmConversion_film(film);
}

static bool film_for(const FM_FilmDevelopment *development, FM_FilmId *film)
{
    bool answered = false;
    int id;
#ifdef XPP_FILM_STOCK_EDITOR
    if (xpp_film_stock_context()) return false;
#endif
    if (development->purpose == FM_FILM_RAW_CONVERSION)
        return development->stored == PROVIA && conversion_film(film);
    if (!development->bracket) {
        const struct FM_LutFilmAsked asked = {
            development->stored, development->purpose == FM_FILM_STILL, film, &answered };
        FM_LutFilmAsked_emit(&asked);
        if (answered) return true;
    }
    if (development->purpose == FM_FILM_MOVIE) {
        *film = development->stored;
        return true;
    }
    if (development->stored != PROVIA) return false;
    id = development->bracket ? bracket_film(development->bracket) : build_film();
    if (id < 0) return false;
    *film = (FM_FilmId)id;
    return true;
}

static bool read_film(FM_FilmId *film)
{
    int id;
    if (x70_settings_current_stock(FILM) != PROVIA) return false;    /* a stock film has no id here */
    id = selected_card_id ? (int)FILM_BODY_SD_CARD_FILM(selected_card_id) : id_for_key(film_choice_key);
    *film = id < 0 ? PROVIA : (FM_FilmId)id;
    return true;
}

static bool apply_film(FM_FilmId film)
{
    int key = FM_filmKeyForId(film);
    if (key >= 0) FM_filmRestoreBuiltin((unsigned int)key);
    else if (is_sd_card_film(film)) FM_filmApplyCard(film - SD_CARD_FILMS + FILM_USER_FIRST);
    else return false;
    return true;
}

static void copy_text(char *out, const char *text, unsigned int size)
{
    while (--size && *text) *out++ = *text++;
    *out = 0;
}

static void describe(FM_Film *film, unsigned int id, FM_FilmSource source, unsigned int place)
{
    const char *name = FM_FilmNames_name((int)id);
    memset(film, 0, sizeof *film);
    film->id = id;
    film->source = source;
    film->icon = id;
    film->place = place;
    film->tone = id == 5 || id - 7u < 4u || id - 20u < 4u ? FM_FILMS_MONOCHROME : FM_FILMS_COLOR;
    if (name) {
        strcpy(film->identity, name);
        copy_text(film->label, name, sizeof film->label);
    }
}

/* The row of the camera's lists that holds a stock or added film. */
static void describe_row(FM_Film *film)
{
    int row = FM_FilmGroups_findId(film_rows_of_body, film_rows_of_body_count, film->id);
    const struct film_row *of = &film_rows_of_body[row];
    const char *text;
    if (row < 0) return;
    text = of->label;
    if (!text) {
        const struct xpp_menu_stock_label *label = &film_labels[of->keys[0] - FIRST];
        text = (label->plain_text ? label->plain_text : label->text)->text;
    }
    copy_text(film->row, text, sizeof film->row);
    if (of->id_count > 1) film->group = 1 + (unsigned int)row;
#ifdef FILM_BODY_STARTS_HIDDEN
    film->starts_hidden = FILM_BODY_STARTS_HIDDEN(film->id);
#endif
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    film->fixed = film->id == PROVIA;   /* the native fallback */
#endif
}

/* What a look says beside its recipe: the row of a LUT film, or that no prepared tables come with it. */
#ifdef XP4_FILMS_XPRO3
#define FM_FILM_BODY_SD_CARD_LOOK(look, row) ((look)->lut_row = (signed char)(row))
#elif FM_FILM_LOOK_HAS_PREPARED
#define FM_FILM_BODY_SD_CARD_LOOK(look, row) ((look)->prepared = false, (look)->fingerprint = 0)
#else
#define FM_FILM_BODY_SD_CARD_LOOK(look, row) ((void)0)
#endif

/* The body's stock films, in picker order; the added films and the SD card's follow. */
enum { PLACE_ADDED = 100, PLACE_SD_CARD = 200 };
static const unsigned char stock_ids[] = { FILM_BODY_STOCK_IDS };
static unsigned int stock_count(void) { return sizeof stock_ids; }
static bool describe_stock(unsigned int index, FM_Film *film)
{
    describe(film, stock_ids[index], FM_FILMS_STOCK, index);
    describe_row(film);
#ifdef FILM_BODY_STILLS_ONLY
    film->stills_only = FILM_BODY_STILLS_ONLY(film->id);
#endif
    return true;
}
static FM_FilmSet stock_set = {.source = FM_FILMS_STOCK, .count = stock_count, .describe = describe_stock};

static unsigned int added_count(void) { return film_builtin_enabled ? FILM_BODY_COUNT : 0; }
static bool describe_added(unsigned int index, FM_Film *film)
{
    int id = FM_filmIdForKey(FIRST + index);
    if (id < 0 || !set_enabled(FIRST + index)) return false;
    describe(film, (unsigned int)id, FM_FILMS_BUILT_IN, PLACE_ADDED + index);
    describe_row(film);
    if (!film->identity[0]) copy_text(film->identity, film_choice_names[index], sizeof film->identity);
    return true;
}
static FM_FilmAnswer added_look(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    int key = FM_filmKeyForId(film);
    const film_body_recipe *recipe = key < 0 ? 0 : FM_filmRecipeForKey((unsigned int)key);
    (void)development;
    if (!recipe) return FM_FILM_STOCK;
    if (look) {
        memset(look, 0, sizeof *look);
        look->recipe = *recipe;
        look->active = (unsigned char)(1 + (unsigned int)key - FIRST);
    }
    return FM_FILM_ADDED;
}
static FM_FilmSet added_set = {.source = FM_FILMS_BUILT_IN, .count = added_count, .describe = describe_added,
                               .look = added_look};

#if FILM_BODY_CARDS
static unsigned int sd_card_count(void) { return film_cards_enabled ? card_count() : 0; }
static bool describe_sd_card(unsigned int index, FM_Film *film)
{
    unsigned int id = film_card_ids[index];
    const char *name = FM_filmCardName(id), *file = FM_filmCardFile(id);
    if (!name || !file) return false;
    describe(film, FILM_BODY_SD_CARD_FILM(id), FM_FILMS_SD_CARD, PLACE_SD_CARD + index);
    film->tone = FM_FILMS_TONE_UNKNOWN;
    copy_text(film->identity, file, sizeof film->identity);
    copy_text(film->label, name, sizeof film->label);
    return true;
}
static FM_FilmAnswer sd_card_look(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    int key;
    (void)development;
    if (!is_sd_card_film(film) || !film_cards_enabled) return FM_FILM_STOCK;
    film += FILM_USER_FIRST - SD_CARD_FILMS;
    if ((key = FM_filmCardKeyForId(film)) < 0) return FM_FILM_STOCK;
    if (!look) return FM_FILM_ADDED;
    FM_FILM_BODY_SD_CARD_LOOK(look, (unsigned int)key - CARDS);
#ifdef XPP_FILM_CARD_SNAPSHOTS
    {
        /* The catalog's lock covers struct copies only, so a busy one is tried again without delay. */
        int result = -1;
        unsigned int tries;
        for (tries = 0; result < 0 && tries < SNAPSHOT_TRIES; ++tries)
            result = FM_filmCardSnapshot(film, &look->recipe);
        if (result <= 0) return result ? FM_FILM_BUSY : FM_FILM_STOCK;
    }
#else
    look->recipe = film_card_recipes[(unsigned int)key - CARDS];
#endif
    look->active = 0xff;
    return FM_FILM_ADDED;
}
static FM_FilmSet sd_card_set = {.source = FM_FILMS_SD_CARD, .count = sd_card_count, .describe = describe_sd_card,
                                 .look = sd_card_look};
#endif

static const FM_FilmSetting film_setting = {.read = read_film, .apply = apply_film, .film_for = film_for};
static void provide(void)
{
    (void)FM_Films_setSetting(&film_setting);
    (void)FM_Films_provide(&stock_set);
    (void)FM_Films_provide(&added_set);
#if FILM_BODY_CARDS
    (void)FM_Films_provide(&sd_card_set);
#endif
}
FM_ON(FM_BootSettings, provide);
