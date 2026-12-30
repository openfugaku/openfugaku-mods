/* X-Processor Pro side of the LUT engine: stock's film and D-RANGE settings,
 * the recipes the camera's engine develops a bank with, and the recipe API
 * the film builders (lib/film-engine/xpp) call. The engine itself is shared code
 * (engine.c) and reaches the camera only through these operations. */
#if XPP_PREPARED_LUT && XPP_THUMB_MODS
#pragma no_long_calls
#endif
#include <string.h>
#include "../include/fm_luts_provider.h"
#include "fm_film_live_recipe.h"
#include "fm_card_film_lut.h"
#include "fm_event.h"
#include "fm_film_queries.h"
#include "fm_films.h"
#include "target/fm_film_look.h"
#include "fm_menu_stock_events.h"
#include "film_body_xt20.h"
#include "film_raw_conversion_queries.h"
#include "film_sims.h"
#include "x70_settings.h"
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "live.h"

extern const volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag;
extern const volatile unsigned char input_record_mode, movie_drive;
extern const volatile unsigned char live_color_film;
extern void FM_filmClearChoice(void);
#if XPP_PREPARED_LUT && XPP_THUMB_MODS
#pragma long_calls
#endif
extern void ui_setp_publish_after_apply(void);
extern int rec_setparam_publish(void);
/* Stock setting reads and applies (menu-stock-rows, linked through
 * menu-stock-choices). */
#if XPP_PREPARED_LUT && XPP_THUMB_MODS
#pragma no_long_calls
#endif

enum { REC = 3, PROVIA = 0, NATIVE_DR400 = 3, MOVIE_DRIVE = 0x2c, CUSTOM_SLOTS = 7,
       CURRENT_PROFILE = 8 };

/* The engine's banks are 1-based; recipes[bank - 1] is what each develops with. */
static X70_SHARED struct xt20_film_recipe recipes[FM_PREPARED_LUT_COUNT];

int FM_LutsProvider_inRec(void) { return ui_mode == REC; }

int FM_LutsProvider_recIdle(void)
{
    unsigned int status = ui_capture_state;
    return ui_mode == REC && (status == 0 || status == 2) && !ui_capture_block && !raw_backup_flag;
}

int FM_LutsProvider_movieDrive(void)
{
    return input_record_mode == MOVIE_DRIVE || movie_drive == MOVIE_DRIVE;
}

int FM_LutsProvider_baseRange(void)
{
    return x70_settings_current_stock(XPP_SETP_DRANGE) == NATIVE_DR400 ? 400 : 100;
}

int FM_LutsProvider_baseFilmSelected(void)
{
    return x70_settings_current_stock(XPP_SETP_FILM_SIM) == PROVIA;
}

int FM_LutsProvider_liveBaseFilm(void) { return live_color_film == PROVIA; }

void FM_LutsProvider_selectBaseFilm(void)
{
    x70_settings_apply_stock(XPP_SETP_FILM_SIM, PROVIA);
}

void FM_LutsProvider_publishFilmChange(void)
{
    ui_setp_publish_after_apply();
    (void)rec_setparam_publish();
}

void FM_LutsProvider_clearFilmChoice(void) { FM_filmClearChoice(); }

__attribute__((target("general-regs-only")))
void FM_LutsProvider_refreshLive(void)
{
    (void)FM_FilmEngine_refresh(FM_PREPARED_LUT_FIRST);
    FM_LutLive_refresh();
}

void FM_LutsProvider_buildRecipe(int bank, const struct film_user *parsed,
                                 const struct FM_FilmStillRecipe *still)
{
    struct xt20_film_recipe *recipe = &recipes[bank - 1];
    FM_FilmCard_convertFilm(parsed, recipe);
    if (still->channels) {
        recipe->keep = (recipe->keep & ~XT20_KEEP_CURVE) | XT20_KEEP_LIVE_CHANNELS;
        recipe->highlight_family = 0;
        recipe->channels = 1;
        memcpy(recipe->points, still->points[0], sizeof recipe->points);
        memcpy(recipe->points2, still->points[1], sizeof recipe->points2);
        memcpy(recipe->points3, still->points[2], sizeof recipe->points3);
    }
}

int FM_LutsProvider_plainRecipe(int bank)
{
    const struct xt20_film_recipe *recipe = &recipes[bank - 1];
    return !((recipe->keep & (XT20_KEEP_MATRIX | XT20_KEEP_CURVE | XT20_KEEP_CHROMA | XT20_KEEP_LUMA)) ||
             recipe->luma || recipe->chroma[0] != 1024 || recipe->chroma[1] != 1024 ||
             recipe->chroma[2] || recipe->chroma[3]);
}

void FM_LutsProvider_recipeBase(int bank, struct FM_LutLiveBase *base)
{
    const struct xt20_film_recipe *recipe = &recipes[bank - 1];
    memcpy(base->matrix, recipe->matrix, sizeof base->matrix);
    memcpy(base->points[0], recipe->points, sizeof recipe->points);
    memcpy(base->points[1], recipe->channels ? recipe->points2 : recipe->points, sizeof recipe->points);
    memcpy(base->points[2], recipe->channels ? recipe->points3 : recipe->points, sizeof recipe->points);
}

/* A bank is a film of its own while it develops: FM_PREPARED_LUT_FIRST + bank - 1. It is in no list. */
static bool film_of_bank(int bank, FM_FilmId *film)
{
    if (bank) *film = FM_PREPARED_LUT_FIRST + (unsigned int)bank - 1u;
    return bank != 0;
}

static unsigned int none(void) { return 0; }
static bool describe(unsigned int index, FM_Film *film) { (void)index; (void)film; return false; }
static FM_FilmAnswer look_of_bank(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    unsigned int index = film - FM_PREPARED_LUT_FIRST;
    (void)development;
    if (index >= FM_PREPARED_LUT_COUNT) return FM_FILM_STOCK;
    if (look)
        *look = (FM_FilmLook){.recipe = recipes[index], .active = 0xff, .prepared = true,
                              .fingerprint = FM_LutEngine_bankFingerprint((int)index + 1)};
    return FM_FILM_ADDED;
}
static FM_FilmSet banks = {.source = FM_FILMS_PROVIDED, .count = none, .describe = describe, .look = look_of_bank};

static void answer_film(const struct FM_LutFilmAsked *asked)
{
    if (film_of_bank(FM_LutEngine_developBank(asked->stored == PROVIA, asked->still), asked->film))
        *asked->answered = true;
}
FM_ON(FM_LutFilmAsked, answer_film);

static void answer_conversion_film(const struct FM_LutConversionFilmAsked *asked)
{
    if (film_of_bank(FM_LutEngine_conversionBank(asked->fingerprint), asked->film))
        *asked->answered = true;
}
FM_ON(FM_LutConversionFilmAsked, answer_conversion_film);

static void live_built(const struct FM_FilmLiveDeveloping *event)
{
    unsigned int index = event->film - FM_PREPARED_LUT_FIRST;
    if (index < FM_PREPARED_LUT_COUNT) FM_LutEngine_bankBuilt((int)index + 1);
}
FM_ON(FM_FilmLiveDeveloping, live_built);

static void provide(void)
{
    /* A prepared LUT's still and live view are built on different cores at once. */
    FM_FilmEngine_developConcurrently();
    (void)FM_Films_provide(&banks);
}
FM_ON(FM_BootSettings, provide);

/* The XPP stock choice hook calls this for actual row applies. Its own
 * underlay setter calls the original function, bypassing this notification. */
void FM_LutEngine_stockApply(unsigned int property)
{
    if (property == XPP_SETP_FILM_SIM) FM_LutEngine_filmApplied();
    else if (property == XPP_SETP_DRANGE) FM_LutEngine_rangeApplied();
}

static void on_stock_choice_applied(const struct FM_StockChoiceApplied *event)
{
    FM_LutEngine_stockApply(event->setting);
}
FM_ON(FM_StockChoiceApplied, on_stock_choice_applied);

/* Stock copies the current profile (8) into a custom slot on a save and back
 * on an ordinary recall. A pinned recipe owns that copy and calls
 * FM_LutEngine_recallSlot itself once its preview is committed. */
static void profile_copied(unsigned int source, unsigned int destination, unsigned int kind)
{
    if (ui_mode != REC || kind != 0) return;
    if (source == CURRENT_PROFILE && destination < CUSTOM_SLOTS)
        FM_LutEngine_slotStored((int)destination);
    else if (source < CUSTOM_SLOTS && destination == CURRENT_PROFILE)
        FM_LutEngine_recallSlot(source);
}

static void start(void)
{
    (void)xpp_menu_stock_profile_copy_observe(profile_copied);
}
FM_ON(FM_BootScreenOn, start);
