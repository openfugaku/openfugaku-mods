#ifndef FOCAL_RUNTIME_PICTURES_H
#define FOCAL_RUNTIME_PICTURES_H

/* The Focal runtime's frames provider (struct FM_FocalFrames,
 * fm_focal_host.h) on a body with no surface of the mod's own: frames are
 * stock display pictures (focal_picture_frames.h), text comes from glyphs
 * baked into read-only data (fm_baked_pages.h) or, where the app names a
 * glyph source (struct Focal_RuntimePicturesGlyphSource), from a cache the
 * source fills at run time. An app names Focal_RuntimePictures_frames in
 * its struct FM_FocalPage.
 *
 * Everything the provider holds while a page is open (the glyph cache's
 * bookkeeping, the batch and one strip's paint buffer) is taken with
 * FM_FocalHost_allocate when the runtime asks for storage and given back
 * when it retires it. Closed, the provider holds nothing.
 *
 * The page follows the display stock draws (rear screen, viewfinder): on a
 * change its pictures are made again for the new display, and a canvas of
 * another size becomes the runtime's screen size (FM_FocalHost_setScreenSize),
 * so the page is laid out again and drawn whole. Until then nothing is
 * drawn. A display whose strips do not fit the paint buffer fails the
 * display, and the runtime closes the page. Keys are the app's throughout.
 *
 * Time is the kernel's, the clock of the keys' event times
 * (FM_FocalHost_timestampMs), and the frames are still: a scroll lands at
 * once. While the shown page waits for time, the UI task gives it a frame
 * every frame_ms (the frame clock in runtime_pictures.c); while its layout
 * waits for a glyph source's glyphs, the same clock ends that wait at its
 * time when no display update did (a screen whose display updates stop);
 * at rest and closed nothing runs.
 *
 * Focal_RuntimePictures_updateEnd runs on the task that ends stock's
 * display update; everything else on stock's UI task, the runtime's. */

#include <stdint.h>
#include "fm_focal_host_frame.h"
#include "focal_ui.h"
#include "x70_glyphs.h"

struct Focal_VectorAsset;
struct x70_vector_atlases;
struct x70_vectors;

/* The artwork of a page: who fills atlas cells for the vectors a layout
 * draws (struct Focal_VectorAsset: id, height, paint set) and where a
 * cell's pixels are. `prepare` runs on the UI task after each layout, with
 * every vector the layouts since the page's storage was created asked for,
 * and answers the atlases the frame draws from; a vector it has no cell
 * for draws nothing. Without artwork an image draws as a box of its tint. */
struct Focal_RuntimePicturesArtwork {
    const struct x70_vector_atlases *(*prepare)(const struct Focal_VectorAsset *assets,
                                                unsigned int count);
    /* The alpha bytes of a cache's page (Focal_VectorPixels). */
    const unsigned char *(*pixels)(const struct x70_vectors *cache, unsigned int page);
    /* For a presenter that draws from textures: `name` is the texture it
     * made of the cache's page, 0 when that texture is gone. Null for
     * artwork that is drawn from its pixels only. */
    void (*textured)(const struct x70_vectors *cache, unsigned int page, unsigned int name);
    /* A number that is another one whenever the bytes `pixels` answers for
     * the cache's page changed (never 0): a presenter makes its texture of
     * the page again only then. Null: the page counts as changed with
     * every frame. */
    unsigned int (*generation)(const struct x70_vectors *cache, unsigned int page);
};

/* Where a glyph source is asked to draw (struct Focal_RuntimePicturesGlyphSource):
 * in the runtime's frame step, or at the end of a stock display update. */
enum {
    FOCAL_RUNTIME_PICTURES_SERVE_STEP = 0,
    FOCAL_RUNTIME_PICTURES_SERVE_UPDATE = 1,
};

/* Glyphs drawn at run time into a cache of the source's own pages (a body's
 * resident font), in place of the baked glyphs. Without one (the member
 * 0) the provider draws from the baked glyphs only, as before. With one it
 * draws from the baked glyphs while `font` answers 0 (no font yet, or one
 * the source does not draw), and for the rest of an open page after the
 * source failed; otherwise from the source's cache, which it gives the
 * glyphs each layout found missing and lays the page out again when they
 * came. Every function runs where the provider's layout and draw run, the
 * tree held (frame step or draw claim). */
struct Focal_RuntimePicturesGlyphSource {
    /* The font the source draws with now, a number that changes with it, or
     * 0 while it draws none. */
    unsigned int (*font)(void);
    /* Give `cache` the source's memory, empty: 0, or nonzero to keep the
     * baked glyphs. */
    int (*attach)(struct x70_glyphs *cache);
    /* Before a layout: 1 when the cache was emptied (the font changed), 0
     * when not, <0 when it could not be now. */
    int (*follow)(void);
    /* Draw the glyphs `wants` holds into the cache, `where` one of
     * FOCAL_RUNTIME_PICTURES_SERVE_*: 1 when the cache changed (the page is
     * laid out again), 0 when it did not, 2 when not here (the wants stay
     * for a later serve), <0 when the source failed (the baked glyphs come
     * back for the open page). */
    int (*serve)(struct x70_glyph_wants *wants, int where);
    /* The open page's text changed to the source's cache (1) or to the
     * baked glyphs (0), before the layout that follows; may be 0. */
    void (*active)(int stock);
};

/* Another way to put the page on the screen than strips painted by the
 * processor: the body's graphics unit, say. With a presenter set, a shown
 * page is offered to it once per showing; while it has the page no strip is
 * painted and stock holds no picture of the page. When it does not take
 * the page, or gives it up later, the page is painted as strips from then
 * on, whole, until it is hidden: a frame is never part strips and part
 * presenter. Every function runs on the UI task, or on the task where a
 * glyph source draws (lock and unlock only).
 *
 * The glyph cache: a presenter makes its own copy (textures) of the cache's
 * pages when it draws a frame it was given for the first time, and draws
 * that frame from the copy afterwards. The provider changes the cache only
 * between `lock` and `unlock`, and keeps the pages a frame reads until
 * `drawn` answers 1. batch->glyph_uploaded is cleared, under the lock, when
 * the cache became another one: every page is copied again then. */
struct Focal_LayerGL;
struct Focal_RuntimePicturesPage {
    /* The batch of the laid-out page and what it draws from. They change
     * only between `lock` and `unlock`. */
    struct Focal_LayerGL *batch;
    struct x70_glyphs *glyphs;
    /* A number for what the cache's pages hold (never 0): the same number
     * on a later page says its cache is this one, with the same glyphs at
     * the same places plus what the cache marked changed since. A presenter
     * that keeps its textures past a page sends such a cache's changes
     * only. */
    unsigned int glyph_epoch;
    /* The baked pages' bytes (Focal_RuntimePicturesConfig.pages_bytes). */
    unsigned int pages_bytes;
    /* The atlases the batch was built with, 0 without artwork. */
    const struct x70_vector_atlases *const *atlases;
    const struct Focal_RuntimePicturesArtwork *artwork;
    /* The strip paint buffer, unused while the presenter has the page. */
    void *scratch;
    unsigned int scratch_bytes;
};
struct Focal_RuntimePicturesPresenter {
    /* Take a shown page. 0, or nonzero when it cannot be presented: the
     * strips then paint the page until it is hidden, and the next showing
     * asks again. The same holds after a failure. */
    int (*show)(const struct Focal_RuntimePicturesPage *page);
    /* Give the page up: nothing of it is on the screen or in use when this
     * returns. */
    void (*hide)(void);
    /* Around every change of the batch while the presenter has the page. */
    void (*lock)(void);
    void (*unlock)(void);
    /* The batch was built for a page of `width` by `height`: show it. 0,
     * or nonzero when the presenter cannot go on (hide follows). Where the
     * output's frame (FM_StockDisplay_imageFrame) is not that size, the
     * batch is built in the frame's pixels (its viewport_width,
     * viewport_height and viewport_scale say so) and fills the output. */
    int (*frame)(unsigned int width, unsigned int height);
    /* Any task: the presenter cannot go on and the page is not shown. */
    int (*failed)(void);
    /* 1 once the presenter has drawn the last frame it was given: it has
     * its own copy of every glyph page that frame reads, and the cache's
     * pages may change. */
    int (*drawn)(void);
};

/* The UI task: the presenter of the pages from now on, or 0 for strips only
 * (the default). A page that is open goes to it, or back to the strips, at
 * its next layout. */
void Focal_RuntimePictures_setPresenter(const struct Focal_RuntimePicturesPresenter *presenter);

struct Focal_RuntimePicturesConfig {
    /* Baked glyphs and their pages, as bake.py --pages writes them. */
    const struct x70_glyph *glyphs;
    unsigned int glyph_count;
    const unsigned char *pages;
    unsigned int pages_bytes;
    /* Rows of one strip: the paint buffer is the canvas width by this. */
    int strip_rows;
    /* The stock display layer of the pictures (0 is on top). */
    int layer;
    /* The least milliseconds between two frames while something on the
     * page waits for time; 0 for the provider's 40. */
    unsigned int frame_ms;
    /* The page's artwork, or 0 for none. */
    const struct Focal_RuntimePicturesArtwork *artwork;
    /* Glyphs drawn at run time, or 0 for the baked glyphs alone. */
    const struct Focal_RuntimePicturesGlyphSource *glyph_source;
};

/* Before FM_FocalHost_attachPage. `config` stays the caller's. */
void Focal_RuntimePictures_configure(const struct Focal_RuntimePicturesConfig *config);

extern const struct FM_FocalFrames Focal_RuntimePictures_frames;

/* The end of a stock display update (FM_StockDisplay_updateEnd, which has
 * one subscriber, the mod): tells the runtime stock drew a frame, follows
 * a change of display, and paints strips an earlier frame left waiting. */
void Focal_RuntimePictures_updateEnd(void);
/* 1 while glyphs a layout asked the glyph source for are not drawn yet (a
 * source that draws only at an update's end): the page laid out with them
 * is still to come. */
int Focal_RuntimePictures_glyphsPending(void);
/* Forgets the glyphs asked for and not drawn yet: for an app that laid a
 * page out ahead and gave it up before they came. The next layout asks for
 * what it misses itself; without this the page shown next would wait for
 * the given-up page's glyphs. The frame step's task, outside a step. */
void Focal_RuntimePictures_glyphsForget(void);

/* Where a frame's time goes, for an app that asks (a DIAGNOSTICS page, an
 * emulator run): Focal_RuntimePictures_timesMark names a counter and starts
 * a measurement; from then the provider notes the counter at the first
 * time each stage is reached and counts every time. Without a mark (the
 * counter 0) nothing is read. The stages of a frame: `begin`, the runtime's
 * frame step starts the layout; `laid`, the layout is done; `built`, the
 * batch is built from it (glyph work lies between the two); `asked`, the
 * frame is given to the presenter or painted as strips. A presenter adds
 * the frame of its session that first drew a batch given since the mark
 * (`unit_frame`, the session's frame count then plus 1; 0 for none), where
 * the session's own counter rings tell that frame's times. */
struct Focal_RuntimePicturesTimes {
    uint64_t (*counter)(void);
    uint64_t mark, begin, laid, built, asked, last_asked;
    uint32_t layouts, builds, asks, waits;
    uint32_t unit_frame, unit_frames;
};
extern struct Focal_RuntimePicturesTimes Focal_RuntimePictures_times;
void Focal_RuntimePictures_timesMark(uint64_t (*counter)(void));

/* One change of stock's display the frames followed: where (at the end of
 * a display update or in the frame step), stock's display after it,
 * Focal_PictureFrames_follow's answer, and the canvas and strips. */
enum {
    FOCAL_RUNTIME_PICTURES_FOLLOW_UPDATE = 1,
    FOCAL_RUNTIME_PICTURES_FOLLOW_STEP = 2,
    FOCAL_RUNTIME_PICTURES_FOLLOWS = 4,
};
struct Focal_RuntimePicturesFollow {
    uint32_t where, output;
    int32_t result;
    uint32_t width, height, strip_rows, strips;
};

/* For checks and emulator runs. */
struct Focal_RuntimePicturesState {
    uint32_t storage_bytes, paint_bytes; /* what an open page holds */
    uint32_t width, height, strip_rows, strips;
    uint32_t opens, storages, releases;
    uint32_t layouts, draws, painted_frames, update_draws;
    /* The last draw's waiting strips, stock's pictures now, and the glyphs
     * layouts asked for that the baked font lacks, with the first of them
     * (its code point and its X70_GLYPH_SIZE). */
    uint32_t left, pictures, missing_glyphs, missing_code, missing_size;
    uint32_t revision, drawn_revision;
    /* Vectors a page planned ahead; cells are filled at layout only. */
    uint32_t planned_vectors;
    int32_t error;
    /* Compositions asked for after a frame painted outside a display
     * update, and the open page's stock pictures so far: created,
     * destroyed, given new pixels in place. */
    uint32_t composes, created, destroyed, updated;
    /* Stock's display the frames are for, the changes of display followed
     * (the last FOCAL_RUNTIME_PICTURES_FOLLOWS of them logged), and how
     * often the runtime's screen took another size. */
    uint32_t output, follows, resizes;
    struct Focal_RuntimePicturesFollow follow_log[FOCAL_RUNTIME_PICTURES_FOLLOWS];
    /* The frame clock: times it started, its passes on the UI task, those
     * that parked the task for a tick, the frames it asked the runtime
     * for, and posts the UI task refused. */
    uint32_t clock_starts, clock_passes, clock_parks, clock_frames, clock_refused;
    /* The kernel's time when the clock last stopped. */
    uint32_t clock_stop_ms;
    /* The glyph source (Focal_RuntimePicturesConfig.glyph_source): 1 while
     * the open page draws from its cache; times the cache was attached,
     * given back to the baked glyphs, emptied by the source's font; serves
     * per place (frame step, update end), those that changed the cache,
     * were refused for the place, failed; layouts whose draw waited for
     * glyphs. */
    uint32_t source_active, source_attaches, source_detaches, source_flushes;
    uint32_t source_serves[2], source_changed, source_later, source_failures, source_waits;
    /* Layouts drawn without glyphs the source had not drawn in time (none
     * since a page whose glyphs do not come in time goes to the baked
     * glyphs whole), and those times: the page's glyphs overflowed the
     * cache or the source left some out. */
    uint32_t source_late, source_overloads;
    /* Layouts that measured the whole page again because a source's glyphs
     * came (every arrival does, whether or not the layout before it
     * measured anything). */
    uint32_t source_remeasures;
    /* Glyph waits the frame clock ended at their time (no display update
     * had brought the glyphs or tried the layout again by then). */
    uint32_t source_wait_ends;
    /* The presenter: pages it took, frames it was given, pages it did not
     * take or gave up (painted as strips from there), and whether it has
     * the page now. */
    uint32_t presenter_shows, presenter_frames, presenter_refused, presenting;
    /* Open pages handed to another presenter or to the strips. */
    uint32_t presenter_changes;
    /* Pages a presenter took from the strips whose pictures went after its
     * first frame was drawn. */
    uint32_t kept_releases;
};
extern struct Focal_RuntimePicturesState Focal_RuntimePictures_state;

#endif
