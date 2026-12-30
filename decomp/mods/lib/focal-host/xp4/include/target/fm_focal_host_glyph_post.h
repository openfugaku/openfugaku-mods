/* The glyph job on its way to the UI task.
 *
 * Stock's font engine (UILIB's overlay: configure a font, measure a glyph, rasterize it) has one workspace and no lock.
 * Stock calls it from its `uilib` task only (X-S10 3.11). The glyph job calls it from
 * the UI task, which runs before `uilib` on the same core and so can start while stock is inside a call. A second call
 * then empties the workspace under stock's, stock reads its glyph through a null pointer, and the camera stops.
 * Between two of stock's calls the engine is free for the job: the workspace lives for one call, and lib/glyphs-xpp puts
 * stock's configuration back.
 *
 * So the job starts only outside stock's calls. It never waits for one on the UI task, where `uilib` could not finish it:
 * it goes away, and stock queues it again on its way out. A stock call takes far less than a frame, but for one: a new
 * language with another font file reads the file from flash. The menu's missing letters come when it is over.
 *
 * The renderer has one job and counts it as posted until its last run has ended, so here a job must never get lost and
 * never run twice for one post. focal-host/tests/interleave/glyph_post_interleave_check.c runs the tasks against each other. */
#ifndef FM_FOCAL_HOST_GLYPH_POST_H
#define FM_FOCAL_HOST_GLYPH_POST_H

/* The UI task: queue the job. A MENU press right after power-on asks for letters before stock has set its font up
 * (X-S10: up to half a second earlier); such a job stays here and is queued as soon as the font is there. */
void FM_FocalHostXp4_glyphPost(void (*job)(void));
/* Any task, wherever the runtime passes by anyway: queue a job that came before the font, or found the queue full. One
 * that was turned away waits for stock's way out; asking at every turn of the UI task would keep `uilib` from getting
 * there. Two ticks of the kernel later it is queued here too, so that nothing hangs on a way out that never comes. */
#define FM_FOCAL_GLYPH_LOOK_AGAIN_MS 20u
void FM_FocalHostXp4_glyphPostWaiting(void);

/* Asked on the UI task: stock may be inside its font engine. A no holds until the UI task sleeps or waits. After a yes,
 * stock's side calls FM_FocalHostXp4_glyphStockDone when it is out. The body's part answers: font-marks/ where stock's
 * calls are marked, font-unmarked/ elsewhere, which always says no: there the job can start inside one. */
int FM_FocalHostXp4_fontInUse(void);
void FM_FocalHostXp4_glyphStockDone(void);
/* Whether the marks are in stock's code now: the engine is part of an overlay that is loaded after the start. A body
 * without marks says yes. */
int FM_FocalHostXp4_fontMarked(void);

#endif
