/* A still scaled down inside its own memory, with a border around it, and its file cut to the border's window
 * (FM_PICTURE_CANVAS_SCALES): X-Processor 4, the X-T4 2.12, whose addresses are below. decomp/mods/matte/README.md "X-T4"
 * has the behavior.
 *
 * The developed picture has no spare memory around it, so the border goes inside it: the picture is
 * scaled down in place (lib/matte/inset; by the camera's resize engine in engine.c, else by the cores) and the JPEG
 * encoder reads only the window that the picture and its border fill. A border asked for around the picture gets a larger
 * canvas (canvas.c) instead, taken before the header is written: the picture is copied into it, and the encoder reads
 * that. The capture sizes, the codec's size and resource tables and every descriptor of the shot stay stock:
 * the codec's resource selector spins on a size it does not list.
 *
 * Order of one JPEG file, all emulated 2026-12-23:
 *   1. still_header_build 0x021ac144 fills the Exif record and writes the file's header. Its size is
 *      stored here, before anything is drawn. FM_PictureShape_scaledHeader() asks the border's owner about the whole shot at
 *      this point, stores the window's size and keeps the shot in waiting[], by the address of its plane.
 *   2. The 160x120 thumbnail and the 640x480 preview are encoded from small planes of their own, whose
 *      black bars letterbox the picture. small_reached() draws the same border in them; it finds
 *      the shot by the planes that the photo's own context names, so another file's header in between,
 *      a RAF's or the next photo's, does no harm.
 *   3. The picture is encoded. The owner enrolls the pass below as the last one, after every effect and
 *      the date stamp, so the border stays one solid color. When it is drawn, cleanup() narrows the request
 *      to the window. The encoder writes the JPEG's size from that request, and reads it again when it
 *      repeats an encode for a smaller file.
 *
 * With FINE+RAW the RAF comes first, with a header of its own kind and a reduced plane: neither
 * matches, so the RAF and the preview inside it stay stock.
 *
 * A JPEG is made by one of two lists of steps (0x025f1de8): 30 29 38 2d 27 35 (header, thumbnail, its end, preview,
 * picture, tags) for an ordinary photo, and 33 2a 39 2e 28 36 for the picture of a photo with Clarity, one with red
 * eyes corrected and most RAW CONVERSIONs. The first list's header is of kind 1, the second's of kind 0. The second
 * list begins after Clarity's last step, so the border is drawn on the finished picture there too. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "fm_caches.h"
#include "../../include/fm_picture_canvas.h"
#include "fm_matte_frame.h"
#include "fm_matte_inset.h"
#include "fm_still_run_events.h"
#include "fm_still_source.h"
#include "canvas.h"
#include "engine.h"
#include "lanes.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

extern void *malloc(size_t bytes);
extern void free(void *);

static FM_PictureBorderAsked owner;
void FM_PictureShape_setBorder(FM_PictureBorderAsked asked) { owner = asked; }

/* The still context's descriptor of a plane. */
struct plane_descriptor { unsigned int type, address, bytes, stride_bytes, width_bytes, height; };

typedef struct {
    unsigned int source;                /* the picture's plane; 0: no shot, TAKEN: one that is being written down */
    uintptr_t context;                  /* the photo's still context, and the kind of its header */
    unsigned int kind;
    /* Where stock's encodes of this file's small pictures read their planes, when they begin. */
    const struct plane_descriptor *thumbnail, *preview;
    unsigned int width, height;         /* the whole plane */
    struct FM_crop_layout layout;       /* the border, inside it */
    unsigned int canvas;                /* its number: the border goes around the photo; 0: inside it */
    unsigned char luma;
} Shot;

/* Shots whose header is written and whose picture is still to come. A shot leaves the list when its picture is encoded, or
 * when a header names its plane or its file again. When the list is full, the new photo stays stock. */
enum { WAITING = 4, TAKEN = 1 };
static Shot waiting[WAITING];

/* For the checks: headers changed, pictures and small pictures drawn, and what went wrong. */
volatile unsigned int FM_PictureShape_scaledHeaders, FM_PictureShape_scaledPictures, FM_PictureShape_scaledSmallPictures,
    FM_PictureShape_scaledMissed, FM_PictureShape_scaledSmallMissed,
    FM_PictureShape_scaledRefused,      /* photos left stock because the still passes do not take their plane */
    FM_PictureShape_scaledFull;         /* and because four others wait for their pictures */

/* The plane is another photo's now, and the photo of this context gets a new header of this kind. */
static void forget(unsigned int source, uintptr_t context, unsigned int kind)
{
    for (unsigned int i = 0; i < WAITING; ++i)
        if (waiting[i].source == source ||
            (waiting[i].source > TAKEN && waiting[i].context == context && waiting[i].kind == kind)) {
            FM_PictureShape_canvasForget(waiting[i].canvas);
            waiting[i].source = 0;
        }
}

static bool keep(const Shot *shot)
{
    for (unsigned int i = 0; i < WAITING; ++i)
        if (__sync_bool_compare_and_swap(&waiting[i].source, 0, TAKEN)) {
            Shot kept = *shot;
            kept.source = TAKEN;
            waiting[i] = kept;
            __atomic_store_n(&waiting[i].source, shot->source, __ATOMIC_RELEASE);
            return true;
        }
    return false;
}

/* ---- 1. The header. ---- */

enum {
    /* A header's kind: a RAF's is 2, a TIFF's 4 and 5. */
    HEADER_JPEG_FINISHED = 0,           /* the JPEG of a photo with Clarity, among others */
    HEADER_JPEG = 1,
    /* The still context: the picture's plane, the first of two pictures' and the one of a shot marked at SMALL_SHOT. */
    CONTEXT_PLANE = 0xd4, CONTEXT_FIRST_PLANE = 0xf0, CONTEXT_SMALL_PLANE = 0x1b4,
    /* Their previews and thumbnails; the first of two pictures' are in a record of its own. */
    CONTEXT_PREVIEW = 0x144, CONTEXT_THUMBNAIL = 0x17c, CONTEXT_SMALL_PREVIEW = 0x1d0, CONTEXT_SMALL_THUMBNAIL = 0x1ec,
    CONTEXT_FIRST_RECORD = 0x4c74, FIRST_PREVIEW = 0xd0, FIRST_THUMBNAIL = 0xec,
    CONTEXT_SMALL_SHOT = 0x5ae, CONTEXT_SHOT_TYPE = 0x5b0, CONTEXT_SHOT_FLAGS = 0xb58,
    SHOT_TWO_PICTURES = 0x19, SHOT_TWO_PICTURES_TOO = 0x1a, SHOT_FLAG_TWO_PICTURES = 0x400,
    TAGS_TO_RECORD = 0x3494,            /* from photo_header_stamp's second argument to the Exif record */
    RECORD_WIDTH = 0x2a0, RECORD_HEIGHT = 0x2a4,        /* PixelXDimension, PixelYDimension */
    HEADER_STAMP_CALL = 0x18c,          /* the call after exif_record_fill, before the header is written */
};

extern char still_header_build[];
extern void photo_header_stamp(uintptr_t context, uintptr_t tags);

struct jpeg_planes { const struct plane_descriptor *picture, *preview, *thumbnail; };

/* The planes that become the JPEG of this kind, as the step that encodes them (0x0220a0e8) chooses them. The header's step
 * (0x022108a4) goes by the same rule. */
static struct jpeg_planes jpeg_planes(uintptr_t context, unsigned int kind)
{
    const unsigned int type = *(const unsigned char *)(context + CONTEXT_SHOT_TYPE);
    uintptr_t picture = context + CONTEXT_PLANE, preview = context + CONTEXT_PREVIEW, thumbnail = context + CONTEXT_THUMBNAIL;
    if (type == SHOT_TWO_PICTURES || type == SHOT_TWO_PICTURES_TOO ||
        (*(const unsigned int *)(context + CONTEXT_SHOT_FLAGS) & SHOT_FLAG_TWO_PICTURES)) {
        if (kind == HEADER_JPEG) {
            uintptr_t record;
            __builtin_memcpy(&record, (const void *)(context + CONTEXT_FIRST_RECORD), sizeof record);
            picture = context + CONTEXT_FIRST_PLANE;
            preview = record ? record + FIRST_PREVIEW : 0;
            thumbnail = record ? record + FIRST_THUMBNAIL : 0;
        }
    } else if (kind == HEADER_JPEG_FINISHED && *(const unsigned char *)(context + CONTEXT_SMALL_SHOT) == 1) {
        picture = context + CONTEXT_SMALL_PLANE;
        preview = context + CONTEXT_SMALL_PREVIEW;
        thumbnail = context + CONTEXT_SMALL_THUMBNAIL;
    }
    return (struct jpeg_planes){(const struct plane_descriptor *)picture, (const struct plane_descriptor *)preview,
                                (const struct plane_descriptor *)thumbnail};
}

/* Whether lib/still-passes will take this plane when its encode begins. The file states its size before that, so a
 * plane it would refuse has to stay stock from here on. */
static bool drawable(const struct plane_descriptor *plane)
{
    return FM_StillPlaneAccepted(&(FM_StillPlaneWindow){
        .address = plane->address, .stride = plane->stride_bytes, .window = {0, 0, plane->width_bytes / 2, plane->height}});
}

#ifdef FM_SCALED_CANVAS_HOST_TEST
extern unsigned char input_cont_mode;
#define DRIVE input_cont_mode
#else
#include "xt4-212/capture_stock.h"
#endif

/* A canvas around the photo, or false for a photo that is scaled down after all. */
static bool plan_around(const struct FM_PictureBorder *border, Shot *shot)
{
    const bool fixed = border->ratio == FM_PICTURE_BORDER_FIXED;
    struct FM_crop_layout layout;
    if (!border->around || DRIVE || !FM_PictureShape_engineUsable() ||
        !FM_MatteFrame_around(shot->width, shot->height, border->percent, border->ratio == FM_PICTURE_BORDER_AS_PHOTO,
                              fixed ? border->width : 0, fixed ? border->height : 0, &layout))
        return false;
    shot->canvas = FM_PictureShape_canvasTake(shot->source, layout.window.width, layout.window.height);
    if (!shot->canvas)
        return false;
    shot->layout = layout;
    return true;
}

/* The one-core drawing's plan. */
static bool plan_inset(const struct FM_crop_layout *layout, struct FM_MatteInset *inset)
{
    return FM_Matte_insetPlan(*layout, &FM_Matte_fourTaps, inset);
}

static bool plan(const struct plane_descriptor *plane, unsigned int width, unsigned int height, Shot *shot)
{
    struct FM_MatteInset inset;
    struct FM_PictureBorder border = {0};
    if (!owner || !owner(&border))
        return false;
    /* The header describes this plane and nothing else: a picture saved at another size than its plane's (stock's own,
     * or one that aspect-ratio crops) stays stock. */
    if (plane->width_bytes / 2 != width || plane->height != height)
        return false;
    *shot = (Shot){.source = plane->address, .width = width, .height = height, .luma = (unsigned char)border.luma};
    const bool fixed = border.ratio == FM_PICTURE_BORDER_FIXED;
    if (!(border.ratio == FM_PICTURE_BORDER_AS_PHOTO
              ? FM_MatteFrame_scaled(width, height, border.percent, &shot->layout)
              : FM_MatteFrame_plan(width, height, border.percent, fixed ? border.width : 0, fixed ? border.height : 0,
                                   &shot->layout)) ||
        !plan_inset(&shot->layout, &inset))
        return false;
    if (!drawable(plane)) {
        ++FM_PictureShape_scaledRefused;
        return false;
    }
    (void)plan_around(&border, shot);
    return true;
}

__attribute__((used)) void FM_PictureShape_scaledHeader(uintptr_t context, uintptr_t tags, const unsigned char *kind)
{
    struct jpeg_planes planes;
    unsigned int *width = (unsigned int *)(tags + TAGS_TO_RECORD + RECORD_WIDTH);
    unsigned int *height = (unsigned int *)(tags + TAGS_TO_RECORD + RECORD_HEIGHT);
    Shot shot;
    photo_header_stamp(context, tags);
    if (kind[1] != HEADER_JPEG && kind[1] != HEADER_JPEG_FINISHED)
        return;
    planes = jpeg_planes(context, kind[1]);
    if (planes.picture->address <= TAKEN)
        return;
    forget(planes.picture->address, context, kind[1]);
    if (!plan(planes.picture, *width, *height, &shot))
        return;
    shot.context = context;
    shot.kind = kind[1];
    shot.thumbnail = planes.thumbnail;
    shot.preview = planes.preview;
    if (!keep(&shot)) {
        FM_PictureShape_canvasForget(shot.canvas);
        ++FM_PictureShape_scaledFull;
        return;
    }
    *width = shot.layout.window.width;
    *height = shot.layout.window.height;
    ++FM_PictureShape_scaledHeaders;
}

/* still_header_build holds its second argument, whose second byte is the header's kind, in r9 here. */
__attribute__((naked)) void FM_PictureShape_scaledHeaderEntry(void)
{
    __asm__("mov r2, r9\n"
            "b FM_PictureShape_scaledHeader\n");
}
FM_HOOK_BL((unsigned int)&still_header_build + HEADER_STAMP_CALL, FM_PictureShape_scaledHeaderEntry);

/* ---- 2. The thumbnail and the preview. ---- */

enum { PREVIEW_WIDTH = 640, PREVIEW_HEIGHT = 480, THUMBNAIL_WIDTH = 160, THUMBNAIL_HEIGHT = 120 };

static bool draw_small(const Shot *shot, uint8_t *pixels, unsigned int width, unsigned int height)
{
    const struct FM_crop_rect saved = {0, 0, shot->width, shot->height};
    struct FM_crop_layout layout;
    struct FM_MatteInset inset;
    unsigned int pitch = 2 * width, bytes = pitch * height;
    if (!pixels ||
        !FM_MatteFrame_small(&shot->layout, saved, shot->width, shot->height, width, height, &layout) ||
        !plan_inset(&layout, &inset))
        return false;
    enum { ALIGNED = 8 };
    const size_t work_bytes = FM_Matte_insetScratch(&inset);
    void *work = malloc(work_bytes + ALIGNED - 1);
    if (!work)
        return false;
    void *scratch = (void *)(((uintptr_t)work + ALIGNED - 1) & ~(uintptr_t)(ALIGNED - 1));
    (void)FM_Caches_transfer(pixels, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    const bool drawn = FM_Matte_inset(pixels, bytes, pitch, layout, &FM_Matte_fourTaps, shot->luma, scratch, work_bytes);
    if (drawn) {
        const struct FM_crop_rect window = layout.window;
        const unsigned int bottom = window.top + window.height, right = window.left + window.width;
        FM_Matte_insetFill(pixels, pitch, (struct FM_crop_rect){0, 0, width, window.top}, 0);
        FM_Matte_insetFill(pixels, pitch, (struct FM_crop_rect){0, bottom, width, height - bottom}, 0);
        FM_Matte_insetFill(pixels, pitch, (struct FM_crop_rect){0, window.top, window.left, window.height}, 0);
        FM_Matte_insetFill(pixels, pitch, (struct FM_crop_rect){right, window.top, width - right, window.height}, 0);
        (void)FM_Caches_transfer(pixels, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
    free(work);
    return drawn;
}

/* The shot whose thumbnail or preview lies at `source`. Asked while stock encodes that plane, so the photo it belongs to
 * names it now; the planes of two photos in work differ. */
static const Shot *small_of(unsigned int source, bool thumbnail)
{
    for (unsigned int i = 0; i < WAITING; ++i) {
        const Shot *shot = &waiting[i];
        if (__atomic_load_n(&shot->source, __ATOMIC_ACQUIRE) <= TAKEN)
            continue;
        const struct plane_descriptor *plane = thumbnail ? shot->thumbnail : shot->preview;
        if (plane && plane->address == source)
            return shot;
    }
    return 0;
}

/* The begin of an encode that is not a main still's. Only the two whole frames of a shot are drawn on. */
static void small_reached(const struct FM_StillSmallReached *reached)
{
    const FM_StillRect window = reached->plane.window;
    const unsigned int source = reached->plane.address, width = window.width, height = window.height;
    const Shot *shot;
    if (!source || window.x || window.y || reached->plane.stride != 2 * width ||
        !((width == PREVIEW_WIDTH && height == PREVIEW_HEIGHT) || (width == THUMBNAIL_WIDTH && height == THUMBNAIL_HEIGHT)))
        return;
    shot = small_of(source, width == THUMBNAIL_WIDTH);
    if (!shot)
        return;
    if (!draw_small(shot, reached->pixels, width, height)) {
        ++FM_PictureShape_scaledSmallMissed;
        return;
    }
    ++FM_PictureShape_scaledSmallPictures;
}
FM_ON(FM_StillSmallReached, small_reached);

/* ---- 3. The picture: a still pass. ---- */

typedef struct {
    Shot shot;
    FM_StillSource source;
    bool captured;                      /* no RAW CONVERSION, whose picture and pool are playback's */
} Picture;

typedef struct {
    const Picture *picture;
    unsigned int step;                  /* the next of FM_Matte_insetRows' */
    bool engine;                        /* the resize engine draws it, */
    bool around;                        /* or engine and cores around the photo, on its canvas; */
    bool lanes;                         /* or four cores do; otherwise the caller alone, a few rows a call */
} Run;
static struct FM_MatteInset inset;      /* the picture's: the chain runs on one still at a time and keeps 64 bytes for a pass */

enum { STEP_ROWS = 16 };

/* Asked once for every main still. */
const void *FM_PictureShape_scaledShot(const FM_StillShot *still)
{
    static Picture picture;
    FM_StillSource source;
    if (!FM_StillSourceOf(still, &source))
        return NULL;
    const FM_StillRect window = source.plane.window;
    for (unsigned int i = 0; i < WAITING; ++i) {
        if (waiting[i].source != source.plane.address)
            continue;
        picture = (Picture){waiting[i], source, still->origin == FM_STILL_CAPTURE};
        waiting[i].source = 0;
        /* From here on the end of this picture's encode gives the canvas back if nothing else does. */
        if (!window.x && !window.y && window.width == picture.shot.width && window.height == picture.shot.height &&
            (!picture.shot.canvas || FM_PictureShape_canvasBegin(picture.shot.canvas)))
            return &picture;
        FM_PictureShape_canvasForget(picture.shot.canvas);
        FM_PictureShape_canvasDrop(picture.shot.canvas, false);
        ++FM_PictureShape_scaledMissed;
        return NULL;
    }
    return NULL;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description, void *state,
                    size_t *scratch_bytes)
{
    (void)self;
    const Picture *picture = shot->settings;
    if (description->width != picture->shot.width || description->height != picture->shot.height ||
        (!picture->shot.canvas && !plan_inset(&picture->shot.layout, &inset))) {
        FM_PictureShape_canvasDrop(picture->shot.canvas, false);
        ++FM_PictureShape_scaledMissed;
        return false;
    }
    Run *run = state;
    run->picture = picture;
    run->around = false;
    if (picture->shot.canvas) {
        FM_PictureShape_aroundOpen();
        run->around = true;
        scratch_bytes[0] = 0;
        return true;
    }
    run->engine = picture->captured && FM_PictureShape_engineOpen(&picture->shot.layout);
    run->lanes = !run->engine && FM_PictureShape_lanesOpen(&picture->shot.layout);
    scratch_bytes[0] = run->engine || run->lanes ? 0 : FM_Matte_insetScratch(&inset);
    return true;
}

/* The rows of the picture replace each other from its middle outward, so nothing is drawn until all of
 * it is there; then a few rows a call, so that the chain can let the tasks below it run. */
static FM_StillProgress draw(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    Run *run = state;
    const Shot *shot = &run->picture->shot;
    const unsigned int height = shot->height;
    if (view->rect.y + view->rect.height < height)
        return (FM_StillProgress){FM_STILL_WAIT, 0};
    if (run->around) {
        struct canvas canvas;
        /* Stock may have cleared its list while the chain rested. */
        if (!FM_PictureShape_canvasGet(shot->canvas, &canvas))
            return (FM_StillProgress){FM_STILL_WAIT, 0};        /* not valid here: the chain stops the pass */
        switch (FM_PictureShape_aroundDraw(view->pixels, view->stride, &shot->layout, shot->luma, canvas.pixels, canvas.pitch,
                                           canvas.bytes)) {
        case AROUND_MORE: return (FM_StillProgress){FM_STILL_RETRY, 0};
        case AROUND_DONE: return (FM_StillProgress){FM_STILL_DONE, height};
        default: return (FM_StillProgress){FM_STILL_WAIT, 0};
        }
    }
    if (run->engine) {
        switch (FM_PictureShape_engineDraw(view->pixels, view->stride, &shot->layout, shot->luma)) {
        case ENGINE_MORE: return (FM_StillProgress){FM_STILL_RETRY, 0};
        case ENGINE_DONE: return (FM_StillProgress){FM_STILL_DONE, height};
        case ENGINE_LANES:
            run->engine = false;
            run->lanes = true;
            return (FM_StillProgress){FM_STILL_RETRY, 0};
        default: return (FM_StillProgress){FM_STILL_WAIT, 0};   /* not valid here: the chain stops the pass */
        }
    }
    if (run->lanes) {
        switch (FM_PictureShape_lanesDraw(view->pixels, view->stride, &shot->layout, shot->luma)) {
        case LANES_MORE: return (FM_StillProgress){FM_STILL_RETRY, 0};
        case LANES_DONE: return (FM_StillProgress){FM_STILL_DONE, height};
        default: return (FM_StillProgress){FM_STILL_WAIT, 0};   /* not valid here: the chain stops the pass */
        }
    }
    if (!run->step) {
        if (!scratch.slots[0] || !FM_Matte_insetFits(&inset, view->pixels, view->stride))
            return (FM_StillProgress){FM_STILL_WAIT, 0};        /* not valid here: the chain stops the pass */
        FM_Matte_insetBegin(view->pixels, view->stride, &inset, scratch.slots[0]);
    }
    FM_Matte_insetRows(view->pixels, view->stride, &inset, shot->luma, scratch.slots[0], run->step, STEP_ROWS);
    run->step += STEP_ROWS;
    if (run->step < FM_Matte_insetSteps(&inset))
        return (FM_StillProgress){FM_STILL_RETRY, 0};
    return (FM_StillProgress){FM_STILL_DONE, height};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const Picture *picture = ((const Run *)state)->picture;
    FM_PictureShape_engineClose();
    FM_PictureShape_lanesClose();
    if (!picture)
        return;
    if (picture->shot.canvas) {
        const bool stuck = FM_PictureShape_aroundStuck();
        if (outcome == FM_STILL_COMPLETED && FM_PictureShape_canvasSend(picture->shot.canvas, &picture->source, stuck)) {
            ++FM_PictureShape_scaledPictures;
            return;
        }
        FM_PictureShape_canvasDrop(picture->shot.canvas, stuck);    /* the encoder reads the photo as it is */
        ++FM_PictureShape_scaledMissed;
        return;
    }
    if (outcome != FM_STILL_COMPLETED) {
        ++FM_PictureShape_scaledMissed;
        return;
    }
    const struct FM_crop_rect window = picture->shot.layout.window;
    FM_StillSourceNarrow(&picture->source, (FM_StillRect){window.left, window.top, window.width, window.height});
    ++FM_PictureShape_scaledPictures;
}

static const FM_StillScratchSpec scratch[] = {
    {.bytes = 4, .alignment = 8, .first = {FM_STILL_CHANGE, 0}, .last = {FM_STILL_CHANGE, 0}},
};
static const FM_StillStage stages[] = {{.kind = FM_STILL_SEQUENTIAL, .run.sequential = draw}};
const FM_StillPass FM_PictureShape_scaledPass = {
    .state_bytes = sizeof(Run), .state_alignment = 8, .scratch = scratch, .scratch_count = 1,
    .stages = stages, .stage_count = 1, .active = active, .prepare = prepare, .cleanup = cleanup,
};
