#include "fm_recipe_bundle.h"
#include "fm_cardio_events.h"
#include "fm_cardio.h"
#include "fm_cardio_medium.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_settings.h"                       /* X70_SHARED */
#include <stdint.h>
#include <string.h>

#define FOLDER "FUJIMOD\\FILMS"
enum { IDLE, LISTING, COMPARING, WRITING };
/* The buffer holds one byte more than a film may have, so that a longer file is no match. */
enum { LINE = 32, ENTRIES = 64, BUFFER = (FM_RECIPE_BUNDLE_FILM_MAX + 1 + LINE) & ~(LINE - 1) };

struct work {
    struct FM_CardioEntry entry[ENTRIES];
    char storage[BUFFER + LINE];
};

static char *film;
static size_t film_length;
static X70_SHARED struct FM_CardioJob job;
static struct work *work;
static char *buffer;                            /* a cache line of its own at both ends */
static void (*done)(int result, const char *file);
static const struct FM_RecipeBundleLoader *loader;
static unsigned int epoch, used;                /* used: a bit per film number */
static int stage, entries, next;                /* entries: the job's count is 0 again at its next start */
static char file[FM_RECIPE_BUNDLE_FILE];

int FM_RecipeBundle_has(void) { return film != 0; }
int FM_RecipeBundle_busy(void) { return stage != IDLE; }

void FM_RecipeBundle_drop(void)
{
    if (stage != IDLE || !film) return;
    x70_free(film);
    film = 0;
}

int FM_RecipeBundle_take(const char *text, size_t length)
{
    if (stage != IDLE) return -16;
    FM_RecipeBundle_drop();
    if (!text || !length || length > FM_RECIPE_BUNDLE_FILM_MAX) return -22;
    film = x70_malloc((unsigned int)length);
    if (!film) return -12;
    memcpy(film, text, length);
    film_length = length;
    return 0;
}

static void finish(int result)
{
    void (*const tell)(int, const char *) = done;
    x70_free(work);
    work = 0;
    done = 0;
    stage = IDLE;
    if (!result) {
        FM_RecipeBundle_drop();
        if (loader) (void)loader->load(file);
    }
    if (tell) tell(result, result ? 0 : file);
}

static void write_film(void)
{
    int id = FM_RECIPE_BUNDLE_FILM_FIRST;
    for (; id <= FM_RECIPE_BUNDLE_FILM_LAST; ++id)
        if (!(used >> (id - FM_RECIPE_BUNDLE_FILM_FIRST) & 1u) &&
            !(loader && loader->taken((unsigned int)id))) break;
    if (id > FM_RECIPE_BUNDLE_FILM_LAST || (loader && !loader->room())) { finish(-28); return; }
    FM_RecipeBundle_filmFile(id, film, film_length, file);
    memcpy(buffer, film, film_length);
    if (FM_Cardio_write(&job, FM_CardioEpochMedium(epoch), FOLDER, file, buffer, (int)film_length)) finish(-5);
    else stage = WRITING;
}

/* Every film of the same size is read: the first need not be the same one. */
static void compare_next(void)
{
    while (next < entries) {
        const struct FM_CardioEntry *const e = &work->entry[next++];
        if (FM_RecipeBundle_filmId(e->name) < 0 || e->attributes & 0x10 || e->bytes != film_length) continue;
        memcpy(file, e->name, sizeof file);
        if (FM_Cardio_read(&job, FOLDER, file, buffer, BUFFER)) { finish(-5); return; }
        stage = COMPARING;
        return;
    }
    write_film();
}

void FM_RecipeBundle_step(void)
{
    if (stage == IDLE) return;
    if (epoch != FM_Cardio_mediaEpoch()) {
        if (job.state == FM_CARDIO_BUSY) FM_Cardio_abandon(&job);
        if (!FM_Cardio_transferPending()) finish(-5);
        return;
    }
    if (job.state == FM_CARDIO_BUSY || FM_Cardio_busy()) return;    /* another's job: asked again */
    const int ok = job.state == FM_CARDIO_DONE;
    /* The camera slept: what the SD card has is unknown, and a guess could replace another film. */
    if (!ok && job.status == FM_CARDIO_INTERRUPTED) { finish(-5); return; }
    if (stage == LISTING) {
        /* A card without the folder has no films; one that fails refuses the write too. */
        entries = ok ? job.count : 0;
        if (entries > ENTRIES) entries = ENTRIES;
        for (int i = 0; i < entries; ++i) {     /* a table that lost its film keeps its number: it would be found again */
            const int id = FM_RecipeBundle_fileId(work->entry[i].name);
            if (id >= 0) used |= 1u << (id - FM_RECIPE_BUNDLE_FILM_FIRST);
        }
        compare_next();
    } else if (stage == COMPARING) {
        if (ok && (size_t)job.length == film_length && !memcmp(buffer, film, film_length)) finish(0);
        else compare_next();
    } else finish(ok ? 0 : -5);
}

int FM_RecipeBundle_store(const struct FM_RecipeBundleLoader *films, void (*tell)(int result, const char *file))
{
    if (stage != IDLE) return -16;
    if (!film) return -22;
    if (!FM_CardioCurrentMedium()) return -5;
    if (FM_Cardio_busy()) return -16;
    work = x70_malloc(sizeof *work);
    if (!work) return -12;
    buffer = (char *)(((uintptr_t)work->storage + LINE - 1u) & ~(uintptr_t)(LINE - 1u));
    epoch = FM_Cardio_mediaEpoch();
    used = 0;
    entries = next = 0;
    done = tell;
    loader = films;
    if (FM_Cardio_list(&job, FOLDER, "*.*", work->entry, ENTRIES)) {
        x70_free(work);
        work = 0;
        return -5;
    }
    stage = LISTING;
    return 0;
}

/* Any job's end: while another's runs, step() does nothing, and the page that asks again may be closed. */
static void card_done(const struct FM_CardJobCompleted *event)
{
    (void)event;
    if (stage != IDLE) (void)x70_menu_post(FM_RecipeBundle_step);
}
FM_ON(FM_CardJobCompleted, card_done);
