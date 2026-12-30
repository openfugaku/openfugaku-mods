/* How long a frame holds for its glyphs, and when the glyph job that brings
 * them is late to start. Pure policy: the renderer supplies the clock and how
 * long the job has waited (its FM_PostDeadline, stamped after the post). The
 * job is posted once and never again. */
#ifndef FM_FOCAL_GLYPH_WAIT_H
#define FM_FOCAL_GLYPH_WAIT_H

#define FM_FOCAL_GLYPH_WAIT_MS 2000u
/* The shorter wait of a frame that moves without a finger. */
#define FM_FOCAL_GLYPH_MOTION_HOLD_MS 200u
/* A posted job that has not started by then fails the runtime
 * (FM_FOCAL_ERROR_GLYPH_JOB_NOT_RUN). Longer than the wait: stock can keep
 * UILIB for seconds, as in a capture. */
#define FM_FOCAL_GLYPH_JOB_RUN_MS 5000u

/* Hold the frame, or (past the wait) draw the glyphs blank: late once per
 * wait, then drawn; their layers draw again when they arrive. A job posted
 * and not started by its deadline is an error. */
enum FM_FocalGlyphWaitAction {
    FM_FOCAL_GLYPH_WAIT_HOLD, FM_FOCAL_GLYPH_WAIT_LATE, FM_FOCAL_GLYPH_WAIT_DRAW, FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN
};

struct FM_FocalGlyphWait {
    unsigned int active, start_ms, revision, opening, generation, late;
    /* How long the held frame may wait; 0 means FM_FOCAL_GLYPH_WAIT_MS. */
    unsigned int limit_ms;
};

/* A frame drew `revision` of screen `opening` with blank glyphs at `now`,
 * while the posted job had waited `job_waited_ms` to start (0 when none
 * waits). Each content revision, each screen and each display owner
 * generation gets the whole wait: a wait left from a hidden frame or the old
 * output must not cut the next one's short (kit 137 Q failed 100 ms after it
 * opened). */
enum FM_FocalGlyphWaitAction FM_FocalGlyphWait_blank(struct FM_FocalGlyphWait *wait, unsigned int now,
                                                 unsigned int revision, unsigned int opening,
                                                 unsigned int generation,
                                                 unsigned int job_waited_ms);

/* Whether a frame FM_FocalGlyphWait_blank said to hold is held although it is in
 * motion, and for how long. Never one a finger moves: holding stalls touch and
 * layout for 100+ ms, so it is drawn blank while UILIB rasterizes and again on
 * arrival. Other motion (a page a key pushed, a key's scroll) holds briefly: a
 * push's slide starts when its first frame is shown, and a pushed list of names
 * without their lowercase letters looked broken (LOAD RECIPE, camera). */
int FM_FocalGlyphWait_holdMoving(struct FM_FocalGlyphWait *wait, unsigned int now,
                                 int moving, int touched);

/* 1 while a frame wait begun by FM_FocalGlyphWait_blank still holds at `now`. */
int FM_FocalGlyphWait_holding(const struct FM_FocalGlyphWait *wait, unsigned int now);

/* Milliseconds until a held frame's wait ends (`holding`) or the posted job's
 * start is due (`job_left_ms`, ~0u when none waits), the nearer; 0 once one
 * has passed, ~0u with neither ahead. A wait whose start is newer than `now`
 * has all of it left. */
unsigned int FM_FocalGlyphWait_deadline(const struct FM_FocalGlyphWait *wait, unsigned int now,
                                      int holding, unsigned int job_left_ms);

#endif
