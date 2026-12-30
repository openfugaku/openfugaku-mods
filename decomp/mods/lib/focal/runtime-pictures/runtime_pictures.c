#include "focal_runtime_pictures.h"

#include "fm_baked_pages.h"
#include "fm_stock_display_image.h"
#include "fm_tasks.h"
#include "focal_assets.h"
#include "focal_layer_gl.h"
#include "focal_layer_tree.h"
#include "focal_layout_text.h"
#include "focal_picture_frames.h"
#include "focal_picture_strips.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include "fm_elapsed.h"

struct storage {
    struct x70_glyphs glyphs;
    /* Glyphs a layout asked for that the baked font lacks. Nothing takes
     * them: they say what to bake. */
    struct x70_glyph_wants wants;
    struct Focal_LayoutAssets layout_assets;
    struct Focal_Collector collector;
    struct Focal_LayerGL batch;
    struct Focal_PictureFrames frames;
    /* The atlases the batch was built with (the config's artwork), or 0. */
    const struct x70_vector_atlases *atlases;
    void *paint_block;
    uint32_t paint_pixels;
    unsigned int revision, drawn_revision;
    /* The batch is the laid-out tree's. */
    int built;
    /* The frames followed stock to a display whose canvas has another
     * size: the runtime's screen takes it at the next layout. */
    int resized;
    int error;
    /* The glyph source's (config->glyph_source): the cache is its, the
     * font it failed with for this page (0 none), glyphs came since the
     * last layout, and a frame drawn from its cache holds pages (until its
     * strips are painted). */
    int stock, arrived, frame_open;
    unsigned int source_failed;
    /* The source's font the cache was last attached or followed at. */
    unsigned int font;
    /* A layout waits for glyphs the source draws elsewhere: since when it
     * began, and since the cache last took glyphs for it (the kernel's
     * milliseconds). */
    int waiting;
    unsigned int wait_began, wait_since;
    /* The presenter did not take this page or gave it up: strips. */
    int strips_only;
    /* The batch was built for a presenter, in the output's pixels, and the
     * strips have the page now: it is built again for the canvas. */
    int rebuild;
    /* A presenter took a page the strips showed: their pictures stay on
     * stock's display until the presenter drew its first frame, so that no
     * composition shows the screen without the page. */
    int kept;
};

struct Focal_RuntimePicturesState Focal_RuntimePictures_state;

static const struct Focal_RuntimePicturesConfig *config;
static struct storage *storage;
static enum FM_FocalDisplayState display_state = FM_FOCAL_DISPLAY_CLOSED;
static int shown;
/* The presenter of the open page, the one asked for (a change is taken at
 * the next layout), and whether the presenter has the page. */
static const struct Focal_RuntimePicturesPresenter *presenter, *presenter_wanted;
static int presenting;
/* What the glyph cache's pages hold, for a presenter that keeps textures of
 * them past a page (struct Focal_RuntimePicturesPage.glyph_epoch): the
 * baked pages are always the same bytes; a source's cache is another one
 * with every attach. */
enum { GLYPH_EPOCH_BAKED = 1 };
static unsigned int source_epoch = GLYPH_EPOCH_BAKED;

/* Around a change of the glyph cache while a presenter has the page: it
 * draws on another task and makes its textures from the cache's pages. */
static void cache_lock(void)
{
    if (presenting) presenter->lock();
}

static void cache_unlock(void)
{
    if (presenting) presenter->unlock();
}

void Focal_RuntimePictures_configure(const struct Focal_RuntimePicturesConfig *value)
{
    config = value;
}

/* ---- Glyph source (config->glyph_source) -------------------------------- */

enum {
    /* The longest a layout waits for glyphs a source draws only at an
     * update's end before it draws without them (they come with a later
     * update and the page is laid out again then). Updates come about
     * three times a second and a page opening asks in up to four rounds
     * (names, then the levels its fitted texts condense to). */
    GLYPH_WAIT_MILLISECONDS = 2500,
    /* The longest a layout waits however many glyphs keep coming (a page
     * whose fitted texts condense in more rounds still draws by then, in
     * the baked glyphs if not in the source's). */
    GLYPH_WAIT_LIMIT_MILLISECONDS = 8000,
};

static const struct Focal_RuntimePicturesGlyphSource *glyph_source(void)
{
    return config ? config->glyph_source : 0;
}

/* The frame drawn from the source's cache has painted all its strips: its
 * pages may change again. */
static void glyph_frame_end(struct storage *s)
{
    if (s->frame_open) {
        s->frame_open = 0;
        x70_glyphs_frame_end(&s->glyphs);
    }
}

static int attach_baked(struct storage *s)
{
    const int result = FM_BakedPages_attach(&s->glyphs, config->glyphs, config->glyph_count,
                                            config->pages, config->pages_bytes, 0);
    if (!result && presenter) {
        /* A baked cache calls every page full, and a presenter makes a
         * texture of the rows a page says it uses: say how many rows of
         * each page are baked, so that no upload reads past the baked
         * bytes. The processor's drawer reads glyphs, not rows. */
        unsigned int index, rows = config->pages_bytes / X70_GLYPHS_PAGE;
        for (index = 0; index < X70_GLYPHS_PAGES; ++index) {
            const unsigned int have = rows > X70_GLYPHS_PAGE ? X70_GLYPHS_PAGE : rows;
            s->glyphs.page_state[index].shelf_y = (unsigned short)have;
            s->glyphs.page_state[index].shelf_height = 0;
            if (!have) s->glyphs.page_state[index].state = X70_GLYPH_PAGE_FREE;
            rows -= have;
        }
    }
    return result;
}

/* The tree held: the cache becomes the source's (`stock`) or the baked
 * glyphs again. Nothing drawn from the old cache is drawn again; the wants
 * start empty. */
static int switch_glyphs(struct storage *s, int stock)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    int result;
    glyph_frame_end(s);
    s->built = 0;
    s->wants.head = s->wants.tail = s->wants.dropped = 0;
    cache_lock();
    result = stock ? glyph_source()->attach(&s->glyphs) : -1;
    if (result) {
        if (stock) s->source_failed = glyph_source()->font();
        else if (s->stock) ++state->source_detaches;
        s->stock = 0;
        result = attach_baked(s);
    } else {
        s->stock = 1;
        s->font = glyph_source()->font();
        ++state->source_attaches;
        if (++source_epoch <= GLYPH_EPOCH_BAKED)
            source_epoch = GLYPH_EPOCH_BAKED + 1u;
    }
    /* Another cache: a presenter makes every page's texture again with its
     * next frame (the frame it shows meanwhile keeps the textures it has). */
    s->batch.glyph_uploaded = 0;
    cache_unlock();
    if (state->source_active != (uint32_t)s->stock) {
        state->source_active = (uint32_t)s->stock;
        if (glyph_source()->active) glyph_source()->active(s->stock);
    }
    return result;
}

/* The glyphs the source would have the cache in now differ from those it
 * is in: 1 for the source's, 0 for the baked, -1 when it stays. */
static int glyphs_wanted(const struct storage *s)
{
    const struct Focal_RuntimePicturesGlyphSource *source = glyph_source();
    unsigned int font;
    if (!source) return -1;
    font = source->font();
    if (s->stock && !font) return 0;
    if (!s->stock && font && font != s->source_failed) return 1;
    return -1;
}

/* The tree held: give the source the glyphs a layout found missing. 1 when
 * the cache changed (lay out again before drawing). */
static void state_error_set(struct storage *s);
static void presenter_settle(struct storage *s);

static int serve_glyphs(struct storage *s, int where)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    int result;
    unsigned int evictions;
    if (!s->stock || !x70_glyph_wants_pending(&s->wants)) return 0;
    presenter_settle(s);
    ++state->source_serves[where ? 1 : 0];
    evictions = s->glyphs.evictions;
    cache_lock();
    result = glyph_source()->serve(&s->wants, where);
    cache_unlock();
    /* Glyphs the built frame draws may have left the cache: it is not
     * drawn again, and everything is measured again. */
    if (s->glyphs.evictions != evictions) {
        s->built = 0;
        s->arrived = 2;
        FM_FocalHost_schedule();
    }
    if (result == 2) {
        ++state->source_later;
        return 0;
    }
    if (result < 0) {
        ++state->source_failures;
        s->source_failed = glyph_source()->font();
        if (switch_glyphs(s, 0)) {
            state_error_set(s);
            return 0;
        }
        /* Another font: everything is measured again. */
        s->arrived = 2;
        FM_FocalHost_schedule();
        return 1;
    }
    if (result == 1) {
        ++state->source_changed;
        if (!s->arrived) s->arrived = 1;
        /* Glyphs came: the wait goes on from here (up to its limit). */
        if (s->waiting) s->wait_since = FM_FocalHost_timestampMs();
        FM_FocalHost_schedule();
    }
    return result == 1;
}

static void state_error_set(struct storage *s)
{
    Focal_RuntimePictures_state.error = s->error = FM_FOCAL_ERROR_INVALID_CONFIG;
}

void Focal_RuntimePictures_setPresenter(const struct Focal_RuntimePicturesPresenter *value)
{
    /* Taken on the UI task: when a page's storage is made, and for an open
     * page at its next layout (presenter_change), under the frame step's
     * claim. */
    presenter_wanted = value;
    if (storage && value != presenter) FM_FocalHost_schedule();
}

/* ---- Presenter ----------------------------------------------------------- */

/* The presenter gives the page up, or the page goes: from here the page is
 * the strips' again, which paint it whole at their next draw. A refusal
 * asks for that draw itself (a layout follows it): it may come from a
 * display update of stock's with no key and no change of the tree behind
 * it, and the page's pictures were released when the presenter took it. */
static void presenter_leave(struct storage *s, int refused)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    if (presenting) {
        presenting = 0;
        state->presenting = 0;
        presenter->hide();
    }
    /* Kept pictures are the strips' again (painted whole), or go with the
     * page at the caller. */
    s->kept = 0;
    if (refused && !s->strips_only) {
        s->strips_only = 1;
        ++state->presenter_refused;
        Focal_PictureFrames_invalidate(&s->frames);
        s->rebuild = 1;
        FM_FocalHost_schedule();
    }
    if (s->strips_only && s->batch.viewport_scale) {
        /* The strips paint a batch built for the canvas. */
        s->built = 0;
        s->rebuild = 1;
        FM_FocalHost_schedule();
    }
}

/* The size the batch is built in. A presenter draws on the output itself:
 * its batch is in the pixels of the output's frame where they are not the
 * canvas's (a viewfinder). The strips paint the canvas, which stock scales. */
static void batch_size(struct storage *s)
{
    const unsigned int width = (unsigned int)Focal_PictureFrames_width(&s->frames);
    const unsigned int height = (unsigned int)Focal_PictureFrames_height(&s->frames);
    uint16_t frame_width = 0, frame_height = 0;
    if (presenter && shown && !s->strips_only)
        FM_StockDisplay_imageFrame(&frame_width, &frame_height);
    if (frame_width && frame_height && (frame_width != width || frame_height != height)) {
        s->batch.viewport_width = frame_width;
        s->batch.viewport_height = frame_height;
        s->batch.viewport_scale = 1;
    } else {
        s->batch.viewport_width = s->batch.viewport_height = 0;
        s->batch.viewport_scale = 0;
    }
}

static void note_pictures(const struct storage *s);

/* A frame drawn from the source's cache holds the cache's pages until the
 * presenter has made its textures of them: from then on it draws from the
 * textures, and the pages may change. */
static void presenter_settle(struct storage *s)
{
    if (presenting && s->frame_open && presenter->drawn())
        glyph_frame_end(s);
}

/* The presenter's first frame of a page it took from the strips is on the
 * output: the strips' pictures go. Under the frame step's claim. */
static int kept_due(const struct storage *s)
{
    return s->kept && presenting && presenter->drawn();
}

static void kept_release(struct storage *s)
{
    if (!kept_due(s))
        return;
    s->kept = 0;
    Focal_PictureFrames_hide(&s->frames);
    Focal_PictureFrames_show(&s->frames);
    note_pictures(s);
    ++Focal_RuntimePictures_state.kept_releases;
}

/* The presenter asked for differs from the open page's: the page goes to
 * the new one (or to the strips) with the layout that follows. The tree
 * held. */
static int presenter_change(struct storage *s)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    if (presenter_wanted == presenter) return 0;
    presenter_leave(s, 0);
    glyph_frame_end(s);
    if (shown && presenter_wanted && Focal_PictureStrips_pictures(&s->frames.strips) > 0) {
        /* A presenter takes a page that is on the screen: stock's pictures
         * of it stay until the presenter's first frame is drawn
         * (kept_release). */
        s->kept = 1;
    } else if (shown) {
        /* Stock's pictures of the page go; whoever has the page next paints
         * it whole. */
        Focal_PictureFrames_hide(&s->frames);
        Focal_PictureFrames_show(&s->frames);
        note_pictures(s);
    }
    Focal_PictureFrames_invalidate(&s->frames);
    presenter = presenter_wanted;
    s->strips_only = 0;
    s->built = 0;
    /* The baked cache's rows are told to a presenter (attach_baked). */
    if (!s->stock && attach_baked(s)) state_error_set(s);
    s->batch.glyph_uploaded = 0;
    ++state->presenter_changes;
    return 1;
}

/* Give the built batch to the presenter, when it `changed` since the
 * presenter's last frame or the presenter has no frame of the page yet.
 * 1 when the presenter shows the page, 0 when the strips have to. */
static int presenter_frame(struct storage *s, int changed)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    if (!presenter || !shown || s->strips_only)
        return 0;
    if (!presenting) {
        const struct Focal_RuntimePicturesPage page = {
            .batch = &s->batch, .glyphs = &s->glyphs,
            .glyph_epoch = s->stock ? source_epoch : GLYPH_EPOCH_BAKED,
            .pages_bytes = config->pages_bytes,
            .atlases = &s->atlases, .artwork = config->artwork,
            .scratch = s->paint_block, .scratch_bytes = s->paint_pixels * 4u,
        };
        if (presenter->show(&page)) {
            presenter_leave(s, 1);
            return 0;
        }
        presenting = 1;
        state->presenting = 1;
        ++state->presenter_shows;
        changed = 1;
    }
    if (presenter->failed() ||
        (changed && presenter->frame((unsigned int)Focal_PictureFrames_width(&s->frames),
                                     (unsigned int)Focal_PictureFrames_height(&s->frames)))) {
        presenter_leave(s, 1);
        return 0;
    }
    state->presenter_frames += changed ? 1u : 0u;
    presenter_settle(s);
    return 1;
}

/* Stock's pictures of the page now, and created and destroyed so far. */
static void note_pictures(const struct storage *s)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    state->pictures = (uint32_t)Focal_PictureStrips_pictures(&s->frames.strips);
    state->created = s->frames.stats.created;
    state->destroyed = s->frames.stats.destroyed;
    state->updated = s->frames.stats.updated;
}

/* ---- Frame clock --------------------------------------------------------- */

/* Stock's display has no output period a mod can count, and a stock menu
 * has no display update without a key. So while the page is shown and
 * something in it waits for time (a timer, strips stock kept waiting), the
 * UI task gives it frames itself: a function posted to that task parks the
 * task for one kernel tick, posts itself again, and once a frame period has
 * passed tells the runtime that a frame is due
 * (FM_FocalHost_outputBoundary), whose frame step lays out at the time
 * then. Keys and stock's own messages are taken between two passes. A
 * pass that follows a layout (the clock's own, a key's, a change's) does
 * not park, so steps that follow each other are not slowed, and the period
 * starts again there. The first frame of a clock is due at its first
 * tick: what the layout that started it left to place (a page's focus) is
 * placed then, and what waits for time waits a period. The clock stops in the
 * first pass that finds the page hidden, nothing waiting, or its last
 * frame not laid out, and it starts with the frame that leaves something
 * waiting: at rest, and closed, nothing is posted. */
enum {
    /* The least time between two of the clock's frames when the app names
     * none. A frame comes with the first pass at or after it. */
    CLOCK_FRAME_MILLISECONDS = 40,
    /* The park of one pass, in the runtime's wait unit, the shortest
     * there is. */
    CLOCK_PARK_TICKS = 1,
};

static volatile unsigned int clock_running;

/* The shown page's layout waits for glyphs a source draws at an update's
 * end (frames_layout_end): the clock runs for it too, without laying out,
 * so that the wait ends at its time even where stock runs no display
 * update, never with the next key. */
static int glyph_waiting(void)
{
    const struct storage *s = storage;
    return s && s->waiting && s->stock && !s->error;
}

/* Whether that wait has reached its end now: the layout then draws the
 * page without the source's glyphs (frames_layout_end). */
static int glyph_wait_over(unsigned int now)
{
    const struct storage *s = storage;
    return s && (FM_Elapsed_waited(now, s->wait_since, GLYPH_WAIT_MILLISECONDS) ||
                 FM_Elapsed_waited(now, s->wait_began, GLYPH_WAIT_LIMIT_MILLISECONDS));
}
/* A layout ran since the clock's last pass; the clock asked for a frame
 * and has not seen it laid out; and the time the period counts from. */
static volatile unsigned int clock_laid_out;
static unsigned int clock_asked, clock_last;

static void clock_stop(void)
{
    Focal_RuntimePictures_state.clock_stop_ms = FM_FocalHost_timestampMs();
    __sync_lock_release(&clock_running);
}

static unsigned int clock_period(void)
{
    return config && config->frame_ms ? config->frame_ms : CLOCK_FRAME_MILLISECONDS;
}

static void clock_post(void);

/* UI task. */
static void clock_pass(void *unused)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    (void)unused;
    ++state->clock_passes;
    if (!shown || (!FM_FocalHost_animationRunning && !glyph_waiting())) {
        clock_stop();
        return;
    }
    if (__sync_lock_test_and_set(&clock_laid_out, 0)) {
        clock_last = FM_FocalHost_timestampMs();
        clock_asked = 0;
    } else if (clock_asked) {
        /* The frame the clock asked for was not laid out (a draw holds the
         * tree, or the runtime has no page to lay out): the next layout
         * starts the clock again. */
        clock_asked = 0;
        clock_stop();
        return;
    } else {
        ++state->clock_parks;
        FM_FocalHost_wait(CLOCK_PARK_TICKS);
        if (!FM_FocalHost_animationRunning) {
            /* Only a glyph wait runs the clock: no frame until it ends.
             * Its glyphs come with an update's end, which schedules the
             * layout itself; this pass parked so that update can run. */
            if (shown && glyph_waiting() && glyph_wait_over(FM_FocalHost_timestampMs())) {
                ++state->source_wait_ends;
                FM_FocalHost_schedule();
            }
        } else if (shown && FM_Elapsed_waited(FM_FocalHost_timestampMs(), clock_last, clock_period())) {
            clock_last = FM_FocalHost_timestampMs();
            ++state->clock_frames;
            clock_asked = 1;
            FM_FocalHost_outputBoundary();
            /* The runtime steps no frame at a boundary for a motion that
             * only waits for its time. This clock's frame is a step each
             * period all the same: what waits here (a timer, strips stock
             * kept waiting) is looked at in that step, and a step that is
             * not laid out is how the clock learns that a draw holds the
             * tree. So a waiting page asks for the step as a change. */
            if (FM_FocalHost_animationRunning && !FM_FocalHost_animationStepping)
                FM_FocalHost_changed();
        }
    }
    clock_post();
}

static void clock_post(void)
{
    if (FM_Tasks_onUi(clock_pass, 0))
        return;
    ++Focal_RuntimePictures_state.clock_refused;
    clock_stop();
}

/* Any task: start the clock when the shown page waits for time and no
 * clock runs. */
static void clock_start(void)
{
    if (!shown || (!FM_FocalHost_animationRunning && !glyph_waiting()) ||
        __sync_lock_test_and_set(&clock_running, 1))
        return;
    /* Its first frame is due at once. */
    clock_last = FM_FocalHost_timestampMs() - clock_period();
    clock_laid_out = clock_asked = 0;
    ++Focal_RuntimePictures_state.clock_starts;
    clock_post();
}

/* The kernel's time, the clock of the keys' event times. A frame is drawn
 * in the step that lays it out, so it is laid out at the time now. Zero
 * means no time to the toolkit. */
static unsigned int frames_presentation_time(void *context, unsigned int periods_ahead)
{
    const unsigned int now = FM_FocalHost_timestampMs();
    (void)context;
    (void)periods_ahead;
    return now ? now : 1u;
}

static void presented(struct storage *s);

/* The runtime laid a frame out, drawn by now (frames_layout_end): the
 * revision it laid out is known only here, and so is what the frame leaves
 * waiting. */
static void frames_request_frame(void *context)
{
    struct storage *s = storage;
    (void)context;
    if (s && s->built) {
        s->revision = FM_FocalHost_laidOutMark();
        Focal_RuntimePictures_state.revision = s->revision;
        presented(s);
    }
    __sync_lock_test_and_set(&clock_laid_out, 1);
    clock_start();
}

/* ---- Display lifecycle ---------------------------------------------------- */

static int frames_show(void *context)
{
    (void)context;
    if (display_state != FM_FOCAL_DISPLAY_RUNNING)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    shown = 1;
    if (storage) {
        /* A wait for glyphs begun while the page was hidden counts from
         * here. */
        if (storage->waiting)
            storage->wait_began = storage->wait_since = FM_FocalHost_timestampMs();
        Focal_PictureFrames_show(&storage->frames);
        /* A page that is laid out goes to its presenter again at once. */
        if (storage->built && !storage->error)
            (void)presenter_frame(storage, 1);
    }
    return 0;
}

static void frames_hide(void *context)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    (void)context;
    shown = 0;
    if (storage) {
        const int pictures = Focal_PictureStrips_pictures(&storage->frames.strips) + presenting;
        presenter_leave(storage, 0);
        /* A refusal holds while the page is shown: the next showing asks
         * the presenter again. */
        storage->strips_only = 0;
        Focal_PictureFrames_hide(&storage->frames);
        note_pictures(storage);
        /* Stock shows its screen without the page at once, not at its next
         * display update (a menu has none until a key). */
        if (pictures)
            state->composes += (uint32_t)FM_StockDisplay_imagesCompose();
    }
    state->pictures = 0;
}

static void frames_close(void *context)
{
    frames_hide(context);
    display_state = FM_FOCAL_DISPLAY_CLOSED;
}

static enum FM_FocalDisplayState frames_state(void *context)
{
    (void)context;
    return display_state;
}

static int frames_hidden(void *context)
{
    (void)context;
    return !shown;
}

static int frames_released(void *context)
{
    (void)context;
    return display_state == FM_FOCAL_DISPLAY_CLOSED;
}

static int frames_error(void *context)
{
    (void)context;
    return storage ? storage->error : 0;
}

static int frames_open(void *context)
{
    (void)context;
    if (!config)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    display_state = FM_FOCAL_DISPLAY_RUNNING;
    ++Focal_RuntimePictures_state.opens;
    FM_FocalHost_schedule();
    return 0;
}

/* ---- Storage ------------------------------------------------------------ */

static void storage_free(struct storage *s)
{
    glyph_frame_end(s);
    if (s->paint_block)
        FM_FocalHost_free(s->paint_block);
    FM_FocalHost_free(s);
}

static int storage_create(void)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    struct storage *s;
    uint16_t width = 0, height = 0;
    unsigned int pixels;
    if (!config || config->strip_rows <= 0)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    FM_StockDisplay_imageCanvas(&width, &height);
    pixels = (unsigned int)width * (unsigned int)config->strip_rows;
    s = FM_FocalHost_allocate(sizeof *s);
    if (!s)
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    s->paint_block = FM_FocalHost_allocate(pixels * 4u);
    s->paint_pixels = pixels;
    s->revision = s->drawn_revision = 0;
    s->built = s->resized = s->error = 0;
    s->stock = s->source_failed = s->arrived = s->frame_open = 0;
    s->strips_only = 0;
    s->atlases = 0;
    if (!s->paint_block) {
        storage_free(s);
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    }
    s->wants.head = s->wants.tail = s->wants.dropped = 0;
    /* A new page is its wished presenter's from the start. */
    presenter = presenter_wanted;
    if ((glyph_source() ? switch_glyphs(s, glyphs_wanted(s) == 1) : attach_baked(s)) ||
        /* Stock's pictures need 16-byte aligned pixels. */
        ((uintptr_t)s->paint_block & 15u) ||
        Focal_PictureFrames_init(&s->frames, s->paint_block, pixels, config->strip_rows,
                                 config->layer)) {
        storage_free(s);
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    }
    s->layout_assets.glyph_count = s->layout_assets.vector_count = 0;
    s->wants.head = s->wants.tail = s->wants.dropped = 0;
    Focal_Collector_begin(&s->collector, &s->glyphs, &s->layout_assets, &s->wants);
    Focal_LayerGL_init(&s->batch);
    if (shown)
        Focal_PictureFrames_show(&s->frames);
    storage = s;
    state->storage_bytes = sizeof *s;
    state->paint_bytes = pixels * 4u;
    state->width = (uint32_t)Focal_PictureFrames_width(&s->frames);
    state->height = (uint32_t)Focal_PictureFrames_height(&s->frames);
    state->strip_rows = (uint32_t)s->frames.strips.strip_rows;
    state->strips = (uint32_t)s->frames.strips.count;
    state->output = s->frames.output;
    ++state->storages;
    return 0;
}

static int frames_storage(void *context, unsigned int *width, unsigned int *height,
                          struct Focal_LayerLayoutHooks *hooks)
{
    int result;
    (void)context;
    if (!storage && (result = storage_create()))
        return result;
    *width = (unsigned int)Focal_PictureFrames_width(&storage->frames);
    *height = (unsigned int)Focal_PictureFrames_height(&storage->frames);
    *hooks = (struct Focal_LayerLayoutHooks){
        .measure = Focal_Collector_measureText,
        .measure_context = &storage->collector,
        .collect = Focal_Collector_item,
        .collect_context = &storage->collector,
        .pass_begin = Focal_layoutPassBegin,
    };
    return 0;
}

static int frames_release_storage(void *context)
{
    (void)context;
    if (!storage)
        return 0;
    presenter_leave(storage, 0);
    Focal_PictureFrames_hide(&storage->frames);
    storage_free(storage);
    storage = 0;
    Focal_RuntimePictures_state.pictures = 0;
    ++Focal_RuntimePictures_state.releases;
    return 0;
}

/* ---- Following stock's display ------------------------------------------ */

/* Stock draws another display (rear screen, viewfinder) than the frames
 * were made for. The caller holds the tree: the frame step's layout or a
 * draw claim. The frames are made again for the display stock draws now,
 * through the same paint buffer (a wider canvas gets lower strips). The
 * same canvas size: the next draw paints the whole page from the batch as
 * it is. Another size: the page is laid out again at the next frame step,
 * with the runtime's screen at the new size (frames_layout_begin), and
 * nothing is drawn from the old batch meanwhile. A canvas no strip fits:
 * there is no page on that display, and the display fails, which closes
 * the page through the runtime's failure path. */
static void follow(struct storage *s, uint32_t where)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    struct Focal_RuntimePicturesFollow *entry =
        &state->follow_log[state->follows % FOCAL_RUNTIME_PICTURES_FOLLOWS];
    const int result = Focal_PictureFrames_follow(&s->frames, s->paint_block, s->paint_pixels,
                                                  config->strip_rows);
    *entry = (struct Focal_RuntimePicturesFollow){
        .where = where, .output = s->frames.output, .result = result,
        .width = (uint32_t)Focal_PictureFrames_width(&s->frames),
        .height = (uint32_t)Focal_PictureFrames_height(&s->frames),
        .strip_rows = (uint32_t)s->frames.strips.strip_rows,
        .strips = (uint32_t)s->frames.strips.count,
    };
    ++state->follows;
    state->output = s->frames.output;
    note_pictures(s);
    if (result < 0) {
        state->error = s->error = FM_FOCAL_ERROR_SPARE_MEMORY;
        s->built = 0;
        display_state = FM_FOCAL_DISPLAY_FAILED;
        FM_FocalHost_schedule();
        return;
    }
    state->width = entry->width;
    state->height = entry->height;
    state->strip_rows = entry->strip_rows;
    state->strips = entry->strips;
    if (result > 0) {
        s->resized = 1;
        s->built = 0;
        FM_FocalHost_schedule();
    }
}

/* ---- Frames ------------------------------------------------------------- */

/* Paint what the tree changed, with the batch built from it. The caller
 * holds the tree. */
static void draw(struct storage *s, struct Focal_LayerTree *tree)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    const uint32_t painted = s->frames.stats.frames;
    int changed = 0;
    /* A presenter's frame is this batch from here on: the pages the batch
     * before it read are free. */
    if (presenting) glyph_frame_end(s);
    /* A frame from the source's cache keeps the pages its quads read until
     * every strip is painted (strips can wait for stock's next update), or
     * until the presenter has its textures of them. */
    if (s->stock && !s->frame_open && x70_glyphs_frame_begin(&s->glyphs)) {
        x70_glyphs_mark_pages(&s->glyphs, s->batch.glyph_pages);
        x70_glyphs_read_end(&s->glyphs);
        s->frame_open = 1;
    }
    if (presenter && shown && !s->strips_only) {
        /* The tree's changes since the presenter's last frame: a frame
         * that changed nothing asks stock for no composition. If the
         * strips take the page after all, they paint it whole. */
        const int width = Focal_PictureFrames_width(&s->frames);
        const int height = Focal_PictureFrames_height(&s->frames);
        struct FM_Rect rectangles[FM_GL_DAMAGE_RECTS];
        changed = Focal_LayerTree_damage(tree, width, height, rectangles, 0, FM_GL_DAMAGE_RECTS) > 0;
        Focal_LayerTree_drawn(tree, width, height);
    }
    if (presenter_frame(s, changed)) {
        /* The presenter shows the batch at stock's next composition. */
        state->left = 0;
        ++state->draws;
        presented(s);
        return;
    }
    /* The presenter left a batch built for the output: the layout that
     * follows builds the strips' (presenter_leave). */
    if (!s->built)
        return;
    state->left = (uint32_t)Focal_PictureFrames_draw(&s->frames, tree, &s->batch, &s->glyphs,
                                                     s->atlases,
                                                     s->atlases ? config->artwork->pixels : 0);
    note_pictures(s);
    ++state->draws;
    if (!state->left) glyph_frame_end(s);
    if (s->frames.stats.frames != painted) {
        ++state->painted_frames;
        /* A frame drawn on a key, outside a display update, would wait for
         * stock's next one: ask for the composition now. Inside an update
         * its end asks. */
        state->composes += (uint32_t)FM_StockDisplay_imagesCompose();
    }
    presented(s);
}

/* The page as laid out is on the screen: no strip of it waits. */
static void presented(struct storage *s)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    if (shown && !state->left && s->drawn_revision != s->revision) {
        s->drawn_revision = s->revision;
        state->drawn_revision = s->revision;
        FM_FocalHost_framePresented(FM_FocalHost_timestampMs());
        FM_FocalHost_presented();
    }
}

static void frames_invalidate(void *context)
{
    (void)context;
    if (storage)
        Focal_PictureFrames_invalidate(&storage->frames);
}

static unsigned int frames_drawn(void *context)
{
    (void)context;
    return storage ? storage->drawn_revision : 0;
}

static void frames_reset(void *context)
{
    (void)context;
    if (!storage)
        return;
    storage->built = 0;
    Focal_Collector_begin(&storage->collector, &storage->glyphs, &storage->layout_assets, &storage->wants);
}

/* The font is whole from the start: nothing arrives later. A change of
 * display asks for a layout as arriving glyphs would: the frame step
 * follows it there (frames_layout_begin). */
static int frames_assets_arrived(void *context)
{
    (void)context;
    return storage && !storage->error &&
           (presenter_wanted != presenter || storage->rebuild || kept_due(storage) ||
            storage->resized || Focal_PictureFrames_displayChanged(&storage->frames) ||
            storage->arrived || storage->waiting || glyphs_wanted(storage) >= 0 ||
            (storage->stock && storage->font != glyph_source()->font()) ||
            (presenting && presenter->failed()));
}

/* Under the frame step's claim: follow a change of display, and give the
 * runtime's screen a canvas of another size before the layout. */
/* ---- Stage times (Focal_RuntimePicturesTimes) ---------------------------- */

struct Focal_RuntimePicturesTimes Focal_RuntimePictures_times;

void Focal_RuntimePictures_timesMark(uint64_t (*counter)(void))
{
    struct Focal_RuntimePicturesTimes *times = &Focal_RuntimePictures_times;
    const struct Focal_RuntimePicturesTimes none = {.counter = counter, .mark = counter ? counter() : 0};
    *times = none;
}

static inline void stage(uint64_t *first, uint32_t *count)
{
    const struct Focal_RuntimePicturesTimes *times = &Focal_RuntimePictures_times;
    if (!times->counter) return;
    if (!*first) *first = times->counter();
    ++*count;
}

static int frames_layout_begin(void *context)
{
    struct storage *s = storage;
    int relayout = 0;
    (void)context;
    if (!s)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    {
        uint32_t every = 0;
        stage(&Focal_RuntimePictures_times.begin, &every);
    }
    if (!s->error && presenter_change(s))
        relayout = 2;
    kept_release(s);
    if (s->rebuild) {
        s->rebuild = 0;
        relayout = 2;
    }
    if (glyph_source() && !s->error) {
        /* Glyphs that came, or another cache: text measured without them
         * (or with the other font) is measured again, all of it on a
         * change of cache or font. */
        const int wanted = glyphs_wanted(s);
        if (s->arrived) {
            /* A source's glyphs: everything is measured again (a layer
             * measured from an estimate is not always marked so, and a
             * layout since then that kept such a layer measured nothing
             * and left the collector's count at 0). */
            relayout = s->arrived == 2 || s->stock ? 2 : s->collector.missing != 0;
            if (relayout == 2) ++Focal_RuntimePictures_state.source_remeasures;
            s->arrived = 0;
        }
        if (wanted >= 0) {
            if (switch_glyphs(s, wanted))
                state_error_set(s);
            relayout = 2;
        } else if (s->stock && s->font != glyph_source()->font()) {
            const int followed = glyph_source()->follow();
            if (followed >= 0)
                s->font = glyph_source()->font();
            if (followed > 0) {
                ++Focal_RuntimePictures_state.source_flushes;
                s->built = 0;
                relayout = 2;
            }
        }
    }
    s->collector.missing = 0;
    if (!s->error && Focal_PictureFrames_displayChanged(&s->frames))
        follow(s, FOCAL_RUNTIME_PICTURES_FOLLOW_STEP);
    if (s->error)
        return s->error;
    if (s->resized) {
        s->resized = 0;
        ++Focal_RuntimePictures_state.resizes;
        (void)FM_FocalHost_setScreenSize((unsigned int)Focal_PictureFrames_width(&s->frames),
                                          (unsigned int)Focal_PictureFrames_height(&s->frames));
    }
    return relayout;
}

static int frames_layout_end(void *context, const struct FM_FocalLayout *layout)
{
    struct Focal_RuntimePicturesState *state = &Focal_RuntimePictures_state;
    struct storage *s = storage;
    const struct Focal_FramePass *pass;
    (void)context;
    if (!s)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    if (s->error)
        return s->error;
    if (!layout || !layout->tree)
        return 0;
    ++state->layouts;
    stage(&Focal_RuntimePictures_times.laid, &Focal_RuntimePictures_times.layouts);
    state->missing_glyphs = x70_glyph_wants_pending(&s->wants) ? s->wants.head - s->wants.tail : 0;
    if (state->missing_glyphs) {
        const struct x70_glyph_want *want = &s->wants.entries[s->wants.tail % X70_GLYPH_WANTS];
        state->missing_code = want->code;
        state->missing_size = want->size;
    }
    /* Glyphs the source drew just now: the page is laid out again with
     * them before anything is drawn, so no frame shows text without them.
     * A source that draws only at an update's end is waited for (the frame
     * clock keeps laying out meanwhile), as long as GLYPH_WAIT_MILLISECONDS:
     * what is on the screen stays until then. */
    if (s->stock && x70_glyph_wants_pending(&s->wants)) {
        const unsigned int now = FM_FocalHost_timestampMs();
        /* A page that is not shown waits without an end: nothing on the
         * screen waits for it, and its glyphs may be asked for long before
         * it is shown (an app laid out ahead of its first opening, which a
         * key puts off). Its showing starts the wait anew
         * (frames_show). */
        if (!shown) s->waiting = 0;
        if (serve_glyphs(s, FOCAL_RUNTIME_PICTURES_SERVE_STEP) ||
            (x70_glyph_wants_pending(&s->wants) && s->stock &&
             (!s->waiting || (!FM_Elapsed_waited(now, s->wait_since, GLYPH_WAIT_MILLISECONDS) &&
                              !FM_Elapsed_waited(now, s->wait_began, GLYPH_WAIT_LIMIT_MILLISECONDS))))) {
            if (!s->waiting) {
                s->waiting = 1;
                s->wait_began = s->wait_since = now;
                ++state->source_waits;
            }
            s->built = 0;
            ++Focal_RuntimePictures_times.waits;
            /* The wait ends at its time even without a display update. */
            clock_start();
            return s->error;
        }
        /* The glyphs did not all come in time (none came for
         * GLYPH_WAIT_MILLISECONDS, or the wait reached its limit): the page
         * needs more than the cache holds (each serve evicts what the last
         * one drew), or the source left some out. A frame never mixes drawn glyphs with
         * missing ones: the whole page takes the baked glyphs for the rest
         * of this opening (as after a failure), measured again, and what is
         * on the screen stays until that layout is drawn. */
        if (s->stock && x70_glyph_wants_pending(&s->wants)) {
            ++state->source_overloads;
            s->waiting = 0;
            s->source_failed = glyph_source()->font();
            if (switch_glyphs(s, 0))
                state_error_set(s);
            s->arrived = 2;
            FM_FocalHost_schedule();
            return s->error;
        }
    }
    s->waiting = 0;
    {
        /* A presenter draws from the batch on another task. */
        const int locked = presenting;
        const struct x70_vector_atlases *atlases;
        int failed;
        if (locked) presenter->lock();
        atlases = config->artwork
            ? config->artwork->prepare(s->layout_assets.vectors, s->layout_assets.vector_count) : 0;
        s->atlases = atlases;
        batch_size(s);
        failed = Focal_LayerGL_build(&s->batch, layout->tree, Focal_PictureFrames_width(&s->frames),
                                     Focal_PictureFrames_height(&s->frames), &s->glyphs, s->atlases);
        if (locked) presenter->unlock();
        if (failed) {
            state->error = s->error = FM_FOCAL_ERROR_LAYER_GL_BUILD;
            return s->error;
        }
    }
    /* `layout->revision` is still the revision laid out before this one:
     * the runtime names this one after the call (frames_request_frame). */
    s->built = 1;
    stage(&Focal_RuntimePictures_times.built, &Focal_RuntimePictures_times.builds);
    pass = Focal_captureFrame(layout->ui);
    FM_FocalHost_frameDrawn(pass->sequence);
    draw(s, layout->tree);
    if (Focal_RuntimePictures_times.counter) {
        Focal_RuntimePictures_times.last_asked = 0;
        stage(&Focal_RuntimePictures_times.last_asked, &Focal_RuntimePictures_times.asks);
        if (!Focal_RuntimePictures_times.asked)
            Focal_RuntimePictures_times.asked = Focal_RuntimePictures_times.last_asked;
    }
    return 0;
}

/* Strips wait for stock: keep stepping. */
static int frames_animating(void *context)
{
    (void)context;
    return storage && shown && storage->built &&
           ((!presenting && Focal_PictureFrames_pending(&storage->frames) > 0) ||
            (presenting && presenter->failed()));
}

int Focal_RuntimePictures_glyphsPending(void)
{
    return storage && !storage->error && storage->stock && x70_glyph_wants_pending(&storage->wants);
}

void Focal_RuntimePictures_glyphsForget(void)
{
    if (!storage || !x70_glyph_wants_pending(&storage->wants)) return;
    /* A serve under way takes them: they come. */
    if (!FM_FocalHost_claimDraw()) return;
    if (storage) {
        storage->wants.head = storage->wants.tail = storage->wants.dropped = 0;
        storage->waiting = 0;
        /* What was measured without them is measured again: a layout
         * asks for what it misses. */
        storage->built = 0;
        storage->arrived = 2;
    }
    FM_FocalHost_releaseDraw();
    FM_FocalHost_schedule();
}

void Focal_RuntimePictures_updateEnd(void)
{
    FM_FocalHost_stockFrame();
    /* Stock changed displays: follow under a draw claim, or at the frame
     * step when the step holds the tree. */
    if (storage && !storage->error && Focal_PictureFrames_displayChanged(&storage->frames)) {
        const struct FM_FocalLayout *layout = FM_FocalHost_claimDraw();
        if (!layout) {
            FM_FocalHost_schedule();
        } else {
            if (storage && !storage->error && Focal_PictureFrames_displayChanged(&storage->frames))
                follow(storage, FOCAL_RUNTIME_PICTURES_FOLLOW_UPDATE);
            FM_FocalHost_releaseDraw();
        }
    }
    if (storage && presenting && presenter->failed())
        presenter_leave(storage, 1);
    if (storage && shown && storage->built &&
        ((!presenting && Focal_PictureFrames_pending(&storage->frames) > 0) ||
         storage->drawn_revision != storage->revision)) {
        const struct FM_FocalLayout *layout = FM_FocalHost_claimDraw();
        if (layout) {
            if (layout->tree && storage && storage->built) {
                ++Focal_RuntimePictures_state.update_draws;
                draw(storage, layout->tree);
            }
            FM_FocalHost_releaseDraw();
        }
    }
    /* The source's font came, went or changed: a layout takes it. A layout
     * waiting for glyphs is tried again after each update (not from the
     * frame clock, which would keep the frame step's task busy and hold
     * off the updates that draw them). */
    if (storage && !storage->error && glyph_source() &&
        (glyphs_wanted(storage) >= 0 || storage->waiting ||
         (storage->stock && storage->font != glyph_source()->font())))
        FM_FocalHost_schedule();
    /* Glyphs a layout found missing, where the source draws them only at
     * an update's end: under a draw claim, and the page laid out again. */
    if (storage && !storage->error && storage->stock && x70_glyph_wants_pending(&storage->wants)) {
        const struct FM_FocalLayout *layout = FM_FocalHost_claimDraw();
        if (layout) {
            if (storage && !storage->error)
                (void)serve_glyphs(storage, FOCAL_RUNTIME_PICTURES_SERVE_UPDATE);
            FM_FocalHost_releaseDraw();
        } else {
            FM_FocalHost_schedule();
        }
    }
    /* The frame clock gives the page its frames; an update only starts
     * one that a refused post stopped. */
    clock_start();
}

const struct FM_FocalFrames Focal_RuntimePictures_frames = {
    .state = frames_state, .hidden = frames_hidden, .released = frames_released,
    .show = frames_show, .hide = frames_hide, .close = frames_close,
    .presentationTime = frames_presentation_time, .requestFrame = frames_request_frame,
    .still_frames = 1,
    .error = frames_error, .storage = frames_storage, .open = frames_open,
    .invalidate = frames_invalidate, .drawn = frames_drawn, .reset = frames_reset,
    .assets_arrived = frames_assets_arrived, .layout_begin = frames_layout_begin,
    .layout_end = frames_layout_end, .animating = frames_animating,
    .release_storage = frames_release_storage,
};

/* ---- Renderer services (fm_focal_host_renderer.h, focal_layer_gl.h) ------------- */

/* The ink of a baked glyph inside its cell, for icon alignment. */
int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size, int *left, unsigned int *width)
{
    struct storage *s = storage;
    const struct x70_glyph *glyph;
    unsigned int x, y, first, end = 0;
    if (!s || !x70_glyphs_read_begin(&s->glyphs))
        return 0;
    glyph = x70_glyphs_find(&s->glyphs, code, size);
    first = glyph ? glyph->w : 0;
    for (y = 0; glyph && y < glyph->h; ++y) {
        const unsigned char *row =
            s->glyphs.pages[glyph->page] + (glyph->y + y) * X70_GLYPHS_PAGE + glyph->x;
        for (x = 0; x < glyph->w; ++x)
            if (row[x]) {
                if (x < first) first = x;
                if (x + 1u > end) end = x + 1u;
            }
    }
    if (glyph)
        *left = glyph->left + (int)first;
    x70_glyphs_read_end(&s->glyphs);
    if (end <= first)
        return 0;
    *width = end - first;
    return 1;
}

/* Nothing is prepared ahead: the config's artwork fills the cells of the
 * vectors a layout draws, in that layout. The count says a page asked. */
void FM_FocalRenderer_planVector(unsigned int id, unsigned int size)
{
    (void)id;
    (void)size;
    ++Focal_RuntimePictures_state.planned_vectors;
}

/* Pictures have no custom drawer: there is no image drawer, and no image a
 * slot can draw. */
int Focal_LayerGL_imageDrawer(void) { return 0; }
int Focal_LayerGL_imageDrawerId(void) { return 0; }

int Focal_LayerGL_setImage(unsigned int slot, const struct Focal_LayerGLImage *image)
{
    (void)slot;
    (void)image;
    return -1;
}
