/* What the display shows during a pixel shift set, after Fujifilm's own screen (GFX100S): over the live view the SHIFT icon, "7/20", two lines of text on a dark plate and BACK EXIT, all
 * drawn by stock's display code in stock's font. Then stock's STORING banner, then the normal screen. After an error "STOPPED" and the reason in plain words for 4 s.
 *
 * How: stock's UI task tells the display code (UILIB) which screen to draw by sending it a display event. While a set runs, the events of the live view are
 * replaced by the one of the interval timer screen, and the draw function of that screen draws ours. The UI task itself does not know: its state stays the
 * one of the live view, so shooting, keys and menus work as always. Events of any other screen (menus, playback, warnings) go through, and ours is gone.
 *
 * What it reads of the set is one word, ps_screen(). When that word is 0 and our screen is not up, every hook lets stock go on at once; only the drive mode icon asks ps_on_adv().
 *
 * The hooks and one pointer:
 *   display_event_send        the sender of display events (UI task): replaces the event
 *   display_event_flush       sends the pending display event, once per UI loop pass: puts our event there when no other screen is pending (UI task, 5 to 60 times a second)
 *   ui_post_message           posts a message to a task: takes our keys out while our screen or the strip is up (key scanner task)
 *   tether_view_allowed       may a computer's live view begin: not while its own set runs (USB task)
 *   drive_mode_icon_draw      the drive mode icon of the live view: a small white SHIFT icon while the dial is on our position (display task)
 *   distance_scale_draw, focus_mode_sign_draw   neither while the strip is up (display task)
 *   interval_timer_screen_draw_pointer   the draw function of that screen
 * Our icon and our lines: while one of our drawing calls runs, a stock id stands for our picture or text (lib/art-substitutes, lib/text-substitutes; display task).
 *
 * Writes outside its own data: the pending display event (UI task only). No setting, no property, nothing that waits, no loop without a bound. */
#include "parts.h"
#include "fm_art_substitutes.h"
#include "fm_text_substitutes.h"
#include "shift_icon.generated.h"



#define IS_MOVING(kind) ((kind) == MOVING)
#define CAN_EXIT(kind) ((kind) == SHOOTING || (IS_MOVING(kind) && ps_stack_word() != 0))       /* not on the way back to the first position */
#define FOCUS_DEAD 48u                      /* E_FOCUS_DEAD: the text that comes back after another screen, for as long as the release is blocked */
#define STAYS(word) (KIND(word) == STOPPING && LAST(word) == FOCUS_DEAD)
/* STOPPING: the error is known, but photos are still being stored or the sensor is still being centred. MOVING: the lens moves between two sets; also while they wait for it. STRIP and
 * MARK (the text after a point was marked, for 3 s) come from present(): both only over the plain live view, gone with it */
enum { EMPTY = SCREEN_NONE, SHOOTING = SCREEN_SHOOTING, STORING = SCREEN_STORING, STOPPING = SCREEN_STOPPING, STOPPED = SCREEN_STOPPED, STRIP = SCREEN_STRIP, MOVING = SCREEN_MOVING,
       MARK = SCREEN_MARK };
#define KIND(w)  ((w) & 0xFFu)
#define TAKEN(w) ((w) >> 8 & 0xFFu)
#define TOTAL(w) ((w) >> 16 & 0xFFu)
#define LAST(w)  ((w) >> 24)
#define IS_OVER(kind) ((kind) == STRIP || (kind) == MARK)

/* ---------------------------------------------------------------- stock state, read only except PENDING_EVENT */
#define PENDING_EVENT R32(display_event_pending)      /* the UI task sends it at its next pass, 0 = none; WRITTEN by ps_flush_hook */

/* display events */
#define EV_REC_MODE   0x102u                /* the normal live view screen */
#define EV_MAGNIFIED  0x121u                /* the magnified view of the focus ring; when it is over stock sends no other screen, only UI_STATE says so (camera, 12-26) */
#define EV_TIMER      0x117u                /* the interval timer's screen: ours during a set */
#define EV_CONT_SAVE  0x509u                /* the banner STORING */
#define EV_LAST       0x50Au                /* draw the present screen again; stock sends it often */
#define EV_ADDITIONS  0x900u                /* from here on: marks on top of the present screen */

#define KEY_BACK      0x09u
#define KEY_REPEAT    0x400u
#define KEY_RELEASED  0x800u

/* ---------------------------------------------------------------- state. The emulator tests read some of these by name */
static volatile u32 shown;                  /* what our last event put on the screen (EMPTY = stock's screen is up). Written in the UI task only */
static volatile u32 sent;                   /* the word at that moment; stays after the screen is gone, for a draw that was asked for before, until stock's own timer screen comes */
static u32 posted;                          /* the pending event is ours */
static u32 stock_event;                     /* the last event of stock's we replaced: what stock thinks is on the screen */
static u32 fresh, last_kind;                /* a set began (or ended at once) and its first screen is not up yet; what ps_screen said in the last pass */
static volatile u32 dismissed;              /* DISP/BACK or a half press took the text STOPPED away */
static u32 back_down;                       /* we took DISP/BACK, so its release is ours too (key scanner task only) */
static volatile u32 stock_screen;           /* the last event of stock's that was not a redraw, a mark on top or ours */

/* the screens of the live view that a set replaces. A photo sends 0x11d, 0x11c (half press), 0x153 (no text: the exposure), 0x102 */
CODE static u32 live_view_event(u32 event) {
    return (event >= 0x100u && event <= 0x103u) || event == 0x111u || (event >= 0x11Bu && event <= 0x11Fu) || event == 0x126u || event == 0x12Au || event == 0x153u
        || event == 0x502u || event == 0x503u || event == EV_CONT_SAVE || event == EV_TIMER;
}

CODE static u32 in_rec(void) {
    return UI_MODE == 3 && UI_PENDING == 0;
}

/* the UI task is in the live view or takes a photo, not in a menu */
CODE static u32 in_live_view(void) {
    u32 state = UI_STATE;
    if (state == 0x37u)                     /* the live view while a computer gives the orders: the same screens and events */
        return 1;
    return state == 0x06u || state == 0x0Du || state == 0x12u;
}

/* the word of the set; without a set, or over the text of one that stopped, that of the open strip */
CODE static u32 present(void) {
    u32 word = ps_screen(), strip = ps_strip();
    u32 mark = ps_near_far_word();
    if (mark && !strip && (KIND(word) == EMPTY || KIND(word) == STOPPED))
        return MARK | (mark & 0xFFu) << 8;
    return strip && (KIND(word) == EMPTY || KIND(word) == STOPPED) ? STRIP | (strip & 0xFFu) << 8 : word;
}

CODE u32 ps_live_view_up(void) {
    return stock_screen == 0 || stock_screen == EV_MAGNIFIED || live_view_event(stock_screen);        /* the callers ask for UI_STATE 6 too */
}

/* the word of the set, or 0 when our screen must not be up: no set, movie mode, playback, a power-off on its way */
CODE static u32 wanted(void) {
    u32 word = present();
    if (IS_OVER(KIND(word))) {
        dismissed = KIND(ps_screen()) == STOPPED;           /* the text does not come back after the strip */
        return in_rec() && RECORD_MODE != 0x2Du ? word : 0;
    }
    if (KIND(word) != STOPPED)
        dismissed = 0;
    return !dismissed && in_rec() && RECORD_MODE != 0x2Du ? word : 0;
}

/* what stock had on the screen, when that is a screen that can stay */
CODE static u32 normal_event(void) {
    u32 event = stock_event;
    return (event >= 0x100u && event <= 0x102u) || (event >= 0x11Bu && event <= 0x11Fu) ? event : EV_REC_MODE;
}

/* ---------------------------------------------------------------- the event sender: r0 = the event */
CODE int ps_event_hook(u32 *args) {
    u32 event = args[0], word, kind, ours;
    if (event == EV_LAST || event >= EV_ADDITIONS)
        return 0;
    word = wanted();
    kind = KIND(word);
    ours = posted && (event == EV_TIMER || event == EV_CONT_SAVE);
    posted = 0;
    if (!ours)
        stock_screen = event;
    if (kind == EMPTY) {
        if (ours)                           /* the set ended between ps_flush_hook and here */
            args[0] = normal_event();
        else if (event == EV_TIMER)         /* the real interval timer */
            sent = 0;
        shown = EMPTY;
        return 0;
    }
    if (kind == STOPPED && event >= 0x11Bu && event <= 0x11Fu)      /* the set is over and the user goes on: a half press */
        dismissed = 1;
    if (kind == STRIP && !live_view_event(event))
        ps_strip_gone();
    if (kind == MARK && !live_view_event(event))
        ps_near_far_hide();
    if ((dismissed && !IS_OVER(kind)) || !live_view_event(event)) {
        shown = EMPTY;
        fresh = 0;
        return 0;
    }
    if (shown == EMPTY && !fresh && (kind == STOPPING || kind == STOPPED) && !STAYS(word))
        return 0;                           /* a menu, playback or a warning of stock's came in between: the text does not come back after it */
    fresh = 0;
    if (event != EV_TIMER && event != EV_CONT_SAVE)
        stock_event = event;
    sent = word;
    shown = kind;
    args[0] = kind == STORING ? EV_CONT_SAVE : EV_TIMER;
    return 0;
}

/* ---------------------------------------------------------------- once per pass of the UI loop, just before stock looks at the pending event itself */

/* the live view is there and nothing of stock's waits to be sent; a mere redraw may be replaced, a new screen is drawn anyway */
CODE static u32 may_send(void) {
    u32 event = PENDING_EVENT;
    return in_live_view() && UI_PENDING == 0 && (event == 0 || event == EV_LAST);
}

CODE int ps_flush_hook(u32 *args) {
    u32 word = (ps_buttons_look(), wanted()), kind = KIND(word), now = KIND(present());
    (void)args;
    if (now == EMPTY)
        fresh = 0;
    else if (last_kind == EMPTY || (now == SHOOTING && last_kind != SHOOTING) || (IS_OVER(now) && !IS_OVER(last_kind)))
        fresh = 1;
    last_kind = now;
    if (!may_send())
        return 0;
    if (kind == EMPTY) {
        if (shown != EMPTY && UI_MODE == 3)
            PENDING_EVENT = normal_event();         /* ps_event_hook lets it through and notes that our screen is gone */
        return 0;
    }
    if (shown == EMPTY ? !fresh : word == sent)          /* !fresh: stock has put another screen up, and that stays until stock goes back to the live view */
        return 0;
    if (shown == EMPTY)
        stock_event = 0;
    posted = 1;
    PENDING_EVENT = kind == STORING ? EV_CONT_SAVE : EV_TIMER;
    return 0;
}

/* ---------------------------------------------------------------- DISP/BACK: r0 = the message, its first word the key */
CODE int ps_post_hook(u32 *args) {
    u32 key = *(const volatile u32 *)args[0];
    if (ps_strip_key(key)) {
        args[0] = 0;
        return 1;
    }
    if (key == KEY_BACK) {
        if (shown == EMPTY || !in_live_view())
            return 0;
        back_down = 1;
        if (shown == STOPPED)
            dismissed = 1;
        else if (shown == SHOOTING || IS_MOVING(shown))
            ps_screen_back();
        else if (shown == MARK)
            ps_near_far_hide();
    } else if (key == (KEY_BACK | KEY_RELEASED) && back_down)
        back_down = 0;
    else
        return 0;
    args[0] = 0;                            /* "posted" */
    return 1;
}

/* ---------------------------------------------------------------- drawing. Coordinates: 720 x 480, whatever the display has */
struct part {
    u32 flags;
    u32 id;                                 /* 0x04 icon or message */
    const void *text;
    u32 kind;                               /* 0x0c */
    short x, y, group_x, group_y;           /* 0x10 */
    u16 width, height;                      /* 0x18: icons */
    short box_width, box_height;            /* 0x1c: texts */
    u8 align_x, align_y;                    /* 0x20: 0 left / top, 1 middle, 2 right / bottom */
    u16 zero_22[3];
    u16 zero_28, glyph_width;               /* 0x28 */
    u32 glyph_height, pitch;                /* 0x2c */
    u32 scale;
    u32 layer;                              /* 0x38: a smaller one lies in front */
    u8 ink[4], edge[4], outline[4];         /* 0x3c: three colours, [0] = percent, the rest is filled in by part_colours */
    u32 zero_48[3];
};
_Static_assert(sizeof(struct part) == 0x54 && __builtin_offsetof(struct part, glyph_width) == 0x2A && __builtin_offsetof(struct part, ink) == 0x3C, "stock's part record");
enum { ICON = 0x0B, MESSAGE = 0x0D, STRING = 0x11 };        /* STRING: 8-bit text, all letters equally wide. MESSAGE: 16-bit text, the normal font */
enum { RED = 0x27, YELLOW = 0x32, WHITE = 0x14, BLACK = 0x26, KEEP = 0x4F };       /* stock's colour table */
#define ID_FILL  0xFF000000u                /* a filled rectangle */
#define ID_TIMER 0xFF000746u                /* the interval timer's icon, 60 x 60: its place, our picture */
#define ID_BACK  0xFF000113u
#define MSG_EXIT 0x663u                     /* "EXIT" in the camera's language. Our own lines are drawn as this message (one line, no place of its own) with another text */

/* Sizes, layers and percentages are stock's own on this screen (the two lines: on the GFX100S's). The places are the GFX100S's + 40: its layout is 640 wide,
 * this one 720 (rear screen and viewfinder), and stock's scale and exposure bar below are moved by the same 40 */
static struct part icon    = {.id = ID_TIMER, .kind = ICON, .x = 90, .y = 100, .width = 60, .height = 60, .layer = 0x0B, .ink = {100}, .outline = {80}};
static struct part seconds = {.kind = STRING, .x = 160, .y = 110, .box_width = 200, .box_height = 40, .glyph_width = 40, .glyph_height = 40, .pitch = 40, .layer = 0x0B, .ink = {100}, .outline = {80}};
static struct part plate   = {.id = ID_FILL, .kind = ICON, .x = 530, .y = 115, .width = 100, .height = 30, .layer = 0x0D, .ink = {60}};     /* stock: 30 */
static struct part counter = {.kind = STRING, .x = 530, .y = 115, .box_width = 100, .box_height = 30, .align_x = 2, .glyph_width = 24, .glyph_height = 24, .pitch = 34, .layer = 0x0B, .ink = {100}};
static struct part line_1  = {.id = MSG_EXIT, .kind = MESSAGE, .group_x = 120, .y = 266, .box_width = 480, .glyph_width = 28, .glyph_height = 28, .pitch = 32, .layer = 4, .ink = {100}, .outline = {100}};
static struct part line_2  = {.id = MSG_EXIT, .kind = MESSAGE, .group_x = 120, .y = 298, .box_width = 480, .glyph_width = 28, .glyph_height = 28, .pitch = 32, .layer = 4, .ink = {100}, .outline = {100}};
static struct part text_plate = {.id = ID_FILL, .kind = ICON, .layer = 9, .ink = {60}};      /* behind line_1 and line_2, dark as the strip; place and size: draw_lines */
static struct part strip   = {.id = ID_FILL, .kind = ICON, .x = 182, .y = 360, .width = 176, .height = 30, .layer = 9, .ink = {60}};
static struct part back    = {.id = ID_BACK, .kind = ICON, .x = 182, .y = 360, .width = 30, .height = 30, .layer = 8, .ink = {100}};
static struct part adv_icon = {.id = ID_TIMER, .kind = ICON, .x = 0, .y = 0, .width = 36, .height = 36, .layer = 0x0B, .ink = {100}, .outline = {80}};    /* size of stock's drive mode icons */
static struct part exit_   = {.id = MSG_EXIT, .kind = MESSAGE, .group_x = 213, .y = 360, .box_width = 140, .box_height = 30, .align_y = 1, .glyph_width = 24, .glyph_height = 24, .pitch = 24, .layer = 8, .ink = {100}};

#define PART_COLOURS ((struct part *(*)(struct part *, u32, u32, u32, u32, u32, u32))uilib_part_colours)
#define PART_DRAW    ((void (*)(struct part *))uilib_part_draw)
#define TEXT_WIDTH   ((u32 (*)(u32, const void *, u32, u32, u32, u16 *))uilib_text_width)       /* id, text (0: that of the id), 2 = 16-bit, height, width, result */
#define STOCK_DRAW   ((void (*)(void))interval_timer_screen_draw)

static u32 our_id;                          /* the icon or message whose data is ours at the moment, 0 = none. Display task only */
static const void *our_data;

static void our_art(const struct FM_StockArtAsked *asked) {
    if (our_id != 0 && asked->id == our_id)
        *asked->art = our_data;
}
FM_ON(FM_StockArtAsked, our_art);

static void our_text(const struct FM_StockTextAsked *asked) {
    if (our_id != 0 && asked->id == our_id)
        *asked->text = our_data;
}
FM_ON(FM_StockTextAsked, our_text);

CODE static void draw(struct part *p, u32 ink, u32 edge, u32 outline) {
    PART_DRAW(PART_COLOURS(p, ink, edge, outline, KEEP, KEEP, KEEP));
}

/* the same with our data in the place of stock's. The data must stay where it is: stock keeps the pointer until the display has been drawn */
CODE static void draw_our(struct part *p, const void *data, u32 ink, u32 edge, u32 outline) {
    our_data = data;
    our_id = p->id;
    draw(p, ink, edge, outline);
    our_id = 0;
}

/* A message in the middle of its box, which begins at group_x; data = 0: stock's own text. Returns its width on the screen. Not with stock's align_x: with it
 * stock keeps the place it has worked out, does not find the text again at the next drawing and renders the whole screen anew each time (0.45 s instead of
 * 0.09 s in the emulator; its own timer screen has this too). */
CODE static u32 draw_middle(struct part *p, const void *data, u32 ink, u32 edge, u32 outline) {
    u16 width = 0;
    our_data = data;
    our_id = data ? p->id : 0;
    TEXT_WIDTH(p->id, 0, 2, p->glyph_height, p->glyph_width, &width);
    if (width > p->box_width)
        width = (u16)p->box_width;          /* too long: stock makes it narrower */
    p->x = (short)((p->box_width - width) / 2);
    draw(p, ink, edge, outline);
    our_id = 0;
    return width;
}

/* Our two lines (text_2 = 0: only the first) and the plate behind them, as wide as the longer line. The GFX100S has no plate, but over a bright, detailed picture
 * the white letters alone could not be read on the camera. The letters fill 6..28 of a line's height: 8 is left above and below them, and 26 to the strip */
#define PLATE_LEFT  12
#define PLATE_ABOVE 2
#define PLATE_BELOW 36                      /* from the top of the last line */
CODE static void draw_lines(const u16 *text_1, const u16 *text_2) {
    u32 width = draw_middle(&line_1, text_1, WHITE, KEEP, BLACK), width_2 = text_2 ? draw_middle(&line_2, text_2, WHITE, KEEP, BLACK) : 0;
    if (width < width_2)
        width = width_2;
    text_plate.x = (short)(line_1.group_x + (line_1.box_width - (int)width) / 2 - PLATE_LEFT);
    text_plate.y = (short)(line_1.y - PLATE_ABOVE);
    text_plate.width = (u16)(width + 2 * PLATE_LEFT);
    text_plate.height = (u16)((text_2 ? line_2.y : line_1.y) + PLATE_BELOW - text_plate.y);
    draw(&text_plate, BLACK, BLACK, KEEP);
}

/* 0..255 without leading zeros; returns the end */
CODE static char *number(char *out, u32 n) {
    u32 digit, started = 0;
    for (digit = 100; digit != 0; digit = digit == 100 ? 10 : digit == 10 ? 1 : 0)
        if (n >= digit || started || digit == 1) {
            *out++ = (char)('0' + n / digit % 10);
            started = 1;
        }
    return out;
}

/* the warnings stock puts on this screen (battery empty, battery low, temperature): the same calls as in its own draw function (0x03a4405c) */
CODE static void draw_warnings(void) {
    u32 battery = ((u32 (*)(void))screen_battery_state)(), low = ((u32 (*)(void))screen_battery_low)(), hot = ((u32 (*)(void))screen_hot_state)(), warm = ((u32 (*)(void))screen_warm_state)();
    if (battery == 0 && R8(screen_battery_warning) == 1)
        draw((struct part *)screen_part_battery_empty, RED, BLACK, BLACK);
    if (low == 1)
        draw((struct part *)screen_part_battery_low, RED, BLACK, BLACK);
    if (hot == 2 || hot == 3)
        draw((struct part *)screen_part_hot, RED, BLACK, BLACK);
    else if (hot == 1)
        draw((struct part *)screen_part_warm, YELLOW, BLACK, BLACK);
    else if (warm == 1)
        draw((struct part *)screen_part_warm_2, YELLOW, BLACK, BLACK);
}

/* where stock's line with mode, shutter speed, aperture and ISO begins: in the live view with two pictures (MF assist, DUAL) stock draws it 4 lines lower (0x03C9B518) */
static u32 row_y;                           /* display task only */
#define TWO_PICTURES ((u32 (*)(void))screen_two_pictures)

/* The position of the focus, below the counter: the numbers in the counter's own letters, so that both stand in one column, "FOC." close to their left. The plates of both are only as
 * wide as what stands on them now */
static struct part place       = {.kind = STRING, .x = 530, .y = 150, .box_width = 100, .box_height = 30, .align_x = 2, .glyph_width = 24, .glyph_height = 24, .pitch = 34, .layer = 0x0B, .ink = {100}};
static struct part place_label = {.id = MSG_EXIT, .kind = MESSAGE, .y = 153, .box_width = 80, .box_height = 30, .align_y = 1, .glyph_width = 24, .glyph_height = 24, .pitch = 24, .layer = 0x0B, .ink = {100}};
static struct part place_plate = {.id = ID_FILL, .kind = ICON, .y = 150, .height = 30, .layer = 0x0D, .ink = {60}};
#define NUMBERS_RIGHT 630                   /* where the numbers of both end */
#define LETTER       14                     /* width of one of their letters */
#define LABEL_GAP    6                      /* between the label and the numbers; both have some space of their own */
#define PLATE_MARGIN 5

/* a plate from `left` to the end of the numbers */
CODE static void draw_plate(struct part *p, int left) {
    p->x = (short)(left - PLATE_MARGIN);
    p->width = (u16)(NUMBERS_RIGHT + PLATE_MARGIN - p->x);
    draw(p, BLACK, BLACK, KEEP);
}

/* Stock keeps the pictures of its texts and knows them by the ADDRESS of the text (0x03d29540): other letters at the same address leave the old picture on the screen. So every text
 * that changes gets a place of its own, one after the other; long before one comes round again its picture is gone */
#define TEXTS  40u
#define LENGTH 32u
CODE static const u16 *new_text(const u16 *text) {
    static u16 texts[TEXTS][LENGTH];
    static u32 newest;
    u32 i, k;
    for (k = 0; k < TEXTS; k++) {           /* the same text again: the same place, or it would be drawn anew every time */
        for (i = 0; i < LENGTH && texts[k][i] == text[i] && text[i] != 0; i++)
            ;
        if (i < LENGTH && texts[k][i] == text[i] && i != 0)
            return texts[k];
    }
    newest = (newest + 1) % TEXTS;
    for (i = 0; i < LENGTH - 1 && text[i] != 0; i++)
        texts[newest][i] = text[i];
    texts[newest][i] = 0;
    return texts[newest];
}

/* number() goes to 999 */
CODE static char *long_number(char *out, u32 n) {
    static const u32 steps[] = {100000, 10000, 1000, 100, 10, 1};
    u32 i, started = 0;
    char digit;
    for (i = 0; i < 6; i++) {
        for (digit = '0'; n >= steps[i] && digit < '9'; digit++)
            n -= steps[i];
        if (digit != '0' || started || i == 5) {
            *out++ = digit;
            started = 1;
        }
    }
    return out;
}

/* `before`, the number, `after` */
CODE static const u16 *number_line(const u16 *before, u32 n, char slash, u32 of, const u16 *after) {
    u16 text[LENGTH];
    char digits[16], *end = long_number(digits, n);
    u32 i = 0, k;
    if (slash) {
        *end++ = slash;
        end = long_number(end, of);
    }
    *end = 0;
    for (k = 0; before[k] != 0 && i < LENGTH - 1; k++)
        text[i++] = before[k];
    for (k = 0; digits[k] != 0 && i < LENGTH - 1; k++)
        text[i++] = (u8)digits[k];
    for (k = 0; after[k] != 0 && i < LENGTH - 1; k++)
        text[i++] = after[k];
    text[i] = 0;
    return new_text(text);
}

#define METRES 10000u                       /* mm; from here on a distance is shown in metres */
CODE static const u16 *way_line(const u16 *before, u32 mm) {
    return mm >= METRES ? number_line(before, (mm + 500) / 1000, 0, 0, u" m") : number_line(before, mm, 0, 0, u" mm");
}

/* `out` has LENGTH places; returns the end */
CODE static u32 add(u16 *out, u32 at, const u16 *text) {
    while (at < LENGTH - 1 && *text != 0)
        out[at++] = *text++;
    out[at] = 0;
    return at;
}

CODE static u32 add_number(u16 *out, u32 at, u32 n) {
    char digits[8], *end = long_number(digits, n), *d;
    for (d = digits; d != end && at < LENGTH - 1; d++)
        out[at++] = (u8)*d;
    out[at] = 0;
    return at;
}

/* a distance in um */
CODE static u32 add_distance(u16 *out, u32 at, const u16 *before, u32 um) {
    at = add(out, at, before);
    if (um == 0)
        return add(out, at, u"INFINITY");
    if (um >= METRES * 1000)
        return add(out, add_number(out, at, (um + 500000) / 1000000), u" m");
    return add(out, add_number(out, at, (um + 500) / 1000), u" mm");
}

/* "41 POSITIONS, 30 AT MOST" */
CODE static const u16 *too_many(u32 needed) {
    u16 text[LENGTH];
    add(text, add_number(text, 0, needed), u" POSITIONS, 30 AT MOST");
    return new_text(text);
}

/* which button sets the points: the first that carries PIXEL SHIFT */
CODE static const u16 *which_button(void) {
    static const u16 *const names[] = {u"Fn1", u"Fn2", u"Fn3", u"Fn4", u"Fn5", u"Fn6", u"AE-L", u"AF-ON", u"R-DIAL", u"Q"};
    u32 buttons = ps_buttons(), i;
    u16 text[LENGTH];
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (buttons >> i & 1) {
            add(text, add(text, add(text, 0, u"WITH THE "), names[i]), u" BUTTON");
            return new_text(text);
        }
    return u"NO BUTTON HAS THE STRIP";
}

CODE static const u16 *reason(u32 code);
CODE static void draw_mark(void) {
    u32 value[4], word = ps_near_far_text(value), error = word & 0xFFu, both = (word >> 8 & 3) == 2;
    u16 text[LENGTH];
    const u16 *line, *second = 0;
    if (error != 0 && error != 44 && error != 45 && error != 54) {        /* these three are about the way between two points */
        draw_lines(u"POINT NOT SET", reason(error));
        return;
    }
    if (!both)
        add_distance(text, 0, u"NEAR ", value[0]);
    else if (word >> 10 & 1)                /* the second point is the nearer one: both again, in the right order */
        add_distance(text, add_distance(text, 0, u"NEAR ", value[0]), u", FAR ", value[1]);
    else
        add_distance(text, 0, u"FAR ", value[1]);
    line = new_text(text);
    if (error == 54)
        second = too_many(value[2]);
    else if (error != 0)
        second = u"STEP TOO SMALL";
    else if (both) {
        add(text, add_number(text, add(text, add_number(text, 0, value[2]), u" POSITIONS, "), value[3]), u" PHOTOS");
        second = new_text(text);
    }
    draw_lines(line, second);
}

CODE static void draw_place(void) {
    static const u16 label[] = u"FOC.";
    static char text[8];
    u32 word = ps_stack_word();
    u16 width = 0;
    char *end;
    if (word == 0)
        return;
    end = number(text, word & 0xFFu);
    *end++ = '/';
    end = number(end, word >> 8 & 0xFFu);
    *end = 0;
    place.text = text;
    draw(&place, WHITE, BLACK, KEEP);
    our_data = label;
    our_id = place_label.id;
    TEXT_WIDTH(place_label.id, 0, 2, place_label.glyph_height, place_label.glyph_width, &width);
    our_id = 0;
    place_label.x = (short)(NUMBERS_RIGHT - (int)(end - text) * LETTER - LABEL_GAP - (int)width);
    draw_our(&place_label, label, WHITE, BLACK, KEEP);
    draw_plate(&place_plate, place_label.x);
}

CODE static void draw_exposure(void) {
    if (((u32 (*)(void))screen_has_exposure_scale)() & 0xFFu)
        ((void (*)(u32, u32, u32))exposure_scale_draw)(0, 0, 0);
    ((void (*)(u32, u32, u32))exposure_row_draw)(0, row_y, 0);            /* mode, shutter, aperture, ISO, distance scale, battery */
    ((void (*)(u32, u32, u32))exposure_bar_draw)(110, 0, 0);
}

/* Stock's distance scale and MF sign, both in the row of the strip's words: not drawn while hide_focus is set. Only ps_draw_screen sets it, around draw_exposure */
static u32 hide_focus;                      /* display task only */

CODE int ps_scale_hook(u32 *args) {
    (void)args;
    return (int)hide_focus;
}

/* The function draws the sign of the focus mode: MF, AF-S or AF-C. Gone is only MF, by the function's own two questions; the AF signs are clear of the words */
CODE int ps_focus_sign_hook(u32 *args) {
    (void)args;
    return hide_focus && ((((u32 (*)(void))screen_focus_is_manual)() & 0xFFu) == 1 || (((u32 (*)(void))screen_focus_is_manual_2)() & 0xFFu) == 1);
}

/* The strip: the title on a light plate, the bar with the SHIFT cell at its left end and the five values, the chosen one black on white, and the same in words below. The GFX100S's
 * layout: the words end just above stock's line with mode, shutter speed, aperture and ISO (its top is at 436) */
#define BAR_Y      344
#define BAR_HEIGHT 42
#define CELL_LEFT  170
#define CELL_WIDTH 84
static struct part bar          = {.id = ID_FILL, .kind = ICON, .x = 60, .y = BAR_Y, .width = 660, .height = BAR_HEIGHT, .layer = 9, .ink = {70}};
static struct part bar_end      = {.id = ID_FILL, .kind = ICON, .x = 0, .y = BAR_Y, .width = 60, .height = BAR_HEIGHT, .layer = 9, .ink = {100}};
static struct part bar_icon     = {.id = ID_TIMER, .kind = ICON, .x = 11, .y = BAR_Y + 2, .width = 38, .height = 38, .layer = 4, .ink = {100}};
static struct part chosen       = {.id = ID_FILL, .kind = ICON, .y = BAR_Y, .width = CELL_WIDTH, .height = BAR_HEIGHT, .layer = 8, .ink = {100}};
static struct part value        = {.id = MSG_EXIT, .kind = MESSAGE, .y = BAR_Y + 4, .box_width = CELL_WIDTH - 4, .glyph_width = 28, .glyph_height = 28, .pitch = 32, .layer = 4, .ink = {100}};
static struct part strip_text   = {.id = MSG_EXIT, .kind = MESSAGE, .group_x = 120, .box_width = 480, .glyph_width = 28, .glyph_height = 28, .pitch = 32, .layer = 4, .ink = {100}};
static struct part strip_plate  = {.id = ID_FILL, .kind = ICON, .layer = 9, .height = 38, .ink = {80}};

CODE static void draw_plated(const u16 *text, short y) {
    u32 width;
    strip_text.y = y;
    width = draw_middle(&strip_text, text, BLACK, KEEP, KEEP);
    strip_plate.x = (short)(strip_text.group_x + (strip_text.box_width - (int)width) / 2 - PLATE_LEFT);
    strip_plate.y = (short)(y - PLATE_ABOVE);
    strip_plate.width = (u16)(width + 2 * PLATE_LEFT);
    draw(&strip_plate, WHITE, WHITE, KEEP);
}

CODE static void draw_strip(u32 place) {
    static const u16 *const names[] = {u"SHORT", u"1s", u"2s", u"5s", u"15s"};
    static const u16 *const words[] = {u"SHORTEST INTERVAL", u"1 SEC INTERVAL", u"2 SEC INTERVAL", u"5 SEC INTERVAL", u"15 SEC INTERVAL"};
    u32 i;
    draw_plated(u"PIXEL SHIFT MULTI SHOT", BAR_Y - 40);
    draw(&bar, BLACK, BLACK, KEEP);
    draw(&bar_end, WHITE, WHITE, KEEP);
    draw_our(&bar_icon, shift_icon, BLACK, KEEP, KEEP);
    for (i = 0; i < 5; i++) {
        value.group_x = (short)(CELL_LEFT + CELL_WIDTH * i + 2);
        draw_middle(&value, names[i], i == place ? BLACK : WHITE, KEEP, KEEP);
    }
    if (place < 5) {
        chosen.x = (short)(CELL_LEFT + CELL_WIDTH * place);
        draw(&chosen, WHITE, WHITE, KEEP);
        draw_plated(words[place], BAR_Y + BAR_HEIGHT + 6);
    }
}


/* The second line below STOPPED: why, for enum ps_error. In words what can end a set started with the shutter button; the codes that only a
 * mistake in this library can give are "ERROR nn". 0 = no second line (the user stopped the set). */
CODE static const u16 *reason(u32 code) {
    static u16 error[12] = u"ERROR ";
    char digits[4] = {0};
    u32 i;
    switch (code) {
    case 20: return 0;                                              /* STOPPED */
    case 1:  return u"POWER OFF";
    case 2:  return u"PLAYBACK OPENED";
    case 3:  return u"MOVIE MODE";
    case 4:  return u"NOT IN SHOOTING MODE";                        /* NOT_REC */
    case 5:  return u"SET P, A, S OR M MODE";                       /* RECORD_MODE */
    case 6:  return u"CONTINUOUS SHOOTING ON";                      /* CONTINUOUS */
    case 7:  return u"SELF-TIMER ON";                               /* SELF_TIMER */
    case 8:  return u"SET ELECTRONIC SHUTTER";                      /* SHUTTER_TYPE */
    case 9:  return u"IS MODE OFF";                                 /* IS_OFF */
    case 10: return u"SHUTTER SPEED B OR T";                        /* BULB */
    case 12: return u"MENU OR OTHER SCREEN";                        /* SCREEN */
    case 13: return u"SHUTTER BLOCKED";                             /* MASKED */
    case 14: case 26: return u"CAMERA BUSY";                        /* BUSY, NO_ROOM: not ready for the next photo within 15 s */
    case 15: return u"SHUTTER BUTTON HELD";                         /* KEY_HELD */
    case 16: return u"IS MODE CHANGED";                             /* IS_CHANGED */
    case 17: return u"BATTERY LOW";                                 /* BATTERY */
    case 18: return u"MEMORY CARD FULL";                            /* CARD_FULL: fewer photos fit than the set has, + 2 */
    case 28: return u"COMPUTER NOT READY";                          /* PC_ROOM: no room for another photo for the computer within 30 s */
    case 55: return u"ON THE COMPUTER";                             /* PC_VIEW, with first_line */
    case 29: return u"COMPUTER DISCONNECTED";                       /* PC_GONE */
    case 42: return u"SET FOCUS TO MANUAL";                         /* STACK_FOCUS_MODE */
    case 43: return u"LENS CANNOT FOCUS STACK";                     /* STACK_LENS */
    case 44: return u"THE LENS RANGE";                              /* STACK_RANGE, with first_line */
    case 45: return u"FOR THIS DISTANCE";                           /* STACK_STEP, with first_line */
    case 46: return u"FOCUS MOVED BACK";                            /* FOCUS_BACK */
    case 47: return u"FOCUS DID NOT MOVE";                          /* FOCUS_MOVE */
    case FOCUS_DEAD: return u"SWITCH THE CAMERA OFF";               /* with first_line */
    case 53: return which_button();                                 /* POINTS, with first_line */
    case 56: return u"CHOOSE IT IN THE MENU";                       /* NO_STACK, with first_line */
    case 54: return too_many(ps_near_far_needed());                 /* TOO_MANY */
    case 21: return u"DIAL TURNED";                                 /* DIAL */
    case 22: return u"PHOTO NOT TAKEN";                             /* NOT_ACCEPTED */
    case 23: return u"EXPOSURE TOO LONG";                           /* NOT_OVER: more than 10 s */
    case 24: case 27: return u"PHOTO NOT STORED";                   /* NOT_STORED, NOT_ALL_STORED */
    case 11: case 30: case 31: case 33: case 34: return u"STABILIZER ERROR";
    }
    number(digits, code);
    for (i = 0; i < 4; i++)
        error[6 + i] = (u8)digits[i];                               /* the 0 at the end too */
    return error;
}

/* the first of a text that needs both lines, else 0 */
CODE static const u16 *first_line(u32 code) {
    if (code == 53)
        return ps_near_far_marks() == 0 ? u"SET NEAR AND FAR POINT" : u"SET THE FAR POINT";
    if (code == 55)
        return u"CLOSE THE LIVE VIEW";
    if (code == 56)
        return u"FOCUS STACK IS OFF";
    return code == 44 ? u"STACK GOES BEYOND" : code == 45 ? u"STEP TOO SMALL" : code == FOCUS_DEAD ? u"FOCUS ERROR" : 0;
}

/* the draw function of screen 0x117, in the display task */
CODE void ps_draw_screen(void) {
    u32 from, to;
    static const u16 now_shooting[] = u"NOW SHOOTING", do_not_move[] = u"DO NOT MOVE THE CAMERA", stopped[] = u"STOPPED";
    static char number_text[12], seconds_text[8];
    u32 word = present(), kind;
    char *end;
    if (KIND(word) == EMPTY || (dismissed && !IS_OVER(KIND(word))))
        word = sent;                        /* our screen is just being taken away */
    kind = KIND(word);
    if (kind == EMPTY) {
        STOCK_DRAW();
        return;
    }
    draw_warnings();
    if (kind == STRIP) {
        hide_focus = 1;
        row_y = TWO_PICTURES() & 0xFFu ? 4 : 0;
        draw_exposure();
        row_y = 0;
        hide_focus = 0;
        draw_strip(TAKEN(word));
        ((void (*)(u32))uilib_screen_end)(0);
        ((void (*)(u32))uilib_screen_end_2)(0);
        return;
    }
    if (kind == MARK) {
        draw_exposure();
        draw_mark();
        ((void (*)(u32))uilib_screen_end)(0);
        ((void (*)(u32))uilib_screen_end_2)(0);
        return;
    }
    draw_our(&icon, shift_icon, YELLOW, BLACK, BLACK);
    end = number(number_text, TAKEN(word));
    *end++ = '/';
    end = number(end, TOTAL(word));
    *end = 0;
    counter.text = number_text;
    draw(&counter, WHITE, BLACK, KEEP);
    draw_plate(&plate, NUMBERS_RIGHT - (int)(end - number_text) * LETTER);
    draw_place();
    if (kind == SHOOTING && LAST(word) != 0) {
        end = number(seconds_text, LAST(word));
        *end++ = 's';
        *end = 0;
        seconds.text = seconds_text;
        draw(&seconds, YELLOW, BLACK, BLACK);
    }
    draw_exposure();
    if (kind == SHOOTING && TAKEN(word) == 0 && (ps_stack_word() & 0xFFu) == 1 && ps_stack_range(&from, &to) && (from == 0 || to == 0))
        draw_lines(from ? way_line(u"FOCUS FROM ", from) : u"FOCUS FROM INFINITY", u"TO INFINITY");
    else
    if (kind == SHOOTING && TAKEN(word) == 0 && (ps_stack_word() & 0xFFu) == 1 && ps_stack_range(&from, &to))
        draw_lines(way_line(u"FOCUS FROM ", from), way_line(u"TO ", to));    /* until the first photo is taken: how far the stack goes */
    else
    if (kind == SHOOTING || kind == STORING)
        draw_lines(now_shooting, do_not_move);
    else if (IS_MOVING(kind))
        draw_lines(u"MOVING FOCUS", do_not_move);
    else if (first_line(LAST(word)))
        draw_lines(first_line(LAST(word)), reason(LAST(word)));
    else
        draw_lines(stopped, reason(LAST(word)));
    if (CAN_EXIT(kind)) {
        draw(&strip, BLACK, BLACK, KEEP);
        draw_middle(&exit_, 0, WHITE, BLACK, KEEP);
        draw(&back, WHITE, BLACK, KEEP);
    }
    ((void (*)(u32))uilib_screen_end)(0);        /* the end of every draw function of stock's */
    ((void (*)(u32))uilib_screen_end_2)(0);
}

/* stock's drive mode icon of the live view: none on ADV. (stock thinks S). r0, r1 = its place; stock's own two conditions for showing one */
CODE int ps_drive_icon_hook(u32 *args) {
    if (ps_on_adv() && RECORD_MODE != 0x2Du && ((u32 (*)(void))screen_drive_icon_hidden)() == 0 && (((u32 (*)(u32))screen_item_shown)(0x15) & 0xFFu) == 1) {
        adv_icon.group_x = (short)args[0];
        adv_icon.group_y = (short)args[1];
        draw_our(&adv_icon, shift_icon, WHITE, KEEP, BLACK);
    }
    return 0;
}

/* May the computer's live view begin? No argument; 0 = no, and the program gets "busy" */
CODE int ps_view_hook(u32 *args) {
    if (!ps_pc_view_waits())
        return 0;
    args[0] = 0;
    return 1;
}

/* ---------------------------------------------------------------- the hooks. A handler returns 0: stock goes on with args[0..3]; 1: the caller gets args[0] */
FM_ARM32_LONG_ENTRY_ARGS(display_event_send, ps_event_hook);
FM_ARM32_LONG_ENTRY_ARGS(display_event_flush, ps_flush_hook);
FM_ARM32_LONG_ENTRY_ARGS(ui_post_message, ps_post_hook);
FM_ARM32_LONG_ENTRY_ARGS(tether_view_allowed, ps_view_hook);
FM_ARM32_LONG_ENTRY_ARGS(drive_mode_icon_draw, ps_drive_icon_hook);
FM_ARM32_LONG_ENTRY_ARGS(distance_scale_draw, ps_scale_hook);
FM_ARM32_LONG_ENTRY_ARGS(focus_mode_sign_draw, ps_focus_sign_hook);
FM_HOOK_PTR(interval_timer_screen_draw_pointer, ps_draw_screen, interval_timer_screen_draw, FM_PHASE_OVERLAYS);
