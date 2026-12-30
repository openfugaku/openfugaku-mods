#include "x70mod.h"
#include "movie_preview_xp5_target.generated.h"

/* display_frame_commit + movie_preview_lcd_selector loads an LCDC context's
 * picture, ldr w1, [x19, #0x400], before writing it to the LCDC. x19 is the
 * register image of the context; the rear LCD's (context 1) is
 * lcdc_context1 + 0x950. Only that context's load goes to the attached
 * picture function. The UI task's tick sits at a call that differs between
 * bodies: message-step/ (X-E5) and receive-wrapper/ (GFX100RF). */
.equ LCD_SELECTOR, MOVIE_PREVIEW_XP5_MOVIE_PREVIEW_LCD_SELECTOR
.equ LCD_SLOT, 0x400
.equ CONTEXT_IMAGE_OFFSET, 0x950
.equ LDR_W_UIMM, (2 << 30) | (0x39 << 24) | (1 << 22)
.equ STOCK_LCD_LOAD, LDR_W_UIMM | ((LCD_SLOT / 4) << 10) | (19 << 5) | 1

.text
.balign 4
.global FM_MoviePreviewXp5_lcdHook
.type FM_MoviePreviewXp5_lcdHook, %function
FM_MoviePreviewXp5_lcdHook:
    /* w1 is replaced by the displaced load on either route. */
    adrp x1, lcdc_context1 + CONTEXT_IMAGE_OFFSET
    add x1, x1, :lo12:lcdc_context1 + CONTEXT_IMAGE_OFFSET
    eor x1, x1, x19
    cbnz x1, .Lstock_lcd
    /* Mid-function hook: save everything C may clobber and keep w1's result. */
    stp x0, x30, [sp, #-160]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    mrs x2, nzcv
    str x2, [sp, #144]
    ldr w0, [x19, #LCD_SLOT]
    adrp x16, FM_MoviePreview_picture
    add x16, x16, :lo12:FM_MoviePreview_picture
    ldar x16, [x16]
    cbz x16, 1f
    blr x16
1:
    mov w1, w0
    ldr x2, [sp, #144]
    msr nzcv, x2
    ldp x16, x17, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x30, [sp], #160
    b display_frame_commit + LCD_SELECTOR + 4
.Lstock_lcd:
    ldr w1, [x19, #LCD_SLOT]
    b display_frame_commit + LCD_SELECTOR + 4
.size FM_MoviePreviewXp5_lcdHook, . - FM_MoviePreviewXp5_lcdHook

fm_hook_insn display_frame_commit+LCD_SELECTOR, FM_MoviePreviewXp5_lcdHook, STOCK_LCD_LOAD
