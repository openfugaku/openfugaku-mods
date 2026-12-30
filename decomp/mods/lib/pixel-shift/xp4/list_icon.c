/* Our icons in the list where the function of a button is chosen. Stock's icons there are letters of its font, at the front of the text. Our titles begin with one of these letters
 * (U+F2A6, as wide as the others); when stock has drawn such a title, our dots take the place of the letter.
 *
 * Stock draws every label into a picture of its own when its text or colour changes, and then puts that picture on the screen: so our icon goes with the row and has its colour.
 * Display task. Writes only the 36 x 28 dots, inside the picture stock has just drawn.
 *
 * The hook is inside stock's routine, after its letters: the entry belongs to lib/focal-host/xp4/font-marks, which marks stock's font engine as in use from there to the way
 * out. So the marks cover our dots too: the size of the picture and its colours are the engine's own, and Focal's letters would change them. */
#include "parts.h"
#include "list_icons.generated.h"

extern char uilib_label_drawn[], uilib_label_line_width[], uilib_label_shades[];

#define LINE_WIDTH R32(uilib_label_line_width)              /* dots from one line of the picture to the next */
#define SHADES     ((const volatile u32 *)uilib_label_shades)       /* the 16 colours stock has just drawn it with: 0 the background .. 15 the letters */
#define LEFT   2u
#define TOP    2u
#define WIDTH  36u
#define HEIGHT 28u
_Static_assert(sizeof(set_dots) == WIDTH * HEIGHT / 2 && sizeof(stack_dots) == sizeof(set_dots) && sizeof(strip_dots) == sizeof(set_dots), "the size of the icons");

CODE static const u8 *icon_of(const u16 *text) {
    static const struct { const u16 *title; const u32 *dots; } ours[] = {
        {u"\uF2A6PIXEL SHIFT", set_dots}, {u"\uF2A6FOCUS STACK", stack_dots}, {u"\uF2A6PIXEL SHIFT STRIP", strip_dots}};
    u32 i, k;
    if (text == 0 || text[0] != 0xF2A6)
        return 0;
    for (i = 0; i < sizeof(ours) / sizeof(ours[0]); i++) {
        for (k = 0; ours[i].title[k] != 0 && ours[i].title[k] == text[k]; k++)
            ;
        if (ours[i].title[k] == text[k])
            return (const u8 *)ours[i].dots;
    }
    return 0;
}

/* result: below 0 stock could not draw it. to: {size in bytes, picture, left, top} */
CODE void ps_label_drawn(const u16 *text, const u32 *to, int result) {
    const u8 *dots = result < 0 ? 0 : icon_of(text);
    u32 x, y, line, left, top;
    volatile u32 *out;
    if (dots == 0)
        return;
    line = LINE_WIDTH;
    left = to[2] + LEFT;
    top = to[3] + TOP;
    if (to[1] != 0 && line <= 2048 && left <= 64 && top <= 64 && left + WIDTH <= line && (top + HEIGHT) * line * 4 <= to[0])
        for (y = 0; y < HEIGHT; y++) {
            out = (volatile u32 *)to[1] + (top + y) * line + left;
            for (x = 0; x < WIDTH; x++)
                out[x] = SHADES[dots[(y * WIDTH + x) / 2] >> (x & 1) * 4 & 15];
        }
}

/* In the place of `cmp r0, #0` and `movge r0, #1`, which the thunk repeats: r0 the result, r4 the text, r5 where to. Stock's next instruction needs the flags. */
FM_ARM32_THUNK __attribute__((used)) static void label_drawn_thunk(void) {
    __asm__ volatile(
        "push {r0, r1, r4, lr}\n"
        "mov r2, r0\n"
        "mov r1, r5\n"
        "mov r0, r4\n"
        FM_ARM32_ALIGN_SP_
        "bl ps_label_drawn\n"
        FM_ARM32_RESTORE_SP_
        "pop {r0, r1, r4, lr}\n"
        "cmp r0, #0\n"
        "movge r0, #1\n"
        FM_RESUME_AT(uilib_label_drawn, 8));
}
FM_HOOK_LONG_BRANCH((u32)uilib_label_drawn, label_drawn_thunk, 0xE3500000, 0xA3A00001);
