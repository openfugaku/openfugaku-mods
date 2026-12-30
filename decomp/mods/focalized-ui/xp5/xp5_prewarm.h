#ifndef FOCALIZED_XP5_PREWARM_H
#define FOCALIZED_XP5_PREWARM_H

/* The menu made ready before its first opening on X-Processor 5 bodies
 * (prewarm.c).
 *
 * MENU/OK's first press mounts the app and lays the whole menu out, the
 * layout asks stock's font for its glyphs, which stock's engine draws only
 * at the end of one of its display updates, and the page is drawn when
 * every round of them has come: the first opening took several of stock's
 * display updates, every later one none. With the camera idle the same
 * steps are taken ahead, one per display update of stock's, so that the
 * first press finds what a later one finds: the app mounted at its start,
 * its glyphs in the cache, and (RENDERER GRAPHICS UNIT) a resting session
 * of the graphics unit.
 *
 * Each step runs on stock's UI task and is short; none starts unless the
 * app is closed, stock's shooting display was at rest when the first one
 * began and still shows the same screen, and no key came for
 * FOCALIZED_XP5_PREWARM_QUIET_MS (counted from the settings being read
 * when no key came at all). A key puts the rest off for that long
 * again; MENU/OK ends it (the opening does what is left, as it always
 * did). A step under way is not interrupted: the longest is the mount. */
#include <stdint.h>

#ifndef FOCALIZED_XP5_PREWARM_QUIET_MS
#define FOCALIZED_XP5_PREWARM_QUIET_MS 2000u
#endif
/* Layouts asked for arriving glyphs before the rest is left to the opening
 * (a page asks in up to four rounds), and tries of the graphics unit. */
#define FOCALIZED_XP5_PREWARM_ROUNDS 6u
#define FOCALIZED_XP5_PREWARM_UNIT_TRIES 5u

enum Focalized_Xp5PrewarmStage {
    FOCALIZED_XP5_PREWARM_WAITING = 0, /* nothing done yet */
    FOCALIZED_XP5_PREWARM_MOUNTED,     /* mounted; glyph rounds and the unit */
    FOCALIZED_XP5_PREWARM_DONE,        /* ready, or the menu was opened first */
    FOCALIZED_XP5_PREWARM_OFF,         /* not for this start (MENU STYLE STOCK, a refused mount) */
};

enum Focalized_Xp5PrewarmStep {
    FOCALIZED_XP5_PREWARM_NONE = 0,
    FOCALIZED_XP5_PREWARM_MOUNT,  /* mount the app at its start (its first layout) */
    FOCALIZED_XP5_PREWARM_UNIT,   /* open the graphics unit's session ahead */
    FOCALIZED_XP5_PREWARM_LAYOUT, /* glyphs came: mount again, which lays the hidden app out with them */
    FOCALIZED_XP5_PREWARM_FINISH, /* nothing is left */
    FOCALIZED_XP5_PREWARM_LEAVE,  /* nothing to prepare on this start */
};

/* What a decision reads (prewarm.c gathers it; a check gives its own). */
struct Focalized_Xp5PrewarmInputs {
    /* The kernel's milliseconds now. */
    uint32_t time_ms;
    /* The saved settings were read (or there are none to read), MENU/OK
     * opens the app, the app is closed, stock still shows the screen the
     * first step found at rest (1 before that step). */
    uint8_t settings_known, fujimod, closed, still;
    /* RENDERER is GRAPHICS UNIT, and a session of it is kept already. */
    uint8_t unit_wanted, unit_kept;
    /* The app is mounted at its start (after the mount step: no longer
     * means it was retired, and the opening mounts it as it always did). */
    uint8_t mounted;
    /* The pictures provider's counts: glyph serves that changed the cache
     * and layouts; and whether glyphs a layout asked stock's font for are
     * still to be drawn. */
    uint32_t glyph_serves, layouts, glyphs_pending;
};

/* For checks and emulator runs. */
struct Focalized_Xp5PrewarmState {
    uint32_t stage;
    /* The time the quiet runs from (the last key; before any, the settings
     * becoming known), and whether there is one. */
    uint32_t key_ms, keyed;
    /* The provider's counts when the last step was taken. */
    uint32_t seen_serves, seen_layouts;
    uint32_t rounds, unit_tries, unit_done;
    /* Display updates seen, passes posted to the UI task and run, steps
     * taken of each kind (enum Focalized_Xp5PrewarmStep), steps put off
     * (a key within the quiet time, stock not at rest), and posts refused. */
    uint32_t updates, posts, passes, steps[6], put_off, not_at_rest, post_refused;
    /* How the mount and the last unit step answered, the kernel's
     * milliseconds each kind of step took at most, and when it finished. */
    int32_t mount_result, unit_result;
    uint32_t step_ms_max[6], finished_ms, superseded;
    /* Stock's shooting screen state word at the first step. */
    uint32_t screen;
    uint32_t posted;
};
extern struct Focalized_Xp5PrewarmState Focalized_xp5PrewarmState;

/* The next step, with nothing done: pure, for the check. */
enum Focalized_Xp5PrewarmStep Focalized_xp5PrewarmDecide(const struct Focalized_Xp5PrewarmState *state,
                                                         const struct Focalized_Xp5PrewarmInputs *inputs);
/* A step was taken (`ok`: it did what it is for; a mount or a unit step
 * that answered "not now" is tried again): the state after it. */
void Focalized_xp5PrewarmTook(struct Focalized_Xp5PrewarmState *state,
                              const struct Focalized_Xp5PrewarmInputs *inputs,
                              enum Focalized_Xp5PrewarmStep step, int ok);

/* ---- The other tabs' glyphs, ahead ------------------------------------------
 *
 * The first visit of a tab, or of a tab's further screen, waited for stock's
 * font again: its engine draws only at the end of stock's display updates
 * (three or four a second), a page asks in one to three rounds, and nothing
 * is drawn before the last has come (0.15 to 1.15 s where a visited tab
 * takes 0.07 to 0.12 s; emulator). Which glyphs a page needs, at which
 * condensed widths, only its layout knows.
 *
 * So the layouts are made ahead, hidden, as the first page's is: once the
 * menu is ready (the steps above are done) and whenever it has been closed,
 * under the same rule (closed, stock's shooting display at rest, no key for
 * the quiet time, one step per display update, each on stock's UI task), the
 * app is mounted at one place after another: each other tab, then each
 * tab's further screens (focus on the first row of its second, third and
 * fourth screen).
 * A place whose layout asks stock's font is mounted again when its glyphs
 * came, until it asks for none. At the end the app is mounted at its real
 * start again, so an opening finds it there.
 *
 * A key ends the place at once (the session's start is the real one from
 * that moment: MENU/OK opens where it always did, with a mount of its own)
 * and the work goes on from that place after the quiet time. The glyph cache
 * is never filled to where a page's glyphs would push others out: at
 * FOCALIZED_XP5_AHEAD_GLYPHS the rest is left to the visits. */
#define FOCALIZED_XP5_AHEAD_ROUNDS 5u
#define FOCALIZED_XP5_AHEAD_GLYPHS 400u
#define FOCALIZED_XP5_AHEAD_SCREENS 4u /* a tab's first screen and three more */

enum Focalized_Xp5AheadStep {
    FOCALIZED_XP5_AHEAD_NONE = 0,
    FOCALIZED_XP5_AHEAD_PLACE,   /* mount at the next place */
    FOCALIZED_XP5_AHEAD_LAYOUT,  /* its glyphs came: mount there again */
    FOCALIZED_XP5_AHEAD_ADVANCE, /* the place asks for nothing more: the next one (no mount) */
    FOCALIZED_XP5_AHEAD_RESTORE, /* nothing is left: mount at the real start */
    FOCALIZED_XP5_AHEAD_STEPS,
};

struct Focalized_Xp5AheadInputs {
    uint32_t time_ms;
    /* The menu is ready and draws with stock's font, MENU/OK opens the app,
     * the app is closed, stock shows the screen the last full read found at
     * rest. */
    uint8_t ready, fujimod, closed, still;
    uint32_t glyph_serves, glyphs_pending;
    /* Glyphs in the cache, and places there are (0 until the tree is read). */
    uint32_t glyphs, places;
};

struct Focalized_Xp5AheadState {
    /* The place worked on (0-based) and, plus one, the place the app is
     * mounted at now (0: its real start, or wherever its last opening left
     * it). */
    uint32_t place, aim;
    /* A full read found stock at rest since the last key, and its screen. */
    uint32_t rested, screen;
    /* The app was mounted at a place since it was last at its real start. */
    uint32_t displaced;
    uint32_t rounds, seen_serves;
    /* Nothing is left for this start. */
    uint32_t finished, finished_ms, stopped_full;
    uint32_t steps[FOCALIZED_XP5_AHEAD_STEPS], skipped, not_at_rest, keys, posts, passes, posted;
    uint32_t step_ms_max, glyphs_before, glyphs_after;
    /* The root's tabs, counted on the UI task at the first step (0 before:
     * one place is assumed until then, so that the step comes). */
    uint32_t tabs;
};
extern struct Focalized_Xp5AheadState Focalized_xp5AheadState;

/* Pure, for the check: the next step, and the state after a step
 * (`ok`: a mount that mounted; 0 for a place that is not there, which is
 * skipped). `key_ms`/`keyed` are the pre-warm's (the last key). */
enum Focalized_Xp5AheadStep Focalized_xp5AheadDecide(const struct Focalized_Xp5AheadState *state,
                                                     const struct Focalized_Xp5AheadInputs *inputs,
                                                     uint32_t key_ms, uint32_t keyed);
void Focalized_xp5AheadTook(struct Focalized_Xp5AheadState *state, const struct Focalized_Xp5AheadInputs *inputs,
                            enum Focalized_Xp5AheadStep step, int ok);
/* Place `index` of `tabs` tabs: its tab and the screen of it (0: the first).
 * Tab 0's first screen is the start and no place. 0 when there is none. */
int Focalized_xp5AheadPlaceOf(unsigned int index, unsigned int tabs, unsigned int *tab, unsigned int *screen);
/* The tree's nodes of place `index`: its tab's page and the row to focus
 * (FM_MENU_NONE: the page's own first). 0 when the tab or the screen is not
 * there. UI task. */
int Focalized_xp5AheadPlaceNodes(unsigned int index, uint32_t *page, uint32_t *row);
/* The place the session's start is at now, plus one; 0: the real start
 * (session.c asks at every mount and for the start's key). */
unsigned int Focalized_xp5AheadAim(void);
/* MENU/OK opens the app (style.c, before its mount): glyphs a place that a
 * key ended still asks stock's font for are forgotten, or the opening's
 * page would wait for them. UI task. */
void Focalized_xp5AheadOpening(void);
/* Glyphs in the cache of stock's font (glyphs.c). */
unsigned int Focalized_xp5GlyphsCached(void);

/* The end of a display update of stock's (camera.c). */
void Focalized_xp5PrewarmUpdate(void);
/* A key, a dial or a state of the body among stock's UI messages (session.c). */
void Focalized_xp5PrewarmKey(void);
/* One full read of stock (session.c): 1 with stock's shooting display at
 * rest, and its shooting screen state word then. */
int Focalized_xp5RestRead(unsigned int *screen);

#endif
