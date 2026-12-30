/* The editor over live view: no photo is developed, the edit goes to the camera's shooting settings as
 * a recipe and live view shows it. The model, undo steps and page are the RAW editor's. */
#ifndef FM_FOCAL_EDITOR_LIVE_H
#define FM_FOCAL_EDITOR_LIVE_H

#include "editor_recipe.h"

struct FM_EditorModel;
struct FM_FilmGrade;

/* What live editing asks the camera for (FM_EditorHost.live; 0: the host develops photos). */
struct FM_EditorLiveOps {
    /* The camera's settings as a recipe, and a note of them for cancel(). 0: not possible now. After pause() the edit
     * goes on where it was: the recipe is what show() set last, and cancel() still goes back to the first note. */
    int (*start)(struct FM_EditorRecipe *now);
    /* Sets the camera to the look, as a preview. 0: busy, asked again at the next step. */
    int (*show)(const struct FM_EditorRecipe *look);
    /* The settings of start() again. */
    void (*cancel)(void);
    /* What show() set last stays. item: the bank's recipe it is (its changes included), -1 for none,
     * or FM_ED_LIVE_AS_LOADED. */
    void (*keep)(int item);
    /* ADVANCED over the live picture, which no shooting setting holds; 0: none. Copied. */
    void (*tone)(const struct FM_FilmGrade *look);
    /* What live view shows of the camera's film and effects without `tone`: FM_ED_LIVE_*. */
    unsigned int (*shown)(void);
    /* Another editor takes over: the camera keeps showing the edit, which is neither kept nor given up yet. The next
     * is start(), keep() or cancel(). */
    void (*pause)(void);
    /* 0: a photo is being taken, and keep() and cancel() have to wait. */
    int (*settled)(void);
};
enum { FM_ED_LIVE_FILM = 1, FM_ED_LIVE_EFFECTS = 2 };   /* the film's own colours; chrome, FX blue and rolloff */
enum { FM_ED_LIVE_CANCEL, FM_ED_LIVE_KEEP, FM_ED_LIVE_PAUSE };      /* how FM_EditorLive_end leaves the edit */
enum { FM_ED_LIVE_AS_LOADED = -2 };     /* still the recipe the camera had, if it had one */

/* After FM_EditorPage_open: the edit starts from the camera's settings. 0: the camera gave none. */
int FM_EditorLive_start(struct FM_EditorModel *m);
/* Shows what the screen shows, when that changed. Changes that come fast are put together. */
void FM_EditorLive_step(struct FM_EditorModel *m, unsigned int now_ms);
/* The editor closes: 1 once the camera has the kept or paused edit, or its own settings again; 0: call again.
 * how: FM_ED_LIVE_*. A paused one goes on with FM_EditorLive_start; what it had at first, m->live_first, and
 * m->live_item are the caller's to put back after that. */
int FM_EditorLive_end(struct FM_EditorModel *m, int how);

#endif
