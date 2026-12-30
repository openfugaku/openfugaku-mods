/* Card film rows on the X-Pro3 2.00 as LUT films (lut-films), in place of no_cards.c.
 *
 * The FILM SIMULATION choice has ten card rows after the added films (lib/films xpp/choice.c, keys
 * FILM_CHOICE_CARD_FIRST..). Here a provider (lut-films) fills film_lut_count names and calls
 * film_register_cards(), which publishes them through film_user_publish below: each row gets a recipe that only marks
 * it (XE4_LUT_FILM, base PROVIA), so processing.c runs plain stock PROVIA for it and records the row in
 * film_lut_selected; the provider's color lookup hook then puts that row's table in the camera's own lookup stage.
 * The stored film stays PROVIA, as for the added films: nothing reaches a settings bank, a custom slot or flash.
 * Without a provider film_lut_count stays 0 and the rows stay hidden, as with no_cards.c.
 * Row icons: each row draws icon C<n>, n its file number (film_lut_number, below). */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_stock.h"
#include "film_body_xpro3.h"
#include "film_gen_xe4.h"
#include "film_xe4_artwork.h"
#include "film_xe4_icons.h"
#include "film_lut_cards.h"
#include "fm_work.h"
#include "fm_films.h"
#include "fm_film_xp4.h"

X70_SHARED film_body_recipe film_card_recipes[FILM_BODY_CARDS];
X70_SHARED unsigned char film_card_ids[FILM_BODY_CARDS];
X70_SHARED volatile unsigned int film_card_count;
X70_SHARED volatile unsigned int film_card_shown, film_card_wanted;
X70_SHARED volatile unsigned int film_card_publishes, film_card_show_refusals;

/* The provider's catalog: names (picker row) and details (its description line), count last. */
X70_SHARED char film_lut_names[FILM_BODY_CARDS][24];
X70_SHARED char film_lut_details[FILM_BODY_CARDS][48];
X70_SHARED volatile unsigned int film_lut_count;

/* Row icons: row k is named C<n> by the provider (n = film_lut_number[k], its LUTn file) and draws icon C<n>
 * (lib/films/xt3-icons/xpro3-200-xp4 generate.py: MONOCHROME + R's canister with C and the digit). The rows' record
 * words are the ids of these slots (film_xe4_artwork.h FILM_CARD_ARTWORK); publish points each slot at its row's art.
 * Until then row k shows C<k+1>. Rows past FILM_CARD_ART_ROWS keep PROVIA's words. */
extern volatile unsigned char film_lut_number[FILM_CARD_ART_ROWS] __attribute__((weak));   /* lut-films */
enum { ART_PICKER, ART_Q, ART_BADGE, ART_INFO, ART_STYLES };
#define ART(n) { film_lut_c##n##_picker_gvff, film_lut_c##n##_q_gvff, film_lut_c##n##_badge_gvff, film_lut_c##n##_info_gvff }
static const unsigned char *const art[FILM_LUT_ART_NUMBERS][ART_STYLES] = { ART(1), ART(2), ART(3), ART(4), ART(5), ART(6), ART(7) };
#define SLOTS(k, n) \
    XPP_ICON_SLOT(film_lut_card_##k##_picker) = { 36, 36, 1, film_lut_c##n##_picker_gvff }; \
    XPP_ICON_SLOT(film_lut_card_##k##_q) = { 80, 48, 1, film_lut_c##n##_q_gvff }; \
    XPP_ICON_SLOT(film_lut_card_##k##_badge) = { 150, 42, 1, film_lut_c##n##_badge_gvff }
SLOTS(0, 1); SLOTS(1, 2); SLOTS(2, 3); SLOTS(3, 4); SLOTS(4, 5); SLOTS(5, 6); SLOTS(6, 7);
#define SLOT_ROW(k) { &film_lut_card_##k##_picker, &film_lut_card_##k##_q, &film_lut_card_##k##_badge }
static struct xpp_icon_record *const slots[FILM_CARD_ART_ROWS][3] = {
    SLOT_ROW(0), SLOT_ROW(1), SLOT_ROW(2), SLOT_ROW(3), SLOT_ROW(4), SLOT_ROW(5), SLOT_ROW(6) };
typedef char film_card_art_rows_fit[FILM_CARD_ART_ROWS <= FILM_BODY_CARDS ? 1 : -1];

/* Row `slot`'s file number 1..7: the provider's, else the row's position. */
static unsigned int art_number(unsigned int slot)
{
    unsigned int n = &film_lut_number[0] ? film_lut_number[slot] : 0;
    return n >= 1 && n <= FILM_LUT_ART_NUMBERS ? n : slot + 1;
}

/* rec_icon.c: card row `slot`'s 36x36 icon (style 0) or 60x30 information tile (style 3), or 0 for no art. */
const void *film_lut_card_art(unsigned int slot, unsigned int style)
{
    if (slot >= FILM_CARD_ART_ROWS || slot >= film_card_count || style >= ART_STYLES) return 0;
    return art[art_number(slot) - 1][style];
}

static void publish_art(unsigned int count)
{
    unsigned int slot, style;
    for (slot = 0; slot < count && slot < FILM_CARD_ART_ROWS; ++slot)
        for (style = 0; style < 3; ++style)
            slots[slot][style]->data = art[art_number(slot) - 1][style];
}

extern volatile unsigned int film_cards_enabled;              /* xpp/choice.c */
void film_xe4_submon_sync(void);                              /* submon.c: one post per change */
int FM_filmShowChoices(unsigned int count);                   /* xpp/choice.c */

#define CARD_TEXT(i) { XPP_MENU_TEXT_MAGIC, film_lut_names[i] }
#define CARD_DETAIL(i) { XPP_MENU_TEXT_MAGIC, film_lut_details[i] }
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_names[FILM_BODY_CARDS] = {
    CARD_TEXT(0), CARD_TEXT(1), CARD_TEXT(2), CARD_TEXT(3), CARD_TEXT(4),
    CARD_TEXT(5), CARD_TEXT(6), CARD_TEXT(7), CARD_TEXT(8), CARD_TEXT(9) };
__attribute__((used, aligned(4))) struct xpp_menu_text film_card_details[FILM_BODY_CARDS] = {
    CARD_DETAIL(0), CARD_DETAIL(1), CARD_DETAIL(2), CARD_DETAIL(3), CARD_DETAIL(4),
    CARD_DETAIL(5), CARD_DETAIL(6), CARD_DETAIL(7), CARD_DETAIL(8), CARD_DETAIL(9) };

unsigned int FM_filmCardCount(void) { return film_card_count; }

int FM_filmCardSlot(unsigned int id)
{
    unsigned int slot, count = film_card_count;
    for (slot = 0; slot < count; ++slot)
        if (film_card_ids[slot] == id) return (int)slot;
    return -1;
}

static void barrier(void) { __sync_synchronize(); }

static volatile int show_posted;
static volatile int followed = -1;      /* the row FM_FilmLutSelected last reported */
static void follow_run(void);
FM_WORK_DEFINE(film_lut_follow, follow_run, FM_PHASE_MAIN);
enum { SHOW_RETRY_MS = 250 };

/* On the ui task: show the rows asked for. A refusal (hiding is refused outside REC) tries again shortly; the next
 * live-view slot computation (processing.c, REC only) asks again too. */
static void show_now(void)
{
    unsigned int wanted = film_card_wanted;
    __atomic_store_n(&show_posted, 0, __ATOMIC_RELEASE);
    if (FM_filmShowChoices(FILM_BODY_COUNT + wanted) == 0) film_card_shown = wanted;
    else { ++film_card_show_refusals; (void)FM_Work_scheduleAfter(&film_lut_follow, SHOW_RETRY_MS); }
}

static void request_show(void)
{
    if (film_card_shown == film_card_wanted || __atomic_exchange_n(&show_posted, 1, __ATOMIC_ACQUIRE)) return;
    if (x70_menu_post(show_now) != 0) {
        __atomic_store_n(&show_posted, 0, __ATOMIC_RELEASE);
        (void)FM_Work_scheduleAfter(&film_lut_follow, SHOW_RETRY_MS);
    }
}

FM_EVENT_DEFINE(FM_FilmLutSelected);

/* The work item: rows still to show, then a changed row: the sub monitor's box and FM_FilmLutSelected. */
static void follow_run(void)
{
    struct FM_FilmLutSelected event;
    request_show();
    event.row = film_lut_selected;
    if (event.row == followed) return;
    followed = event.row;
    film_xe4_submon_sync();
    FM_FilmLutSelected_emit(&event);
}

/* processing.c, live view's slot computation (REC): the work item runs when the LUT row changed or rows wait. */
static void live_built(const struct FM_FilmXp4LiveBuilt *event)
{
    int row = event->lut_row;
    if (row != followed || film_card_shown != film_card_wanted) (void)FM_Work_schedule(&film_lut_follow);
}
FM_ON(FM_FilmXp4LiveBuilt, live_built);

void film_user_publish(void)
{
    unsigned int count = film_cards_enabled ? film_lut_count : 0, slot;
    if (count > FILM_BODY_CARDS) count = FILM_BODY_CARDS;
    film_card_count = 0;                /* processing leaves the old recipes first */
    barrier();
    for (slot = 0; slot < count; ++slot) {
        film_body_recipe *r = &film_card_recipes[slot];
        __builtin_memset(r, 0, sizeof *r);
        r->key = (unsigned char)(FILM_BODY_FIRST + FILM_BODY_COUNT + slot);
        r->base = 0;                    /* PROVIA */
        r->keep = XE4_LUT_FILM | XE4_KEEP_CURVE | XE4_KEEP_LUMA;
        film_card_ids[slot] = (unsigned char)(FILM_USER_FIRST + slot);
    }
    publish_art(count);
    barrier();
    film_card_count = count;
    film_card_wanted = count;
    ++film_card_publishes;
    FM_Films_publish();
    request_show();
}

/* A row has no file name here: its file number names it. */
const char *FM_filmCardName(unsigned int id)
{
    int slot = FM_filmCardSlot(id);
    return slot < 0 ? 0 : film_lut_names[slot];
}
const char *FM_filmCardFile(unsigned int id) { return FM_filmCardName(id); }
