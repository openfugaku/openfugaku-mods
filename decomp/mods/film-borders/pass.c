/* The frame and NEGATIVE on the developed picture: the inversion row by row,
 * then the frame over the saved window's edges once every row is there. */
#include "pass.h"
#include "fm_border_print.h"
#include "fm_features.h"
#include "fm_film_negative.h"

volatile unsigned int borders_shots, borders_last_status, borders_last_style, borders_last_frame,
    borders_last_width, borders_last_height, borders_last_window_x, borders_last_window_y;
char borders_last_top[FM_BORDER_LABEL_SIZE], borders_last_bottom[FM_BORDER_LABEL_SIZE];
volatile unsigned int negative_shots, negative_last_status, negative_last_width, negative_last_height;

typedef struct {
    FM_BorderLook look;
    FM_StillRect saved;
    unsigned int unit;
    bool drawing, print_held, negative_held;
} BorderShot;

/* Pictures are offered one at a time. Only the sequential stage reads this
 * layout; NEGATIVE's rows, which may run on two cores, read the state. */
static struct FM_Border_layout layout;
static bool framed;

void FM_BorderStartPicture(void)
{
    framed = false;
    negative_last_status = 1;
}

int film_borders_insets(unsigned int insets[3])
{
    if (!framed || FM_FEATURE_HIDDEN())
        return 0;
    insets[0] = layout.left;
    insets[1] = layout.right;
    insets[2] = layout.bottom;
    return layout.bleed ? 2 : 1;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    BorderShot *run = state;
    run->look = *(const FM_BorderLook *)shot->settings;
    run->saved = desc->saved;
    return true;
}

#if FM_STILL_HAS_NEGATIVE
/* With NEGATIVE on, the frame is in the negative's colors, its holes clear. */
static void negative_frame(struct FM_Border_layout *frame)
{
    const struct FM_Negative_chroma *table = FM_StillBorderNegative();
    frame->hole_color = FM_BORDER_CLEAR_HOLE;
    frame->ground = FM_Negative_word(table, frame->style == FM_BORDER_NEGATIVE ? 0x80800000u : frame->ground);
    frame->ink = FM_Negative_word(table, frame->ink);
}

static void start_negative(BorderShot *run, const FM_StillReadView *view)
{
    ++negative_shots;
    negative_last_width = view->rect.width;
    negative_last_height = view->rect.height;
    if (((uintptr_t)view->pixels | view->stride) & 3u)
        negative_last_status = 5;
    else if (!FM_StillBorderHold(FM_STILL_BORDER_NEGATIVE))
        negative_last_status = 7;
    else {
        run->negative_held = true;
        negative_last_status = 0;
    }
    run->look.negative = run->negative_held;
}

static void negative(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const BorderShot *run = state;
    if (run->look.negative)
        FM_Negative_rows(FM_StillBorderNegative(), view->pixels, view->rect.width / 2u, view->rect.height,
                         view->stride);
}
#endif

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    BorderShot *run = state;
#if FM_STILL_HAS_NEGATIVE
    if (run->look.negative)
        start_negative(run, view);
#endif
    if (run->look.style < 0)
        return run->look.negative ? FM_STILL_APPLY : FM_STILL_SKIP;

    const FM_StillRect saved = run->saved;
    ++borders_shots;
    borders_last_style = run->look.style;
    borders_last_width = saved.width;
    borders_last_height = saved.height;
    borders_last_window_x = saved.x;
    borders_last_window_y = saved.y;
    uintptr_t pixels = (uintptr_t)view->pixels + saved.y * view->stride + 2u * saved.x;
    if ((saved.width & 1u) || ((pixels | view->stride) & 3u) ||
        FM_Border_layout(run->look.style, saved.width, saved.height, &layout)) {
        borders_last_status = 2;
        return run->look.negative ? FM_STILL_APPLY : FM_STILL_SKIP;
    }
    if (layout.bleed && !FM_StillBorderHold(FM_STILL_BORDER_PRINT)) {
        borders_last_status = 4;
        return run->look.negative ? FM_STILL_APPLY : FM_STILL_SKIP;
    }
    run->print_held = layout.bleed;
#if FM_STILL_HAS_NEGATIVE
    if (run->look.negative)
        negative_frame(&layout);
#endif
    unsigned int frame = run->look.frame;
    if (!frame || frame > FM_BORDER_FRAMES)
        frame = 1;
    run->look.frame = frame;
    FM_Border_labels((int)layout.bleed, frame, layout.text_limit, run->look.film, run->look.recipe,
                      borders_last_top, borders_last_bottom);
    layout.barcode = layout.bleed ? frame : 0;
    run->drawing = true;
    return FM_STILL_APPLY;
}

static FM_StillProgress border(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    BorderShot *run = state;
    unsigned int frontier = view->rect.y + view->rect.height;
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, frontier};
    if (!run->drawing)
        return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
    if (frontier < run->saved.y + run->saved.height)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};

    const FM_StillRect saved = run->saved;
    const struct FM_Border_raster raster = {
        view->pixels + saved.y * view->stride + saved.x * 2u, saved.width, saved.height, view->stride,
        FM_StillBorderPrint(),
    };
    int result = FM_Border_draw_step(&raster, &layout, borders_last_top, borders_last_bottom, run->unit++);
    if (result > 0)
        return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
    run->drawing = false;
    borders_last_status = result ? 2 : 0;
    if (!result) {
        framed = true;
        borders_last_frame = run->look.frame;
        if (run->look.advance)
            borders_frame = (int)(run->look.frame % FM_BORDER_FRAMES + 1u);
    }
    return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const BorderShot *run = state;
    if (run->print_held)
        FM_StillBorderRelease(FM_STILL_BORDER_PRINT);
    if (run->negative_held)
        FM_StillBorderRelease(FM_STILL_BORDER_NEGATIVE);
    if (outcome == FM_STILL_STOPPED)
        framed = false;
}

static const FM_StillStage stages[] = {
#if FM_STILL_HAS_NEGATIVE
    {.kind = FM_STILL_ROW_LOCAL, .per_pixel = true, .run.rows = negative},
#endif
    {.kind = FM_STILL_SEQUENTIAL, .run.sequential = border},
};
const FM_StillPass FM_BorderPass = {
    .state_bytes = sizeof(BorderShot), .state_alignment = __alignof__(BorderShot),
    .stages = stages, .stage_count = sizeof stages / sizeof *stages, .active = active,
    .prepare = prepare, .settle = settle, .cleanup = cleanup,
    .settle_without_pixels = true,
};
