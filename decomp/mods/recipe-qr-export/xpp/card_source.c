/* The QR page's document from the SD card: the selected custom setting's saved file,
 * plus pure-ISP card-film lookup (or companion .LUT probe for the warning banner). */
#include "page.h"
#include "../share.h"
#include "fm_cardio_events.h"
#include "fm_mod_declarations.h"
#include "fm_recipe_bundle_json.h"
#include "fm_work.h"
#include "x70_lifetime.h"
#include "x70_menu.h"

#include <string.h>

enum {
    READ_BYTES = (FM_RECIPE_QR_MAX_JSON_BYTES + 32) & ~31,
    FILM_READ_BYTES = (FM_RECIPE_BUNDLE_FILM_MAX + 1 + 32) & ~31,
    LUT_PROBE_BYTES = 32,
};

enum source_stage {
    SRC_IDLE = 0,
    SRC_RECIPE,
    SRC_LUT_PROBE,
    SRC_FILM,
};

/* Cardio owns storage until its DMA retires. */
static X70_SHARED struct FM_CardioJob job;
static X70_SHARED void *volatile recipe_storage;
static X70_SHARED void *volatile aux_storage;
static unsigned int media_epoch;
static char *recipe_json;
static int recipe_len;
static char *aux_buf;
static char film_file[FM_RECIPE_BUNDLE_FILE];
static char lut_file[FM_RECIPE_BUNDLE_FILE];
static enum source_stage stage;

static void post_finish(void);
FM_WORK_DEFINE(finish_work, post_finish, FM_PHASE_OVERLAYS);

static void release_all(void)
{
    if (aux_storage) { x70_free(aux_storage); aux_storage = 0; aux_buf = 0; }
    if (recipe_storage) { x70_free(recipe_storage); recipe_storage = 0; recipe_json = 0; }
    recipe_len = 0;
    stage = SRC_IDLE;
}

static void finish_present(const char *film, int flen, enum FM_RecipeQrMissing missing)
{
    FM_RecipeQr_presentBundle(recipe_json, recipe_len, film, flen, missing);
    release_all();
}

static void finish(void)
{
    if (stage == SRC_IDLE || READ(job.state) == FM_CARDIO_BUSY || FM_Cardio_transferPending())
        return;
    const int same_epoch = media_epoch == FM_Cardio_mediaEpoch();
    const int done = READ(job.state) == FM_CARDIO_DONE && same_epoch;

    if (stage == SRC_RECIPE) {
        if (!done || job.length <= 0) {
            FM_RecipeQr_present(0, 0);
            release_all();
            return;
        }
        recipe_len = job.length;
        if (FM_RecipeBundle_needsLut(recipe_json, (size_t)recipe_len)) {
            finish_present(0, 0, FM_RECIPE_QR_NO_LUT);
            return;
        }
        if (!FM_RecipeBundle_string(recipe_json, (size_t)recipe_len, "film_simulation", film_file, sizeof film_file) ||
            FM_RecipeBundle_filmId(film_file) < 0) {
            finish_present(0, 0, FM_RECIPE_QR_WHOLE);
            return;
        }
        /* From here the recipe has a film of the card: either it comes along or the page says that it does not. */
        aux_storage = x70_malloc(FILM_READ_BYTES + 31);
        if (aux_storage && FM_Cardio_ready() && !FM_Cardio_busy()) {
            const size_t stem = strlen(film_file) - 3;
            memcpy(lut_file, film_file, stem);
            memcpy(lut_file + stem, "LUT", 4);
            aux_buf = (char *)(((uintptr_t)aux_storage + 31u) & ~(uintptr_t)31u);
            stage = SRC_LUT_PROBE;
            if (!FM_Cardio_read(&job, "FUJIMOD\\FILMS", lut_file, aux_buf, LUT_PROBE_BYTES)) return;
        }
        finish_present(0, 0, FM_RECIPE_QR_NO_FILM);
        return;
    }

    if (stage == SRC_LUT_PROBE) {
        if (done && job.length > 0) {
            finish_present(0, 0, FM_RECIPE_QR_NO_LUT);
            return;
        }
        if (same_epoch && FM_Cardio_ready() && !FM_Cardio_busy()) {
            stage = SRC_FILM;
            if (!FM_Cardio_read(&job, "FUJIMOD\\FILMS", film_file, aux_buf, FILM_READ_BYTES)) return;
        }
        finish_present(0, 0, FM_RECIPE_QR_NO_FILM);
        return;
    }

    if (!done || job.length <= 0 || job.length > FM_RECIPE_BUNDLE_FILM_MAX)
        finish_present(0, 0, FM_RECIPE_QR_NO_FILM);
    else if (FM_RecipeBundle_needsLut(aux_buf, (size_t)job.length))
        finish_present(0, 0, FM_RECIPE_QR_NO_LUT);
    else
        finish_present(aux_buf, job.length, FM_RECIPE_QR_WHOLE);
}

static void post_finish(void)
{
    if (x70_menu_post(finish)) (void)FM_Work_scheduleAfter(&finish_work, 20);
}

static void card_done(const struct FM_CardJobCompleted *event)
{
    if (event->job == &job || (stage != SRC_IDLE && READ(job.state) != FM_CARDIO_BUSY))
        post_finish();
}
FM_ON(FM_CardJobCompleted, card_done);

void FM_RecipeQr_show(const char *folder, const char *file)
{
    if (!FM_RecipeQr_open()) return;
    if (FM_Cardio_ready() && !FM_Cardio_busy()) {
        media_epoch = FM_Cardio_mediaEpoch();
        recipe_storage = x70_malloc(READ_BYTES + 31);
        if (recipe_storage) {
            recipe_json = (char *)(((uintptr_t)recipe_storage + 31u) & ~(uintptr_t)31u);
            stage = SRC_RECIPE;
            if (!FM_Cardio_read(&job, folder, file, recipe_json, READ_BYTES)) return;
            release_all();
        }
    }
    FM_RecipeQr_present(0, 0);
}
