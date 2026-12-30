/* The graphics unit's presenter (focal_runtime_pictures_gpu.h) over a fake
 * session, renderer and stock display: one composition is asked per frame
 * given and only when stock is free; a frame's first draw reads the glyph
 * cache and every later draw of it only the textures made then; an artwork
 * page is sent again only when its generation changed; a page the session
 * does not take, or loses, is refused whole. */
#include <stdlib.h>
#include <string.h>
#include "fm_gles.h"
#include "fm_gpu_session.h"
#include "fm_stock_display_image.h"
#include "fm_tasks.h"
#include "focal_layer_gl.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_runtime_pictures.h"
#include "focal_runtime_pictures_gpu.h"
#include "x70_glyphs.h"
#include "x70_vectors.h"
#include "utest.h"

/* The provider's stage times (runtime_pictures.c): the presenter notes its first frame in them. */
struct Focal_RuntimePicturesTimes Focal_RuntimePictures_times;

/* ---- The fakes ----------------------------------------------------------- */

static struct {
    const struct FM_GpuClient *client;
    struct FM_GpuSessionStats stats;
    int refuse, state, locks, unlocks, closes, off;
    /* Stock: free to compose, compositions asked. */
    int stock_free, composes_asked;
    /* The UI task's queue (one entry is all the presenter posts). */
    FM_TaskFunction posted;
    int posts, post_refused, waits;
    int schedules;
    int allocations, frees;
    /* The renderer: draws, and those given the glyph cache. */
    int draws, draws_with_cache, creates, destroys;
    /* GL: textures made, deleted, images sent. */
    unsigned int next_texture, deleted, images, buffers_deleted;
    /* The artwork page's generation, and names told. */
    unsigned int generation, told_name;
} fake;

int FM_GpuSession_open(uint32_t route, const struct FM_GpuClient *client, void *picture)
{
    (void)picture;
    if (route != FM_GPU_ROUTE_OUTPUT) return -1;
    ++fake.stats.opens;
    if (fake.refuse) {
        fake.stats.failed_step = FM_GPU_STEP_MEMORY;
        ++fake.stats.memory_refused;
        return -1;
    }
    fake.client = client;
    fake.state = FM_GPU_SESSION_WAITING;
    return 0;
}
void FM_GpuSession_close(void)
{
    if (fake.state == FM_GPU_SESSION_OPEN || fake.state == FM_GPU_SESSION_RESTING)
        fake.client->close(fake.client->self, 1);
    fake.state = FM_GPU_SESSION_CLOSED;
    fake.client = 0;
    ++fake.closes;
}
int FM_GpuSession_rest(void)
{
    if (fake.state != FM_GPU_SESSION_OPEN) return -1;
    fake.state = FM_GPU_SESSION_RESTING;
    return 0;
}
int FM_GpuSession_resume(void)
{
    if (fake.state != FM_GPU_SESSION_RESTING) return -1;
    fake.state = FM_GPU_SESSION_OPEN;
    return 0;
}
int FM_GpuSession_stockOff(void) { return fake.off; }
void FM_GpuSession_lock(void) { ++fake.locks; }
void FM_GpuSession_unlock(void) { ++fake.unlocks; }
enum FM_GpuSessionState FM_GpuSession_state(void) { return (enum FM_GpuSessionState)fake.state; }
const struct FM_GpuSessionStats *FM_GpuSession_stats(void) { return &fake.stats; }
uint32_t FM_GpuSession_stackUsed(void) { return 8192; }

int FM_StockDisplay_imagesComposeIfFree(void)
{
    if (!fake.stock_free) return 0;
    ++fake.composes_asked;
    return 1;
}
bool FM_Tasks_onUi(FM_TaskFunction function, void *context)
{
    (void)context;
    if (fake.post_refused || fake.posted) return false;
    fake.posted = function;
    ++fake.posts;
    return true;
}
void FM_FocalHost_wait(unsigned int ticks) { fake.waits += (int)ticks; }
void FM_FocalHost_schedule(void) { ++fake.schedules; }
void *FM_FocalHost_allocate(unsigned int bytes)
{
    void *block = 0;
    ++fake.allocations;
    return posix_memalign(&block, 16, bytes) ? 0 : block;
}
void FM_FocalHost_free(void *block) { ++fake.frees; free(block); }

struct Focal_LayerGLWorkload Focal_LayerGLWorkload;
int Focal_LayerGL_create(struct Focal_LayerGL *r)
{
    unsigned int index;
    /* The renderer's own objects: names no artwork texture takes. */
    for (index = 0; index < sizeof r->textures / sizeof r->textures[0]; ++index)
        r->textures[index] = 100u * (unsigned int)(fake.creates + 1) + index;
    r->buffers[0] = 200u * (unsigned int)(fake.creates + 1);
    r->buffers[1] = r->buffers[0] + 1u;
    r->glyph_allocated = r->glyph_uploaded = r->shapes_uploaded = 0;
    ++fake.creates;
    return 0;
}
void Focal_LayerGL_destroy(struct Focal_LayerGL *r) { (void)r; ++fake.destroys; }
int Focal_LayerGLDraw(struct Focal_LayerGL *r, struct x70_glyphs *glyphs,
                      const struct x70_vector_atlases *vectors, int width, int height,
                      const struct FM_GLDamage *damage, int clear_band)
{
    (void)r; (void)vectors; (void)width; (void)height; (void)damage; (void)clear_band;
    ++fake.draws;
    fake.draws_with_cache += glyphs != 0;
    Focal_LayerGLWorkload.draw_calls = 7;
    Focal_LayerGLWorkload.glyph_bytes = glyphs ? 4096u : 0u;
    return 0;
}

void FM_GlesCall_gles_gen_textures(int count, unsigned int *names)
{
    while (count-- > 0) *names++ = ++fake.next_texture;
}
void FM_GlesCall_gles_delete_textures(int count, const unsigned int *names)
{
    (void)names;
    fake.deleted += (unsigned int)count;
}
void FM_GlesCall_gles_delete_buffers(int count, const unsigned int *names)
{
    (void)names;
    fake.buffers_deleted += (unsigned int)count;
}
void FM_GlesCall_gles_active_texture(unsigned int unit) { (void)unit; }
void FM_GlesCall_gles_bind_texture(unsigned int target, unsigned int name) { (void)target; (void)name; }
void FM_GlesCall_gles_tex_parameter_integer_scalar(unsigned int target, unsigned int name, int value)
{
    (void)target; (void)name; (void)value;
}
void FM_GlesCall_gles_pixel_store(unsigned int name, unsigned int value) { (void)name; (void)value; }
void FM_GlesCall_gles_tex_image2d(unsigned int target, int level, int internal, int width, int height,
                                  int border, unsigned int format, unsigned int type,
                                  const void *pixels)
{
    (void)target; (void)level; (void)internal; (void)width; (void)height; (void)border;
    (void)format; (void)type; (void)pixels;
    ++fake.images;
}

/* ---- The page ------------------------------------------------------------ */

static struct Focal_LayerGL batch;
static struct x70_glyphs glyphs;
static struct x70_vectors artwork_cache;
static struct x70_vector_atlases atlases_value;
static const struct x70_vector_atlases *atlases = &atlases_value;
static unsigned char artwork_page[16], scratch[sizeof batch.vertices];

static const unsigned char *artwork_pixels(const struct x70_vectors *cache, unsigned int page)
{
    return cache == &artwork_cache && page == 0 ? artwork_page : 0;
}
static void artwork_textured(const struct x70_vectors *cache, unsigned int page, unsigned int name)
{
    if (cache == &artwork_cache && page == 0) fake.told_name = name;
}
static unsigned int artwork_generation(const struct x70_vectors *cache, unsigned int page)
{
    (void)cache; (void)page;
    return fake.generation;
}
static const struct Focal_RuntimePicturesArtwork artwork = {
    .pixels = artwork_pixels, .textured = artwork_textured, .generation = artwork_generation,
};
static struct Focal_RuntimePicturesPage page = {
    .batch = &batch, .glyphs = &glyphs, .atlases = &atlases, .artwork = &artwork,
    .scratch = scratch, .scratch_bytes = sizeof scratch, .glyph_epoch = 1,
};
static const struct Focal_RuntimePicturesPresenter *const unit = &Focal_RuntimePicturesGpu_presenter;
static struct Focal_RuntimePicturesGpuState *const state = &Focal_RuntimePicturesGpu_state;

static void reset(void)
{
    memset(&fake, 0, sizeof fake);
    memset(state, 0, sizeof *state);
    memset(&batch, 0, sizeof batch);
    page.batch = &batch;
    page.glyph_epoch = 1;
    Focal_RuntimePicturesGpu_keep(0);
    fake.stock_free = 1;
    fake.generation = 1;
    artwork_cache.page_size = 4;
    atlases_value.cache[0] = &artwork_cache;
}

/* One composition of stock's: the session opens its client at the first,
 * and draws the page into every one. */
static int compose_on(unsigned int width, unsigned int height)
{
    const struct FM_GpuFrame frame = {.route = FM_GPU_ROUTE_OUTPUT, .width = width, .height = height};
    if (!fake.client) return 0;
    int drawn;
    if (fake.state == FM_GPU_SESSION_RESTING) return 0;
    if (fake.state == FM_GPU_SESSION_WAITING) {
        if (fake.client->open(fake.client->self)) return -1;
        fake.state = FM_GPU_SESSION_OPEN;
    }
    drawn = fake.client->draw(fake.client->self, &frame);
    if (drawn == FM_GPU_DRAW_REST) {
        fake.state = FM_GPU_SESSION_RESTING;
        return 0;
    }
    return drawn;
}
static int compose(void) { return compose_on(720, 480); }
static void ui_pass(void)
{
    FM_TaskFunction function = fake.posted;
    fake.posted = 0;
    if (function) function(0);
}

UTEST(runtime_pictures_gpu, one_composition_per_frame_and_only_when_stock_is_free)
{
    reset();
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_EQ(1u, state->shows);
    /* The session's stack is the presenter's own: nothing is allocated. */
    EXPECT_EQ(0, fake.allocations);
    EXPECT_EQ(1, unit->drawn()); /* nothing given yet */

    /* A frame with stock free: one composition asked, at once. */
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(1, fake.composes_asked);
    EXPECT_EQ(1u, state->composes);
    EXPECT_EQ(0, fake.posts);
    EXPECT_EQ(0, unit->drawn());
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, unit->drawn());

    /* Stock composing, or a task of stock's waiting: nothing is asked; a
     * pass on the UI task parks for a tick and asks again. */
    fake.stock_free = 0;
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(1, fake.composes_asked);
    EXPECT_EQ(1, fake.posts);
    EXPECT_EQ(1u, state->compose_waits);
    ui_pass();
    EXPECT_EQ(1, fake.waits);
    EXPECT_EQ(1, fake.composes_asked);
    EXPECT_EQ(2, fake.posts);
    fake.stock_free = 1;
    ui_pass();
    EXPECT_EQ(2, fake.composes_asked);
    EXPECT_EQ(2u, state->composes);
    EXPECT_EQ(2, fake.posts);
    EXPECT_TRUE(fake.posted == 0);
    ASSERT_EQ(0, compose());

    /* Stock composed by itself while the presenter waited: the frame is
     * drawn, and no composition is asked for it. */
    fake.stock_free = 0;
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(3, fake.posts);
    ASSERT_EQ(0, compose());
    fake.stock_free = 1;
    ui_pass();
    EXPECT_EQ(2, fake.composes_asked);
    EXPECT_EQ(1u, state->composes_spared);
    EXPECT_EQ(3, fake.posts);

    /* A second frame before the pass ran posts no second pass, and the
     * pass asks once for the newest frame. */
    fake.stock_free = 0;
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(4, fake.posts);
    fake.stock_free = 1;
    ui_pass();
    EXPECT_EQ(3, fake.composes_asked);

    /* A post the UI task refuses is counted; the next frame asks anew. */
    fake.stock_free = 0;
    fake.post_refused = 1;
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(1u, state->compose_lost);
    fake.post_refused = 0;
    fake.stock_free = 1;
    ASSERT_EQ(0, unit->frame(720, 480));
    EXPECT_EQ(4, fake.composes_asked);

    unit->hide();
    EXPECT_EQ(1, fake.closes);
    EXPECT_EQ(0, fake.frees);
    EXPECT_EQ(1u, state->hides);
    /* A pass left over after the page went does nothing. */
    ui_pass();
    EXPECT_EQ(4, fake.composes_asked);
}

UTEST(runtime_pictures_gpu, a_frame_reads_the_glyph_cache_once_and_artwork_by_generation)
{
    reset();
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(1, fake.draws);
    EXPECT_EQ(1, fake.draws_with_cache);
    EXPECT_EQ(1u, state->first_draws);
    EXPECT_EQ(1u, state->glyph_uploads);
    EXPECT_EQ(4096u, state->glyph_bytes);
    EXPECT_EQ(1u, fake.images);
    EXPECT_EQ(1u, state->artwork_uploads);
    EXPECT_EQ(1u, fake.told_name);

    /* Stock composes again (its own screen changed): the same frame, drawn
     * from the textures; the cache, which may hold other glyphs by now, is
     * not read. */
    ASSERT_EQ(0, compose());
    ASSERT_EQ(0, compose());
    EXPECT_EQ(3, fake.draws);
    EXPECT_EQ(1, fake.draws_with_cache);
    EXPECT_EQ(1u, state->glyph_uploads);
    EXPECT_EQ(1u, fake.images);

    /* The next frame reads the cache again, once; its artwork page has the
     * generation the texture was made from and is kept. */
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    ASSERT_EQ(0, compose());
    EXPECT_EQ(5, fake.draws);
    EXPECT_EQ(2, fake.draws_with_cache);
    EXPECT_EQ(1u, fake.images);
    EXPECT_EQ(1u, state->artwork_kept);

    /* Another generation: the page is sent again into the same texture. */
    fake.generation = 2;
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(2u, fake.images);
    EXPECT_EQ(2u, state->artwork_uploads);
    EXPECT_EQ(1u, fake.next_texture);

    /* The page goes: the texture is deleted and the artwork told so. */
    unit->hide();
    EXPECT_EQ(1u, fake.deleted);
    EXPECT_EQ(0u, fake.told_name);
    EXPECT_EQ(1, fake.destroys);
}

UTEST(runtime_pictures_gpu, a_page_not_taken_or_lost_is_refused_whole)
{
    reset();
    /* The session does not open (the driver's memory): the page is not
     * taken, and the step is told. */
    fake.refuse = 1;
    EXPECT_NE(0, unit->show(&page));
    EXPECT_EQ(1u, state->refused);
    EXPECT_EQ((uint32_t)FM_GPU_STEP_MEMORY, state->last_step);
    EXPECT_EQ(0, unit->failed());
    EXPECT_NE(0, unit->frame(720, 480));
    EXPECT_EQ(0, fake.composes_asked);

    /* The session is lost with the page shown (a failed call): the
     * presenter says so on any task and takes no further frame. */
    fake.refuse = 0;
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    fake.state = FM_GPU_SESSION_UNAVAILABLE;
    fake.stats.failed_step = FM_GPU_STEP_FINISH;
    EXPECT_EQ(1, unit->failed());
    /* The session tells its end on the composing task: the UI task is
     * asked for a step, in which the provider finds the failure, key or
     * no key. A power off asks for nothing. */
    ASSERT_TRUE(fake.client->ended != 0);
    /* (The first frame drawn asked for one step already: the provider
     * lets go of the strips' pictures in it.) */
    EXPECT_EQ(1, fake.schedules);
    fake.client->ended(fake.client->self);
    EXPECT_EQ(1, fake.schedules);
    ui_pass();
    EXPECT_EQ(2, fake.schedules);
    fake.stats.failed_step = FM_GPU_STEP_STOCK_OFF;
    fake.client->ended(fake.client->self);
    EXPECT_TRUE(fake.posted == 0);
    fake.stats.failed_step = FM_GPU_STEP_FINISH;
    EXPECT_NE(0, unit->frame(720, 480));
    EXPECT_EQ((uint32_t)FM_GPU_STEP_FINISH, state->last_step);
    EXPECT_EQ(1, fake.composes_asked);
    unit->hide();
    EXPECT_EQ(0, unit->failed());

    /* A second page while one is held is not taken. */
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_NE(0, unit->show(&page));
    unit->hide();
}

/* The batch says which output it was built for (the provider builds a
 * viewfinder's in the viewfinder's pixels). A composition for another
 * output draws nothing and leaves the frame undrawn, so the cache's pages
 * stay; the frame built for the new output is drawn. An output that never
 * gets its batch ends the session's use of the page. */
UTEST(runtime_pictures_gpu, a_composition_for_another_output_than_the_batchs_draws_nothing)
{
    unsigned int draws;
    int turn, result = 0;
    reset();
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, unit->drawn());
    draws = state->draws;

    /* Stock changed to the viewfinder; the batch is still the rear
     * screen's. */
    EXPECT_EQ(0, compose_on(1024, 768));
    EXPECT_EQ(draws, state->draws);
    EXPECT_EQ(1u, state->mismatched);
    /* The provider's batch for the viewfinder: a page of 640 by 480 built
     * in 1024 by 768 pixels. */
    batch.viewport_width = 1024;
    batch.viewport_height = 768;
    batch.viewport_scale = 1;
    ASSERT_EQ(0, unit->frame(640, 480));
    EXPECT_EQ(0, unit->drawn());
    EXPECT_EQ(0, compose_on(1024, 768));
    EXPECT_EQ(draws + 1u, state->draws);
    EXPECT_EQ(1u, state->scaled);
    EXPECT_EQ(1, unit->drawn());
    EXPECT_EQ(1024u, state->output_width);
    /* A composition for the rear screen meanwhile is not drawn either. */
    EXPECT_EQ(0, compose());
    EXPECT_EQ(draws + 1u, state->draws);
    EXPECT_EQ(2u, state->mismatched);

    /* The batch never follows: after thirty such compositions in a row the
     * draw fails, which ends the session. */
    for (turn = 0; turn < 40 && !result; ++turn) result = compose();
    EXPECT_NE(0, result);
    EXPECT_EQ(30, turn);
    unit->hide();
    batch.viewport_width = batch.viewport_height = 0;
    batch.viewport_scale = 0;
}

/* The owner keeps the session (Focal_RuntimePicturesGpu_keep): a hidden
 * page leaves it resting with the renderer's objects, and the next page
 * draws with them: the batch that rested sends nothing again, a new batch
 * takes the names, and with them the glyph textures when the cache is the
 * one they hold. */
UTEST(runtime_pictures_gpu, a_kept_session_rests_at_a_hide_and_the_next_page_takes_its_objects)
{
    static struct Focal_LayerGL second, third;
    reset();
    Focal_RuntimePicturesGpu_keep(1);
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(1u, state->creations);
    batch.glyph_allocated = batch.glyph_uploaded = 3;
    batch.shapes_uploaded = 5;

    unit->hide();
    EXPECT_EQ(0, fake.closes);
    EXPECT_EQ(0, fake.destroys);
    EXPECT_EQ(0u, fake.deleted);
    EXPECT_EQ((int)FM_GPU_SESSION_RESTING, fake.state);
    EXPECT_EQ(1u, state->rests);
    EXPECT_EQ(1u, state->hides);
    EXPECT_EQ(1, Focal_RuntimePicturesGpu_kept());
    /* A frame for a page that is not shown is not taken. */
    EXPECT_NE(0, unit->frame(720, 480));

    /* The same batch again (the app stayed mounted): no open, no objects
     * made, and what the batch sent stands. */
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_EQ(1u, fake.stats.opens);
    EXPECT_EQ(1u, state->resumes);
    EXPECT_EQ((int)FM_GPU_SESSION_OPEN, fake.state);
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(1u, state->adoptions);
    EXPECT_EQ(1u, state->same_batch);
    EXPECT_EQ(3u, batch.glyph_uploaded);
    EXPECT_EQ(5u, batch.shapes_uploaded);
    /* The artwork's texture is the one made first. */
    EXPECT_EQ(1u, fake.images);
    EXPECT_EQ(1u, fake.next_texture);
    unit->hide();

    /* Another batch with the same glyph cache (the app was mounted anew
     * and the cache given back): the names, and the glyph pages as sent;
     * the shapes are this batch's own packing. */
    page.batch = &second;
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(2u, state->adoptions);
    EXPECT_EQ(1u, state->same_batch);
    EXPECT_EQ(batch.textures[0], second.textures[0]);
    EXPECT_EQ(batch.textures[1], second.textures[1]);
    EXPECT_EQ(batch.buffers[1], second.buffers[1]);
    EXPECT_EQ(3u, second.glyph_allocated);
    EXPECT_EQ(3u, second.glyph_uploaded);
    EXPECT_EQ(0u, second.shapes_uploaded);
    second.shapes_uploaded = 2;
    unit->hide();

    /* Another cache (another font, or one made anew): the glyph textures
     * are all sent again. */
    page.batch = &third;
    page.glyph_epoch = 2;
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(3u, state->adoptions);
    EXPECT_EQ(second.textures[0], third.textures[0]);
    EXPECT_EQ(3u, third.glyph_allocated);
    EXPECT_EQ(0u, third.glyph_uploaded);
    EXPECT_EQ(1u, fake.stats.opens);
    EXPECT_EQ(0, fake.closes);

    /* The owner stops keeping (RENDERER PROCESSOR, the image going): the
     * shown page's session ends at its hide, with everything. */
    Focal_RuntimePicturesGpu_keep(0);
    EXPECT_EQ(0, fake.closes);
    unit->hide();
    EXPECT_EQ(1, fake.closes);
    EXPECT_EQ(1, fake.destroys);
    EXPECT_EQ(1u, fake.deleted); /* the artwork's */
    EXPECT_EQ(0, Focal_RuntimePicturesGpu_kept());
    EXPECT_EQ((int)FM_GPU_SESSION_CLOSED, fake.state);
}

/* A resting session is given back at once when it is no longer kept, and
 * one that ended while it rested (stock's pictures took the pool) is
 * replaced at the next page; a camera being switched off keeps nothing. */
UTEST(runtime_pictures_gpu, a_resting_session_is_dropped_replaced_and_not_kept_at_a_power_off)
{
    reset();
    Focal_RuntimePicturesGpu_keep(1);
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    unit->hide();
    ASSERT_EQ((int)FM_GPU_SESSION_RESTING, fake.state);
    /* Dropped: the renderer's textures and buffers and the artwork's
     * texture are deleted in the session's context. */
    Focal_RuntimePicturesGpu_keep(0);
    EXPECT_EQ(1, fake.closes);
    EXPECT_EQ(1u, state->drops);
    EXPECT_EQ(1u + sizeof batch.textures / sizeof batch.textures[0], fake.deleted);
    EXPECT_EQ(2u, fake.buffers_deleted);
    EXPECT_EQ(0, fake.destroys);
    EXPECT_EQ(0u, fake.told_name);
    EXPECT_EQ((int)FM_GPU_SESSION_CLOSED, fake.state);
    /* Nothing more to drop. */
    Focal_RuntimePicturesGpu_drop();
    EXPECT_EQ(1, fake.closes);

    /* Ended at rest by the session itself: the client's close ran there
     * and nobody is told a page was lost; the next page opens anew. */
    Focal_RuntimePicturesGpu_keep(1);
    ASSERT_EQ(0, unit->show(&page));
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(2, fake.creates);
    unit->hide();
    fake.client->close(fake.client->self, 1);
    fake.state = FM_GPU_SESSION_UNAVAILABLE;
    fake.stats.failed_step = FM_GPU_STEP_MEMORY;
    fake.client->ended(fake.client->self);
    EXPECT_TRUE(fake.posted == 0);
    EXPECT_EQ(0, Focal_RuntimePicturesGpu_kept());
    fake.stats.failed_step = 0;
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_EQ(3u, fake.stats.opens);
    EXPECT_EQ(0u, state->refused);
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(3, fake.creates);
    EXPECT_EQ(0u, state->adoptions);

    /* Stock's first sign of a power off: the hide closes. */
    fake.off = 1;
    unit->hide();
    EXPECT_EQ((int)FM_GPU_SESSION_CLOSED, fake.state);
    EXPECT_EQ(0, Focal_RuntimePicturesGpu_kept());
    fake.off = 0;
    Focal_RuntimePicturesGpu_keep(0);
}

/* The session opened ahead of the first page (Focal_RuntimePicturesGpu_warm):
 * only while it is kept and stock is free for the composition that makes
 * the context; it rests at once, and the first page finds it there. */
UTEST(runtime_pictures_gpu, a_session_opened_ahead_rests_until_the_first_page)
{
    reset();
    /* Not kept: nothing is opened. */
    EXPECT_EQ(-1, Focal_RuntimePicturesGpu_warm());
    EXPECT_EQ(0u, fake.stats.opens);
    Focal_RuntimePicturesGpu_keep(1);
    /* Stock composing: the session goes again, and the caller comes back. */
    fake.stock_free = 0;
    EXPECT_EQ(0, Focal_RuntimePicturesGpu_warm());
    EXPECT_EQ(1u, state->warm_busy);
    EXPECT_EQ((int)FM_GPU_SESSION_CLOSED, fake.state);
    EXPECT_EQ(0, fake.posts);
    /* The driver's memory refuses it. */
    fake.stock_free = 1;
    fake.refuse = 1;
    EXPECT_EQ(-1, Focal_RuntimePicturesGpu_warm());
    EXPECT_EQ(1u, state->warm_refused);
    EXPECT_EQ(0u, state->refused);
    fake.refuse = 0;
    EXPECT_EQ(1, Focal_RuntimePicturesGpu_warm());
    EXPECT_EQ(1u, state->warms);
    EXPECT_EQ(1, fake.composes_asked);
    EXPECT_EQ(1, Focal_RuntimePicturesGpu_kept());
    /* Its first composition: the context, and nothing drawn. */
    ASSERT_EQ(0, compose());
    EXPECT_EQ((int)FM_GPU_SESSION_RESTING, fake.state);
    EXPECT_EQ(0, fake.draws);
    EXPECT_EQ(0, fake.creates);
    EXPECT_EQ(0u, state->draws);
    /* Asked again: it is there. */
    EXPECT_EQ(1, Focal_RuntimePicturesGpu_warm());
    EXPECT_EQ(3u, fake.stats.opens);

    /* The first page: no open; its first draw makes the renderer's objects. */
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_EQ(3u, fake.stats.opens);
    EXPECT_EQ(1u, state->resumes);
    /* Shown: nothing is opened ahead. */
    EXPECT_EQ(-1, Focal_RuntimePicturesGpu_warm());
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(1, fake.creates);
    EXPECT_EQ(1, fake.draws);
    EXPECT_EQ(1u, state->creations);
    unit->hide();

    /* A page shown before the session opened ahead reached its first
     * composition takes it as it is. */
    Focal_RuntimePicturesGpu_keep(0);
    Focal_RuntimePicturesGpu_keep(1);
    ASSERT_EQ(1, Focal_RuntimePicturesGpu_warm());
    ASSERT_EQ((int)FM_GPU_SESSION_WAITING, fake.state);
    ASSERT_EQ(0, unit->show(&page));
    EXPECT_EQ(4u, fake.stats.opens);
    ASSERT_EQ(0, unit->frame(720, 480));
    ASSERT_EQ(0, compose());
    EXPECT_EQ(2, fake.draws);
    Focal_RuntimePicturesGpu_keep(0);
    unit->hide();
    EXPECT_EQ((int)FM_GPU_SESSION_CLOSED, fake.state);
}

UTEST_MAIN()
