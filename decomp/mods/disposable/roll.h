#ifndef DISPOSABLE_ROLL_H
#define DISPOSABLE_ROLL_H

#include <stdbool.h>

/* One roll of film: a size, the number of exposures left, the look kept for
 * the roll and its per-roll options. A roll is active while exposures are
 * left; it runs unless it is paused: then the camera is the normal camera,
 * the roll keeps its count and nothing of it applies. */
#define ROLL_MAX 72
#define ROLL_DEFAULT 24     /* what START takes with ROLL OFF */
#define ROLL_SLOTS 7
#define ROLL_FILE 13        /* an 8.3 recipe file name and its NUL */

/* Per-roll options: each holds its menu index, 0 = CURRENT SETTING (the
 * effect's own menu decides). WIND is the one a menu offers now; the others
 * are kept for SD cards that hold them (settings.c). */
enum roll_option { ROLL_STAMP, ROLL_GRAIN, ROLL_LEAKS, ROLL_BORDER, ROLL_FOCUS, ROLL_ZONE, ROLL_SCREEN, ROLL_STYLE, ROLL_WIND, ROLL_COLOR, ROLL_LIVE, ROLL_OPTIONS };
#define ROLL_EFFECTS 4      /* STAMP..BORDER: they end with the roll, the others are preferences */
#define ROLL_WIND_CLICKS 3  /* dial clicks, within a short time, that wind the film */

struct roll {
    int size;       /* 0 (OFF), 12, 24, 27, 36 or 72 */
    int slot;       /* the roll's recipe: 0 none, 1..7 C1..C7 */
    int left;       /* exposures left; 0: no roll in progress */
    int test_size;  /* 0, or an exposure count a new roll takes instead of size */
    int options[ROLL_OPTIONS];
    char look[ROLL_FILE];   /* kept for SD cards that hold them: the roll's recipe file, "" none */
    char was[ROLL_FILE];    /* the recipe file loaded before the roll, "" none */
    int was_slot;           /* and its slot: 0 BASE, 1..7 */
    int diptych;            /* two pictures make one */
    int paused;             /* the roll is kept but it does not run */
    int unwound;            /* WIND: a picture was taken and the film is not advanced yet (saved) */
    int wind_clicks;        /* rear dial clicks of the wind so far (not saved) */
    int wind_pending;       /* WIND: a full press reached the camera and its shot is not counted yet (not saved):
                             * 1 the film counts as unwound, 2 it was wound meanwhile */
    int winder;             /* the body has a dial to wind with (not saved): without one WIND does nothing */
};

extern const unsigned char roll_option_counts[ROLL_OPTIONS];

enum roll_shot { ROLL_SHOT_NONE, ROLL_SHOT_COUNTED, ROLL_SHOT_FINISHED };

int roll_valid_size(int size);
/* Exposures are left and ROLL is not OFF. With OFF chosen the roll is over
 * for everyone, but its count stands until roll_settle: a menu that shows
 * each choice as the cursor passes it can pass OFF without ending the roll. */
int roll_active(const struct roll *roll);
/* Active and not paused: the roll counts, locks and shows. */
int roll_running(const struct roll *roll);
/* The menu has closed with OFF chosen: 1 when that ended a roll. */
int roll_settle(struct roll *roll);
/* A new roll of the chosen size, running, whatever roll was in progress; of
 * ROLL_DEFAULT exposures when ROLL is OFF. */
void roll_start(struct roll *roll);
/* One exposure. The last one finishes the roll; a paused roll takes none. */
enum roll_shot roll_shot(struct roll *roll);
/* END ROLL & RESET: the roll in progress, its recipe and its effects end; the
 * shots taken stay, and so do ROLL and WIND. */
void roll_reset(struct roll *roll);
/* Leave a running roll, or run a paused one again: 1 when that changed it. */
int roll_pause(struct roll *roll, bool pause);
/* Playback stays locked while the roll runs. */
int roll_playback_locked(const struct roll *roll);
/* An effect's override while the roll runs: the option's index, or 0. */
int roll_override(const struct roll *roll, int option);

/* ---- WIND (options[ROLL_WIND]): the next shot waits for the film to be advanced. ---- */

int roll_winds(const struct roll *roll);        /* the roll runs with WIND on a body that can wind */
int roll_wind_blocks(const struct roll *roll);
/* After a counted shot: the film needs winding, unless a DIPTYCH pair is open
 * (the pair's second picture rides on the same wind), the roll ended, or the
 * film was already wound while the shot was pending. A shot taken while unwound
 * (the block did not hold) leaves it unwound. Clears the pending shot. */
void roll_wind_after_shot(struct roll *roll, int pair_open);
/* One rear dial click (either way): 1 when it completes a wind. */
int roll_wind_click(struct roll *roll);
/* A full press went through to the camera. Until its shot is counted the film counts as
 * unwound (the dial winds, a second full press is refused); 0 when nothing was marked. */
int roll_wind_shot_pending(struct roll *roll);
/* The pending shot took no picture: the film is as it was before the press. */
void roll_wind_shot_dropped(struct roll *roll);
/* The clicks and a pending shot start over; with WIND switched the film is wound. */
void roll_wind_reset(struct roll *roll);

#endif
