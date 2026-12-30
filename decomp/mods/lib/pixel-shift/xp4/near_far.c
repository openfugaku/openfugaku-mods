/* FOCUS STACK = NEAR-FAR. The user marks the nearest and the farthest point with the button that else opens the strip; number and step
 * of the positions come from the lens and the aperture. focus_stack.c takes the photos, focus_move.c moves the lens; nothing here moves anything.
 *
 * Marking: the key scanner's task only sets a flag (ps_near_far_press). ps_near_far_tick waits until the lens is at rest, at most 1.5 s, and notes its position in lens units.
 *
 * The step is even in lens units: a unit moves the image by about the same length everywhere (XF50: 3.06 um near, 3.52 at infinity), so the blur between two positions is about the same everywhere. It is 2.4 times what stock's AUTO
 * focus bracketing takes (0x02344e08: 100 % of 0x012f475c). Stock's number:
 *     depth = 2 x F number x blur (0x5800 of the camera's settings: 413 = 4.13 um), in 1/100 um;   units = depth / sensitivity (0x012f4648: 1/100 um of image per unit, at the near end)
 * Worked out here again, because 0x012f475c uses the floating point unit (a power of 2 for the F number), which this task leaves alone, and because it wants the number of the
 * aperture, for which the live view has only that of the open lens. The F number is the one the screen shows. 0x012f4648 and all it calls only read settings, without floating point.
 * Halfway between two positions everything has a blur of step / (2 x F) = 2.4 x 4.13 um = 10 um, 2.6 pixels of one photo.
 *
 * Writes nothing outside its own data. No floating point. */
#include "parts.h"


/* ---------------------------------------------------------------- stock, read only */
#define SENSITIVITY ((u32 (*)(i32))lens_focus_sensitivity)             /* (zoom); 0xffff = the lens does not say */
#define BLUR        0x5800u
#define SHOWN       (*(volatile u32 *)shown_values_block)          /* the block of values the display shows in the live view; */
#define SHOWN_F     0x504u                                  /* u16: 100 x the F number (0x039c9abc draws it) */
#define LENS_NAME   0x420000u                               /* the lens' own settings: product and name, */
#define LENS_NAME_BYTES 64u
#define LENS_CURVE(zoom) (0x42B100u + 0x26u * (u32)(zoom))  /* and its distances at 19 positions (0x012f7c80) */
#define LENS_CURVE_BYTES 38u

/* ---------------------------------------------------------------- limits; ticks of 20 ms */
#define PLACES       30u
#define STEP_MIN     20u                    /* tenths of a unit, as in focus_stack.c */
#define T_STEADY     10u
#define T_WAIT       75u
#define T_TEXT       150u
#define T_OWED       100u                   /* so long after the magnified view the live view may come */
#define T_LENS       25u                    /* so often the lens is looked at; it is another one after */
#define LENS_CHANGED 3u                     /* so many times in a row */

/* for a computer: what the last mark or plan was worked out from */
struct near_far_record {
    u32 marks;                              /* 0, 1, 2 */
    i32 mark[2];                            /* lens units, in the order they were given */
    u32 mm[2];                              /* thousandths of a mm; 0 = infinity */
    u32 error;                              /* of the last mark, enum ps_error */
    u32 needed;                             /* positions, also when there are too many */
    u32 tenths;                             /* the step, tenths of a unit */
    u32 f_number, blur, sensitivity;        /* what it came from */
    i32 first, last;                        /* the targets */
    u32 lens;                               /* a sum over some of its settings */
};
X70_SHARED struct near_far_record ps_near_far_record;

static volatile u32 mark_pressed;           /* set by the key scanner's task, taken by the tick */
static volatile u32 text_left;              /* ticks the text stays; the key scanner's and the UI task only take it away */
static u32 mark_waited, text_number, lens_ticks, lens_other;
static u32 owed, owed_error, owed_ticks;    /* a point was marked in the magnified view, where our text cannot be: it comes with the live view. Until then another press marks nothing */

/* ---------------------------------------------------------------- the lens */
CODE static u32 lens_sum(i32 zoom) {
    u32 i, sum = (u32)zoom + SETTING_16(0x420317u + 2 * (u32)zoom);
    for (i = 0; i < LENS_NAME_BYTES; i++)
        sum = sum * 31 + (SETTING(LENS_NAME + i) & 0xFFu);
    for (i = 0; i < LENS_CURVE_BYTES; i++)
        sum = sum * 31 + (SETTING(LENS_CURVE(zoom) + i) & 0xFFu);
    return sum;
}

CODE static u32 f_shown(void) {
    u32 block = SHOWN;
    return block >= 0x01000000u && block < 0x08000000u && (block & 3) == 0 ? *(volatile u16 *)(block + SHOWN_F) : 0;
}

CODE static u32 step_now(i32 zoom) {
    struct near_far_record *r = &ps_near_far_record;
    r->f_number = f_shown();
    r->blur = SETTING_16(BLUR) & 0xFFFFu;
    r->sensitivity = SENSITIVITY(zoom) & 0xFFFFu;
    r->tenths = FM_FocusSteps_tenths(r->f_number, r->blur, r->sensitivity);
    return r->tenths;
}

/* The positions, from the two marks and the aperture that is shown now. Returns why there are none */
CODE u32 ps_near_far_plan(i32 far, i32 near, u32 redrive, i16 *target, u32 *places) {
    struct near_far_record *r = &ps_near_far_record;
    struct fm_focus_table table;
    i32 zoom, zero, to, before = 0;
    u32 n, k;
    r->needed = 0;
    if (!ps_stack_lens(&table, &zoom, &zero))
        return E_STACK_LENS;
    if (r->marks != 0 && lens_sum(zoom) != r->lens)
        r->marks = 0;
    if (r->marks != 2)
        return E_POINTS;
    if (step_now(zoom) == 0)
        return E_STACK_LENS;
    n = FM_FocusSteps_count(r->mark[0], r->mark[1], r->tenths, far, near, &r->first, &r->last);
    r->needed = n;
    if (r->tenths < STEP_MIN || r->tenths < (redrive + 1) * 10)
        return E_STACK_STEP;
    if (n < 2)
        return E_STACK_RANGE;
    if (n > PLACES)
        return E_TOO_MANY;
    for (k = 0; k < n; k++) {
        to = FM_FocusSteps_position(r->first, r->last, n, k);
        if (k != 0 && (before - to < (i32)STEP_MIN / 10 || before - to < (i32)redrive + 1))
            return E_STACK_STEP;            /* hardly any way between the near mark and the limit */
        target[k] = (i16)to;
        before = to;
    }
    *places = n;
    return E_NONE;
}

/* ---------------------------------------------------------------- marking */
CODE static u32 chosen(void) {
    return ps_chosen.stack == FM_PixelShift_NEAR_FAR;
}

/* the key scanner's task: the button of the strip went down where the strip could open. 1 = it marks */
CODE u32 ps_near_far_press(void) {
    if (!chosen())
        return 0;
    if (!owed)
        mark_pressed = 1;
    return 1;
}

/* a half press, DISP/BACK, another screen */
CODE void ps_near_far_hide(void) {
    text_left = 0;
}

CODE static void show(u32 error) {
    ps_near_far_record.error = error;
    text_number = (text_number + 1) & 0xFFu;
    text_left = T_TEXT;
}

/* E_BUSY: not yet */
CODE static u32 mark_now(void) {
    static i16 unused[PLACES];
    struct near_far_record *r = &ps_near_far_record;
    struct fm_focus_table table;
    i32 far, near, zoom, zero, at = POSITION;
    u32 redrive, places, sum, lens = ps_focus_limits(&far, &near, &redrive);
    if (lens == LENS_NOT_MANUAL)
        return E_STACK_FOCUS_MODE;
    if (lens == LENS_CANNOT)
        return E_STACK_LENS;
    if (lens == LENS_BUSY || (ps_stack_seen() & ~(u32)(SEEN_AF | (ps_strip_magnified() ? SEEN_NO_VIEW : 0))) != 0 || ps_stack_steady() < T_STEADY)
        return E_BUSY;
    if (!ps_stack_lens(&table, &zoom, &zero) || step_now(zoom) == 0)
        return E_STACK_LENS;
    sum = lens_sum(zoom);
    if (r->marks != 1 || r->lens != sum)
        r->marks = 0;                       /* the third press, or another lens: a new first point */
    r->lens = sum;
    lens_other = 0;
    r->mark[r->marks] = at;
    r->mm[r->marks] = FM_FocusTable_distance(&table, at - zero);
    r->marks++;
    r->needed = 0;
    return r->marks == 2 ? ps_near_far_plan(far, near, redrive, unused, &places) : E_NONE;
}

/* another lens, or another focal length of a zoom: the lens' units mean other distances. Not while it is asleep or starts */
CODE static void watch_lens(void) {
    struct near_far_record *r = &ps_near_far_record;
    struct fm_focus_table table;
    i32 far, near, zoom, zero;
    u32 redrive, lens;
    if (r->marks == 0 || ++lens_ticks < T_LENS)
        return;
    lens_ticks = 0;
    if (!ps_strip_allowed())
        return;
    lens = ps_focus_limits(&far, &near, &redrive);
    if ((lens != LENS_OK && lens != LENS_NOT_MANUAL) || !ps_stack_lens(&table, &zoom, &zero))
        return;
    lens_other = lens_sum(zoom) != r->lens ? lens_other + 1 : 0;
    if (lens_other >= LENS_CHANGED)
        r->marks = lens_other = 0;
}

/* every 20 ms */
CODE void ps_near_far_tick(void) {
    u32 error;
    if (!chosen()) {
        ps_near_far_record.marks = 0;
        mark_pressed = mark_waited = text_left = owed = 0;
        return;
    }
    watch_lens();
    if (text_left != 0)
        text_left = ps_strip_allowed() ? text_left - 1 : 0;
    if (owed) {
        if (ps_strip_allowed()) {
            owed = 0;
            show(owed_error);
        } else if (ps_strip_magnified())
            owed_ticks = 0;
        else if (++owed_ticks >= T_OWED)    /* a set, a menu: no text */
            owed = 0;
        return;
    }
    if (!mark_pressed)
        return;
    error = ps_strip_allowed() || ps_strip_magnified() ? mark_now() : E_BUSY;
    if (error == E_BUSY && ++mark_waited < T_WAIT)
        return;
    mark_pressed = mark_waited = 0;
    if (ps_strip_allowed())                 /* else a set, a menu or something else has come: no text of ours there */
        show(error);
    else if (ps_strip_magnified()) {
        owed = 1;
        owed_error = error;
        owed_ticks = 0;
    }
}

/* ---------------------------------------------------------------- for the screen */

/* 0 = no text; another number for every mark */
CODE u32 ps_near_far_word(void) {
    return text_left != 0 ? 0x100u | text_number : 0;
}

/* of the last mark. value: thousandths of a mm of the near and the far point (0 = infinity), positions, photos. Returns bits 0..7 the error, 8..9 marks, 10 the second one is the nearer one */
CODE u32 ps_near_far_text(u32 *value) {
    const struct near_far_record *r = &ps_near_far_record;
    u32 turned = r->marks == 2 && r->mark[1] > r->mark[0];
    value[0] = r->mm[turned];
    value[1] = r->mm[!turned];
    value[2] = r->needed;
    value[3] = r->needed * ps_dial_photos();
    return r->error | r->marks << 8 | turned << 10;
}

CODE u32 ps_near_far_marks(void) {
    return ps_near_far_record.marks;
}

CODE u32 ps_near_far_needed(void) {
    return ps_near_far_record.needed;
}
