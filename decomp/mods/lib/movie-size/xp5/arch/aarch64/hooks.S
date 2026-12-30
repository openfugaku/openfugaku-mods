// X-Processor 5 3:2 movie sizes: 3.1K, 3K and FHD (NOTES.md). sizes.c builds the
// rows; here are the settings, size getters and availability.
#include "fm_hook.h"
#include "../../ids.h"

        .arch armv8-a

#define REC_W           3072
#define REC_H           2048
#define W2K             2016            // FHD 3:2
#define H2K             1344
#define W31K            3120            // 3.1K 3:2
#define H31K            2080

#define SIZE_FHD        7               // eaPixel(Movie) of the FHD slot
#define ASPECT_32       1
#define SID_MOVIE_PIXEL 0x716           // raw movie pixel setting, 6.2K = 0xd
#define UI_MOVIE_PIXEL_6K 0xb           // movie pixel id the getters see
#define SLOT_62K        6
#define SID_MOVIE_MODE  0x716
#define RAW_MODE_SLOT3  3               // raw 0x716 of the FHD 17:9 UI slot

        .macro ADDR reg, sym
        adrp    \reg, \sym
        add     \reg, \reg, :lo12:\sym
        .endm

        .macro LA reg, val
        movz    \reg, #((\val) & 0xffff)
        movk    \reg, #(((\val) >> 16) & 0xffff), lsl #16
        .endm

        // branch to \out unless eaPixel(Movie) == 7 && eAspect == 1 (clobbers x16, w17, flags)
        .macro GATE out
        ADDR    x16, xm5_ea_movie_pixel
        ldr     w17, [x16]
        cmp     w17, #SIZE_FHD
        b.ne    \out
        ldr     w17, [x16, #8]
        cmp     w17, #ASPECT_32
        b.ne    \out
        .endm

        // w17 = the active bank's 3K/FHD 3:2 selector byte (setting 0x9ea): 1 = 3K, else FHD 3:2.
        // Lock-free: xm5_movie_mode_enum picks the bank byte from FM_MovieSizeXp5_selectors. Clobbers x16, w17, flags.
        .macro LOAD_SEL
        ADDR    x16, xm5_movie_mode_enum
        ldr     w17, [x16]
        cmp     w17, #15
        csel    w17, wzr, w17, hi
        ADDR    x16, FM_MovieSizeXp5_selectors
        ldr     x16, [x16, x17, lsl #3]
        ldrb    w17, [x16]
        .endm

// =====================================================================================
// "3K 3:2" (ui 9) and "FHD 3:2" (ui 3, the FHD 17:9 slot). Both store the stock pair MOVIE
// MODE raw 3 + MOVIE ASPECT raw 17:9; the unused movie-bank setting 0x9ea (CROP_B4, bank
// offset 0xdd) says which one: 1 = 3K, otherwise FHD 3:2. It is saved per bank (C1-C4 and
// P/S/A/M) by the stock bank code. "3.1K 3:2" (ui 8) records the stock 6.2K readout scaled
// to 3120 x 2080: setting 0x716 holds 0xd and a flag latches it.
// =====================================================================================
#define SEL_SID         0x9ea
#define SID_CODEC       0x9d3
#define SID_FPS         0x72c
#define BANK_STRIDE     0x2ac
#define SEL_BANK_OFF    0xdd

        .section .rodata.movie_size, "a"
        .balign 8
// xm5_movie_mode_enum -> address of the active 0x9ea byte (5..8 = C1..C4, 14 = C3 alt, else P/S/A/M)
        .globl  FM_MovieSizeXp5_selectors
FM_MovieSizeXp5_selectors:
        .quad   xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base
        .quad   xm5_movie_banks + 0 * BANK_STRIDE + SEL_BANK_OFF
        .quad   xm5_movie_banks + 1 * BANK_STRIDE + SEL_BANK_OFF
        .quad   xm5_movie_banks + 2 * BANK_STRIDE + SEL_BANK_OFF
        .quad   xm5_movie_banks + 3 * BANK_STRIDE + SEL_BANK_OFF
        .quad   xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base, xm5_movie_sel_base
        .quad   xm5_movie_banks + 2 * BANK_STRIDE + SEL_BANK_OFF
        .quad   xm5_movie_sel_base

        .section .text.movie_size, "ax"
        .balign 4

// uint32_t FM_MovieSize_selectedWidth(void): the width of the 3:2 size the camera is set
// to, 0 for any other. Leaf; clobbers only x0, x16, x17 and flags.
        .globl  FM_MovieSize_selectedWidth
        .type   FM_MovieSize_selectedWidth, %function
FM_MovieSize_selectedWidth:
        GATE    2f
        LOAD_SEL
        cmp     w17, #1
        mov     w0, #REC_W
        b.eq    1f
        mov     w0, #W2K
1:      ret
2:      adrp    x0, g_is_31k_mode
        ldr     w0, [x0, :lo12:g_is_31k_mode]
        cbz     w0, 1b
        mov     w0, #W31K
        ret
        .size   FM_MovieSize_selectedWidth, . - FM_MovieSize_selectedWidth

// ---- get_video_width / _height + 4 (`cmp w2, #0xd`): FHD 3:2 size ----
ms_width:
        cmp     w0, #SIZE_FHD
        ccmp    w1, #ASPECT_32, #0, eq
        b.ne    9f
        LOAD_SEL
        cmp     w17, #1
        b.eq    8f
        mov     w0, #W2K
        ret
8:      sub     w2, w0, #0x20
9:      cmp     w2, #0xd
        b       xm5_get_video_width + 8

ms_height:
        cmp     w0, #SIZE_FHD
        ccmp    w1, #ASPECT_32, #0, eq
        b.ne    9f
        LOAD_SEL
        cmp     w17, #1
        b.eq    8f
        mov     w0, #H2K
        ret
8:      sub     w2, w0, #0x20
9:      cmp     w2, #0xd
        b       xm5_get_video_height + 8

// ---- MOVIE MODE read: xm5_ui_setting_get_dispatch + 0x1b40 `b` to the common exit. The slot
// search gives 3 for both rows; the selector byte turns it into 9 for 3K.
ms_get716:
        ldr     w16, [sp, #0x10c]
        cmp     w16, #RAW_MODE_SLOT3
        b.ne    9f
        stp     x29, x30, [sp, #-0x30]!
        mov     x29, sp
        stp     x0, x1, [sp, #0x10]
        stp     x2, x3, [sp, #0x20]
        mov     w0, #SEL_SID
        mov     w1, #0
        bl      xm5_get_setting
        cmp     w0, #1
        ldp     x0, x1, [sp, #0x10]
        ldp     x2, x3, [sp, #0x20]
        ldp     x29, x30, [sp], #0x30
        b.ne    9f
        mov     w16, #UI_3K
        str     w16, [sp, #0x10c]
9:      b       xm5_ui_setting_get_dispatch + 0xe4     // the original target (common exit)

// ---- icon size getters (entry `mov x1, #-0x10000`): the 3K list icon has no 66 x 32 donor ----
ms_icow:
        LA      x16, ICO_3K_LIST
        cmp     x0, x16
        b.ne    1f
        mov     w0, #66
        ret
1:      mov     x1, #-0x10000
        b       xm5_get_ico_width + 4

ms_icoh:
        LA      x16, ICO_3K_LIST
        cmp     x0, x16
        b.ne    1f
        mov     w0, #32
        ret
1:      mov     x1, #-0x10000
        b       xm5_get_ico_height + 4

// ---- apply(sid, ui value) entry `stp x29, x30, [sp, #-0xa0]!` ----
// MOVIE MODE: set the selector, hand ui 3 to the stock code, go through FHD 16:9 when switching
// directly between the two FHD-slot rows (the stock code rebuilds the front end only on a size
// change), keep ProRes out of them and move to a frame rate the row offers. FPS: the same.
ms_apply_orig:
        stp     x29, x30, [sp, #-0xa0]!
        b       ui_setting_apply_dispatch_entry + 4

ms_apply:
        cmp     w0, #SID_MOVIE_MODE
        b.eq    1f
        cmp     w0, #SID_CODEC
        b.eq    5f
        cmp     w0, #SID_FPS
        b.eq    6f
        b       ms_apply_orig
1:      stp     x29, x30, [sp, #-0x30]!
        mov     x29, sp
        stp     x19, x20, [sp, #0x10]
        mov     w19, w1
        mov     w0, #SID_MOVIE_MODE
        bl      xm5_ui_setting_get_dispatch
        cmp     w0, #RAW_MODE_SLOT3
        ccmp    w0, #UI_3K, #4, ne
        b.ne    3f
        cmp     w19, #RAW_MODE_SLOT3
        ccmp    w19, #UI_3K, #4, ne
        b.ne    3f
        cmp     w0, w19
        b.eq    3f
        mov     w0, #SID_MOVIE_MODE
        mov     w1, #2
        bl      ms_apply_orig
3:      mov     w0, #SEL_SID
        cmp     w19, #UI_3K
        cset    w1, eq
        mov     w2, #0
        bl      xm5_set_setting
        mov     w9, #RAW_MODE_SLOT3
        cmp     w19, #UI_3K
        csel    w20, w9, w19, eq
        cmp     w20, #RAW_MODE_SLOT3
        b.ne    4f
        mov     w0, #SID_CODEC
        bl      xm5_ui_setting_get_dispatch
        sub     w9, w0, #7
        cmp     w9, #2
        b.hi    4f
        mov     w0, #SID_CODEC
        mov     w1, #6
        bl      ms_apply_orig
4:      mov     w0, #SID_FPS
        bl      xm5_ui_setting_get_dispatch
        mov     w20, w0
        mov     w0, w19
        mov     w1, w20
        bl      FM_MovieSizeXp5_rate
        cmp     w0, w20
        b.eq    7f
        mov     w1, w0
        mov     w0, #SID_FPS
        bl      ms_apply_orig
7:      mov     w9, #RAW_MODE_SLOT3
        cmp     w19, #UI_3K
        csel    w20, w9, w19, eq
        mov     w0, #SID_MOVIE_MODE
        mov     w1, w20
        ldp     x19, x20, [sp, #0x10]
        ldp     x29, x30, [sp], #0x30
        b       ms_apply_orig
5:      sub     w9, w1, #7                      // codec ProRes 7..9 -> H.265 4:2:2 in both rows
        cmp     w9, #2
        b.hi    ms_apply_orig
        stp     x29, x30, [sp, #-0x20]!
        mov     x29, sp
        str     x1, [sp, #0x10]
        mov     w0, #SID_MOVIE_MODE
        bl      xm5_ui_setting_get_dispatch
        ldr     x1, [sp, #0x10]
        ldp     x29, x30, [sp], #0x20
        mov     w9, #6
        cmp     w0, #RAW_MODE_SLOT3
        ccmp    w0, #UI_3K, #4, ne
        csel    w1, w9, w1, eq
        mov     w0, #SID_CODEC
        b       ms_apply_orig
6:      stp     x29, x30, [sp, #-0x20]!
        mov     x29, sp
        str     x1, [sp, #0x10]
        mov     w0, #SID_MOVIE_MODE
        bl      xm5_ui_setting_get_dispatch
        ldr     x1, [sp, #0x10]
        bl      FM_MovieSizeXp5_rate
        ldp     x29, x30, [sp], #0x20
        mov     w1, w0
        mov     w0, #SID_FPS
        b       ms_apply_orig

// ---- availability(sid, ui value) entry `sub sp, sp, #0x480`: 0 free, 2 greyed ----
ms_avail_orig:
        sub     sp, sp, #0x480
        b       xm5_ui_setting_avail + 4

ms_avail:
        cmp     w0, #SID_MOVIE_MODE
        b.ne    1f
        cmp     w1, #UI_3K
        b.ne    ms_avail_orig
        mov     w1, #RAW_MODE_SLOT3
        b       ms_avail_orig
1:      cmp     w0, #SID_FPS
        b.ne    ms_avail_orig
        stp     x29, x30, [sp, #-0x60]!
        mov     x29, sp
        stp     x0, x1, [sp, #0x10]
        stp     x2, x3, [sp, #0x20]
        stp     x4, x5, [sp, #0x30]
        stp     x6, x7, [sp, #0x40]
        str     x8, [sp, #0x50]
        mov     w0, #SID_MOVIE_MODE
        bl      xm5_ui_setting_get_dispatch
        ldr     x1, [sp, #0x18]
        bl      FM_MovieSizeXp5_offers
        cbz     w0, 2f
        ldp     x0, x1, [sp, #0x10]
        ldp     x2, x3, [sp, #0x20]
        ldp     x4, x5, [sp, #0x30]
        ldp     x6, x7, [sp, #0x40]
        ldr     x8, [sp, #0x50]
        ldp     x29, x30, [sp], #0x60
        b       ms_avail_orig
2:      ldp     x29, x30, [sp], #0x60
        mov     w0, #2
        ret

// =====================================================================================
// 3.1K 3:2
// =====================================================================================
        .section .bss.movie_size_31k, "aw", @nobits
        .balign 4
g_is_31k_mode:
        .skip   4

        .section .text.movie_size_31k, "ax"
        .balign 4

// --- movie setting normaliser: slot 8 behaves as 6.2K inside --------------
ms31k_norm_enter:
        bl      xm5_memcpy
        ldr     w0, [sp, #0xdc]
        cmp     w0, #UI_31K
        b.ne    1f
        mov     w0, #SLOT_62K
        str     w0, [sp, #0xdc]
1:      b       xm5_movie_setting_normalize + 0x34

ms31k_norm_exit:
        ldr     w9, [x21, #0xac]
        cmp     w9, #UI_31K
        b.ne    1f
        ldr     w9, [sp, #0xdc]
        cmp     w9, #SLOT_62K
        b.ne    1f
        mov     w9, #UI_31K
        str     w9, [sp, #0xdc]
1:      bl      xm5_memcpy
        b       xm5_movie_setting_normalize + 0x1bf0

// --- latch the flag when the EA pixel mode is set --------------------------
ms31k_set_eapixel:
        mov     w1, #0
        mov     w0, #SID_MOVIE_PIXEL
        bl      xm5_get_setting
        cmp     w0, #0xd
        cset    w1, eq
        adrp    x0, g_is_31k_mode
        str     w1, [x0, :lo12:g_is_31k_mode]
        ldp     x19, x20, [sp, #0x10]
        b       xm5_set_eapixel + 0x60

// --- reverse mapping: pixel 1 -> slot 6 or 8 --------------------------------
ms31k_rev_movie_pixel:
        cmp     w1, #1
        b.ne    1f
        adrp    x0, g_is_31k_mode
        ldr     w0, [x0, :lo12:g_is_31k_mode]
        cmp     w0, #0
        mov     w0, #SLOT_62K
        mov     w1, #UI_31K
        csel    w0, w0, w1, eq
        b       xm5_rev_movie_pixel + 0x108
1:      mov     w0, #UI_31K
        b       xm5_rev_movie_pixel + 0x108

// --- movie size getters -----------------------------------------------------
.macro ms31k_size_getter name, site, value
\name:
        cmp     w0, #UI_MOVIE_PIXEL_6K
        b.ne    1f
        cmp     w1, #1
        b.ne    1f
        adrp    x2, g_is_31k_mode
        ldr     w2, [x2, :lo12:g_is_31k_mode]
        cbz     w2, 1f
        mov     w0, #\value
        ret
1:      sub     w2, w0, #0x20
        b       \site + 4
.endm
ms31k_size_getter ms31k_get_video_width,  xm5_get_video_width,  W31K
ms31k_size_getter ms31k_get_video_height, xm5_get_video_height, H31K

// --- setting 0x716 apply / get ----------------------------------------------
ms31k_apply_716:
        cmp     w21, #0xd
        cset    w3, eq
        adrp    x4, g_is_31k_mode
        str     w3, [x4, :lo12:g_is_31k_mode]
        bl      xm5_set_setting
        b       xm5_setting_apply_716_call + 0xc

ms31k_get_716:
        cmp     w1, #SLOT_62K
        b.ne    1f
        mov     w1, #0
        mov     w0, #SID_MOVIE_PIXEL
        bl      xm5_get_setting
        cmp     w0, #0xd
        mov     w1, #SLOT_62K
        mov     w0, #UI_31K
        csel    w1, w0, w1, eq
1:      str     w1, [sp, #0x10c]
        b       xm5_ui_setting_get_dispatch + 0x1b40

// --- reference buffer getters -----------------------------------------------
.macro ms31k_refbuf name, site, value
\name:
        cmp     w0, #UI_MOVIE_PIXEL_6K
        b.ne    1f
        cmp     w1, #1
        b.ne    1f
        adrp    x3, g_is_31k_mode
        ldr     w3, [x3, :lo12:g_is_31k_mode]
        cbz     w3, 1f
        mov     w0, #\value
        ret
1:      mov     w3, w0
        b       \site + 4
.endm
ms31k_refbuf ms31k_refbuf_badr,  xm5_refbuf_badr,  0
ms31k_refbuf ms31k_refbuf_refbl, xm5_refbuf_refbl, 0x400

// ---- hook records ----
fm_hook_insn xm5_get_video_width + 4,  ms_width,  0x7100345f
fm_hook_insn xm5_get_video_height + 4, ms_height, 0x7100345f
fm_hook_b    xm5_ui_setting_get_dispatch + 0x1b40, ms_get716
fm_hook_insn xm5_get_ico_width,   ms_icow, 0x929fffe1
fm_hook_insn xm5_get_ico_height,  ms_icoh, 0x929fffe1
fm_hook_insn ui_setting_apply_dispatch_entry, ms_apply, 0xa9b67bfd
fm_hook_insn xm5_ui_setting_avail, ms_avail, 0xd11203ff

// ui 9 (a GFX size slot) describes the same mode as ui 3 for consumers that index by the 3K value
fm_hook_word xm5_movie_pixel_aspect_table + 9 * 12,     7, 10, FM_PHASE_STARTUP
fm_hook_word xm5_movie_pixel_aspect_table + 9 * 12 + 4, 1, 2,  FM_PHASE_STARTUP
fm_hook_word xm5_movie_mode_rules + 9 * 16 + 8,         7, 10, FM_PHASE_STARTUP

// OSD movie-mode classifier: ui 9 is an FHD-badge mode (the badge icon is swapped above), not "4K HQ"
fm_hook_code_word xm5_osd_movie_mode_class + 0xbc, 0xfa491804, 0x54fffc20, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xc0, 0x54fffc00, 0x5280e2c0, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xc4, 0xf100101f, 0x97ff76a3, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xc8, 0x54fffbc0, 0xf100101f, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xcc, 0xf100081f, 0x54fffba0, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xd0, 0x1a9f17f4, 0x5280e2c0, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0xd4, 0x17ffffdb, 0x97ff769f, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0x11c, 0x52800014, 0x5280e2c0, FM_PHASE_OVERLAYS
fm_hook_code_word xm5_osd_movie_mode_class + 0x120, 0x17ffffc8, 0x97ff768c, FM_PHASE_OVERLAYS

// 3.1K
fm_hook_insn xm5_movie_setting_normalize + 0x30,   ms31k_norm_enter,       0x940f77e0
fm_hook_insn xm5_movie_setting_normalize + 0x1bec, ms31k_norm_exit,        0x940f70f1
fm_hook_insn xm5_set_eapixel + 0x5c,               ms31k_set_eapixel,      0xa94153f3
fm_hook_insn xm5_rev_movie_pixel + 0xf8,           ms31k_rev_movie_pixel,  0x7100043f
fm_hook_insn xm5_get_video_width,                  ms31k_get_video_width,  0x51008002
fm_hook_insn xm5_get_video_height,                 ms31k_get_video_height, 0x51008002
fm_hook_insn xm5_setting_apply_716_call + 0x8,     ms31k_apply_716,        0x9784f324
fm_hook_insn xm5_ui_setting_get_dispatch + 0x1b3c, ms31k_get_716,          0xb9010fe1
fm_hook_insn xm5_refbuf_badr,                      ms31k_refbuf_badr,      0x2a0003e3
fm_hook_insn xm5_refbuf_refbl,                     ms31k_refbuf_refbl,     0x2a0003e3

// UI slot 8 (6.2K row of the movie-pixel aspect table) shows as 3:2.
fm_hook_word xm5_movie_pixel_aspect_table + 0x64, 1, 2, FM_PHASE_STARTUP
