#include "pass.h"

#if defined(A7_CARD_TARGET) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

extern volatile int date_stamp_on, date_stamp_style, date_stamp_format, date_stamp_corner;
extern volatile unsigned int date_stamp_shots, date_stamp_last_status;
extern struct stamp_box date_stamp_last_box;
extern int film_borders_insets(unsigned int insets[3]) __attribute__((weak));

typedef struct {
    FM_StillRect saved;
    unsigned int insets[3], style, corner, unit;
    char text[STAMP_TEXT_MAX + 1];
    bool negative, drawn;
} StampShot;

int FM_DateStampValue(FM_StillOrigin origin)
{
    (void)origin;
    if (date_stamp_on != 1)
        return 0;
    unsigned int style = date_stamp_style, format = date_stamp_format, corner = date_stamp_corner;
    if (style >= STAMP_STYLES || format >= STAMP_FORMATS || corner >= STAMP_CORNERS)
        return -1;
    return 1 + (int)(style | format << 2 | corner << 4);
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return *(const int *)shot->settings != 0;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    StampShot *run = state;
    int value = *(const int *)shot->settings;
    ++date_stamp_shots;
    if (value < 0) {
        date_stamp_last_status = 3;
        return false;
    }
    unsigned int choices = (unsigned int)(value - 1);
    struct stamp_clock clock = {0};
    FM_DateStampReadClock(&clock);
    if (!stamp_text(run->text, choices >> 2 & 3u, &clock)) {
        date_stamp_last_status = 2;
        return false;
    }

    run->saved = description->saved;
    run->style = choices & 3u;
    run->corner = choices >> 4;
    run->negative = FM_DateStampOnNegative();
    if (film_borders_insets && !film_borders_insets(run->insets))
        run->insets[0] = run->insets[1] = run->insets[2] = 0;
    return true;
}

static FM_StillProgress draw(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    StampShot *run = state;
    const FM_StillRect saved = run->saved;
    uint32_t first = saved.y + stamp_first_row(saved.height, run->insets[2]);
    uint32_t frontier = view->rect.y + view->rect.height;
    if (run->drawn)
        return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
    if (frontier < saved.y + saved.height) {
        if (view->rect.y == first)
            return (FM_StillProgress){FM_STILL_WAIT, first};
        return (FM_StillProgress){FM_STILL_PROGRESS, frontier < first ? frontier : first};
    }

    uint32_t origin = view->rect.y > saved.y ? view->rect.y : saved.y;
    struct stamp_target target = {
        view->pixels + (origin - view->rect.y) * view->stride + saved.x * 2,
        view->stride, saved.width, saved.height, run->insets[0], run->insets[1], run->insets[2],
    };
    struct stamp_box box;
    int result = stamp_draw_unit(&target, origin - saved.y, run->text, run->style,
                                 run->corner, run->negative, run->unit++, &box);
    if (result > 0)
        return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
    if (!result)
        date_stamp_last_box = box;
    date_stamp_last_status = result ? 1 : 0;
    run->drawn = true;
    return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
}

static FM_StillProgress draw_until_end(void *self, void *state, const FM_StillWriteView *view,
                                      FM_StillScratch scratch)
{
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    return draw(self, state, view, scratch);
}

static const FM_StillStage stages[] = {
    {.kind = FM_STILL_SEQUENTIAL, .run.sequential = draw_until_end},
};
const FM_StillPass FM_DateStampPass = {
    .state_bytes = sizeof(StampShot), .state_alignment = __alignof__(StampShot),
    .active = active, .prepare = prepare, .stages = stages, .stage_count = 1,
    .prepare_after_preceding = true,    /* the frame's insets */
};
