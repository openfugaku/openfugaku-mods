// X-Processor 5 3:2 movie readout: sensor mode 0xd5 and front-end channel 3 (NOTES.md).
#include "fm_hook.h"

        .arch armv8-a

#define REC_W           3072
#define REC_H           2048
#define W2K             2016            // FHD 3:2
#define H2K             1344
#define SHADOW_W        384
#define SHADOW_H        256
#define SHADOW_PITCH    0x180
#define SHADOW_STRIDE   0x200
// Shadow planes: behind the 13 pool 0x16 slots of this mod's map mode 0 layout, inside the
// pool 0x16 area of map modes 3/4/5/11 (ch2 writes there as soon as the mode is selected,
// so it must be pool memory). Physical DRAM addresses.
#define SHADOW_Y        0x74dad000
#define SHADOW_C        0x74dcd000
// Crop inside the clean window [28..2096] of 0xd5 (front-end rows 0..27 = OB/filter border).
#define CROP_X          26
#define CROP_Y          38
#define IN_W_OFF        0x238           // ch2 input width in a config block
#define FE_CH3          0xff973000      // front-end ch3 registers
#define PRIV_LEN        0x1b0           // front-end request size

#define SIZE_FHD        7               // eaPixel(Movie) of the FHD slot
#define ASPECT_32       1
#define CCD_FHD60       0x92
#define CCD_FHD30       0x94
#define CCD_FAST        0xa2
#define CCD_SHARP       0xd5
#define SID_MOVIE_MODE  0x716
#define SID_MOVIE_ASPECT 0x721
#define RAW_MODE_SLOT3  3               // raw 0x716 of the FHD 17:9 UI slot

#define F_FLAG 0
#define F_RUN  4
#define F_OWN  8
#define F_REAL 16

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

        // branch to \out unless FHD 3:2 (2016 x 1344) is active
        .macro IS2K out
        GATE    \out
        LOAD_SEL
        cmp     w17, #1
        b.eq    \out
        .endm

        // branch to \out unless the ch2 config in block \base is ours (FLAG && width 3072)
        .macro OURS base, out
        ADDR    x16, FM_MovieReadoutXp5_vars
        ldr     w17, [x16, #F_FLAG]
        cbz     w17, \out
        ldrh    w17, [\base, #0x25c]
        cmp     w17, #REC_W
        b.ne    \out
        .endm

        // w0 in 0x92..0x97 and gate on: w0 = 0xd5 (clobbers x16, w17, flags)
        .macro SWAP_CCD out
        sub     w17, w0, #CCD_FHD60
        cmp     w17, #5
        b.hi    \out
        GATE    \out
        mov     w0, #CCD_SHARP
        .endm

        .section .bss.fast_open_gate, "aw", @nobits
        .balign 16
og_shadow:
        .skip   0x300
        .globl  FM_MovieReadoutXp5_vars
FM_MovieReadoutXp5_vars:
        .skip   0x20
og_priv:
        .skip   PRIV_LEN

        .section .text.fast_open_gate, "ax"
        .balign 4

// ---- FE config: replaces `bl xm5_fe_channel_config` (ch2) in xm5_fe_config_ch2 ----
// x0 fe_idx, x1, x2 FE request, x3 ch2 block, w4 = 2
og_cfg:
        stp     x29, x30, [sp, #-0x60]!
        mov     x29, sp
        stp     x0, x1, [sp, #0x10]
        stp     x2, x3, [sp, #0x20]
        str     x4, [sp, #0x30]
        ADDR    x16, FM_MovieReadoutXp5_vars
        str     wzr, [x16, #F_FLAG]
        ldr     w9, [x2, #0x6c]
        cmp     w9, #REC_W
        b.ne    9f
        // private copy of the request with the shadow size on ch2
        ADDR    x9, og_priv
        mov     x10, #0
1:      ldr     x11, [x2, x10]
        str     x11, [x9, x10]
        add     x10, x10, #8
        cmp     x10, #PRIV_LEN
        b.lo    1b
        mov     w10, #SHADOW_H
        str     w10, [x9, #0x68]
        mov     w10, #SHADOW_W
        str     w10, [x9, #0x6c]
        mov     w10, #SHADOW_PITCH
        str     w10, [x9, #0x70]
        mov     x2, x9
        ADDR    x3, og_shadow + 0x238
        bl      xm5_fe_channel_config           // x0, x1, w4 unchanged
        mov     w0, #0x40000
        ADDR    x1, og_shadow
        bl      imgdc_change_prepare_a
        // shadow scratch planes (the real block gets its addresses from the recorder per frame)
        ADDR    x9, og_shadow + 0x270
        LA      x10, SHADOW_Y
        str     x10, [x9]
        LA      x10, SHADOW_C
        str     x10, [x9, #8]
        mov     w10, #SHADOW_STRIDE
        str     w10, [x9, #0x10]
        ADDR    x16, FM_MovieReadoutXp5_vars
        mov     w9, #1
        str     w9, [x16, #F_FLAG]
9:      ldp     x0, x1, [sp, #0x10]
        ldp     x2, x3, [sp, #0x20]
        ldr     x4, [sp, #0x30]
        bl      xm5_fe_channel_config           // stock call for the real block
        ldp     x29, x30, [sp], #0x60
        ret

// ---- ch2 register programming in imgdc_change_submit (x20 = config block) ----
// +0x5bc `mov w2,#2`: program ch2 from the shadow block
og_ch2_begin:
        OURS    x20, 1f
        str     x20, [x16, #F_REAL]
        ADDR    x20, og_shadow
1:      mov     w2, #2
        b       imgdc_change_submit + 0x5c0

// +0x630 `b +0x1d8`: restore x20, refresh ch3 if it is already running
og_ch2_end:
        ADDR    x9, og_shadow
        cmp     x20, x9
        b.ne    1f
        ADDR    x16, FM_MovieReadoutXp5_vars
        ldr     x20, [x16, #F_REAL]
        ldr     w17, [x16, #F_RUN]
        cbz     w17, 1f
        mov     x0, x20
        bl      og_ch3_program
1:      b       imgdc_change_submit + 0x1d8

// +0x6b4 `add x1,x20,#0x270` (per frame): real planes -> ch3, ch2 -> shadow planes
og_frame:
        OURS    x20, 1f
        str     x20, [x16, #F_REAL]
        ldr     w17, [x16, #F_RUN]
        cbz     w17, 2f
        mov     x9, x20
        LA      x10, FE_CH3
        ldr     x11, [x9, #0x270]               // Y
        cbz     x11, 2f
        ldr     x12, [x9, #0x278]               // C
        cbz     x12, 2f                         // some writers leave C = 0: never DMA to 0
        ldr     w13, [x9, #0x280]               // stride
        lsr     x14, x11, #32
        and     w14, w14, #7
        str     w14, [x10, #0x18]
        str     w11, [x10, #0x1c]
        lsr     x14, x12, #32
        and     w14, w14, #7
        str     w14, [x10, #0x20]
        str     w12, [x10, #0x24]
        str     w13, [x10, #0x28]
2:      ADDR    x1, og_shadow + 0x270
        b       imgdc_change_submit + 0x6b8
1:      add     x1, x20, #0x270
        b       imgdc_change_submit + 0x6b8

// +0x700 `add x1,x20,#0x2e0`
og_win:
        OURS    x20, 1f
        ADDR    x1, og_shadow + 0x2e0
        b       imgdc_change_submit + 0x704
1:      add     x1, x20, #0x2e0
        b       imgdc_change_submit + 0x704

// +0x648 `add x1,x20,#0x290` (stock ch3 part): skip while ch3 is only powered because of us
og_stock_ch3:
        ADDR    x16, FM_MovieReadoutXp5_vars
        ldr     w17, [x16, #F_OWN]
        cbnz    w17, 1f
        add     x1, x20, #0x290
        b       imgdc_change_submit + 0x64c
1:      b       imgdc_change_submit + 0x1e8

// ---- start: replaces `bl xm5_fe_channel_enable` (ch2 start) in imgdc_device_submit ----
og_start:
        stp     x29, x30, [sp, #-0x30]!
        mov     x29, sp
        stp     x0, x1, [sp, #0x10]
        str     x2, [sp, #0x20]
        ADDR    x16, FM_MovieReadoutXp5_vars
        ldr     w17, [x16, #F_FLAG]
        cbz     w17, 9f
        ADDR    x9, xm5_fe_powered
        ldr     w9, [x9]
        cbz     w9, 9f
        ldr     x0, [x16, #F_REAL]
        cbz     x0, 9f
        ldrh    w9, [x0, #0x25c]
        cmp     w9, #REC_W
        b.ne    9f
        // soft reset (as stock, with a bounded wait), then clear and mask the interrupts
        LA      x10, FE_CH3
        str     wzr, [x10]
        mov     w11, #0x100000
1:      ldr     w12, [x10]
        tbnz    w12, #0, 2f
        subs    w11, w11, #1
        b.ne    1b
        b       9f
2:      mov     w11, #3
        str     w11, [x10, #0x38]
        str     wzr, [x10, #0x3c]
        bl      og_ch3_program
        cbz     w0, 9f
        LA      x10, FE_CH3
        dsb     sy
        mov     w11, #1
        str     w11, [x10, #4]
        ADDR    x16, FM_MovieReadoutXp5_vars
        str     w11, [x16, #F_RUN]
9:      ldp     x0, x1, [sp, #0x10]
        ldr     x2, [sp, #0x20]
        ldp     x29, x30, [sp], #0x30
        b       xm5_fe_channel_enable

// stop: replaces `bl xm5_fe_channel_enable` (ch2 stop) in imgdc_device_halt
og_stop:
        ADDR    x16, FM_MovieReadoutXp5_vars
        ldr     w17, [x16, #F_RUN]
        cbz     w17, 1f
        str     wzr, [x16, #F_RUN]
        ADDR    x9, xm5_fe_powered
        ldr     w9, [x9]
        cbz     w9, 1f
        LA      x10, FE_CH3
        str     wzr, [x10, #4]
        str     wzr, [x10, #0x2c]
1:      b       xm5_fe_channel_enable

// ---- program ch3 from the real block x0. Returns w0 = 1 on success. Leaf, clobbers x9-x14 ----
og_ch3_program:
        ADDR    x9, og_shadow
        ldrh    w11, [x9, #IN_W_OFF]            // sensor line width seen by the front end
        mov     w12, #(REC_W + CROP_X)
        cmp     w11, w12
        b.lo    8f
        cmp     w11, #0x1000
        b.hi    8f
        ldr     x13, [x0, #0x270]               // Y
        cbz     x13, 8f
        ldr     x9, [x0, #0x278]                // C
        cbz     x9, 8f
        LA      x10, FE_CH3
        mov     w12, #0x101                     // 10-bit packed YC, as ch2
        str     w12, [x10, #8]
        sub     w11, w11, #1
        str     w11, [x10, #0x0c]
        // crop height = out_h of the real block (+0x25e), centred: CROP_Y + (2048 - h) / 2
        ldrh    w14, [x0, #0x25e]
        cbz     w14, 8f
        cmp     w14, #REC_H
        b.hi    8f
        mov     w12, #REC_H
        sub     w12, w12, w14
        lsr     w12, w12, #1
        add     w12, w12, #CROP_Y
        lsl     w12, w12, #16
        add     w12, w12, #CROP_X
        str     w12, [x10, #0x14]
        sub     w14, w14, #1
        movz    w12, #(REC_W - 1)
        orr     w12, w12, w14, lsl #16
        str     w12, [x10, #0x10]
        ldr     x11, [x0, #0x278]               // C
        ldr     w12, [x0, #0x280]               // stride
        lsr     x14, x13, #32
        and     w14, w14, #7
        str     w14, [x10, #0x18]
        str     w13, [x10, #0x1c]
        lsr     x14, x11, #32
        and     w14, w14, #7
        str     w14, [x10, #0x20]
        str     w11, [x10, #0x24]
        str     w12, [x10, #0x28]
        LA      w12, 0x10050000                 // DMA enable (bit 28), burst mode 5
        str     w12, [x10, #0x2c]
        mov     w0, #1
        ret
8:      mov     w0, #0
        ret

// ---- ccd mode: the movie FHD modes 0x92..0x97 become 0xd5 ----
// The three ccd mode getters end in `ret`; swap the returned mode.
og_ccd_get:
        cmp     w0, #CCD_FHD60                  // FHD 3:2 59.94p: 0xa2
        b.ne    2f
        IS2K    2f
        mov     w0, #CCD_FAST
        ret
2:      SWAP_CCD 1f
1:      ret

// af_alt_mode_adjust_exposure_window's single exit `mov w0, w27`
og_ccd_resolve:
        mov     w0, w27
        cmp     w0, #CCD_FHD60
        b.ne    2f
        IS2K    2f
        mov     w0, #CCD_FAST
        b       1f
2:      SWAP_CCD 1f
1:      b       af_alt_mode_adjust_exposure_window + 0x2f8

// ccdrwGetCorrectCaseFmS entry `sub w0, w0, #1`: 0xa2/0xd5 take the 0x94 timing path
og_ccd_case:
        cmp     w0, #CCD_FAST
        b.eq    1f
        cmp     w0, #CCD_SHARP
        b.ne    2f
1:      GATE    2f
        mov     w0, #CCD_FHD30
2:      sub     w0, w0, #1
        b       ccdrwGetCorrectCaseFmS + 4

// ---- FE ch2 size row 8 (x19 = 8 * 8, x20 = row {H, W, pitch}): 3072 x 2048, pitch 0xc00 ----
// xm5_fe_size_setup +0x2d4 `str w1, [x20]`
og_fe_size:
        cmp     x19, #(8 * 8)
        b.ne    1f
        GATE    1f
        LOAD_SEL
        cmp     w17, #1
        b.eq    2f
        mov     w0, #W2K                        // FHD 3:2: size only
        str     w0, [x20, #4]
        mov     w1, #H2K
        b       1f
2:      mov     w0, #REC_W
        str     w0, [x20, #4]
        mov     w1, #REC_H
        mov     w17, #0xc00
        str     w17, [x20, #8]
1:      str     w1, [x20]
        b       xm5_fe_size_setup + 0x2d8

// ---- xm5_hdmi_priority_lookup +0x1d0 `cmp w1, #7`: also accept aspect 1 for size 7 ----
// Without it the lookup fails, the recorder's message 0x1127 never comes and boot or the
// return from playback hangs.
og_hdmi:
        cmp     w1, #7
        ccmp    w1, #1, #4, ne
        b       xm5_hdmi_priority_lookup + 0x1d4

// ---- saved settings stay stock-valid ----
// The stored MOVIE ASPECT stays 17:9 (raw 1) while every lookup in this mode sees aspect 1,
// so a camera started without the card boots into stock FHD 17:9 instead of hanging.
// menu_setting_value_map_impl(sid, value, from, to) entry `cmp w0, #0xf5c`.
og_lookup:
        cmp     w0, #SID_MOVIE_ASPECT
        b.ne    9f
        cmp     w1, #1                          // raw 17:9 (1 -> 3) or aspect 3:2 (3 -> 1)
        b.ne    9f
        add     w16, w3, w2, lsl #2
        cmp     w16, #(1 * 4 + 3)
        b.eq    1f
        cmp     w16, #(3 * 4 + 1)
        b.ne    9f
1:      stp     x29, x30, [sp, #-32]!
        mov     x29, sp
        stp     x2, x3, [sp, #16]
        mov     w1, #0
        mov     w0, #SID_MOVIE_MODE
        bl      xm5_get_setting
        cmp     w0, #RAW_MODE_SLOT3
        ldp     x2, x3, [sp, #16]
        ldp     x29, x30, [sp], #32
        mov     w0, #SID_MOVIE_ASPECT
        mov     w1, #1
        b.ne    9f
        ADDR    x16, xm5_ui_lookup_error        // clear the error flag like the stock hit path
        str     wzr, [x16]
        mov     w0, #1
        ret
9:      cmp     w0, #0xf5c                      // replayed stock instruction
        b       menu_setting_value_map_impl + 4

// ---- hook records ----
fm_hook_bl   xm5_fe_config_ch2 + 0x58, og_cfg
fm_hook_insn imgdc_change_submit + 0x5bc, og_ch2_begin, 0x52800042
fm_hook_insn imgdc_change_submit + 0x630, og_ch2_end,   0x17fffeea
fm_hook_insn imgdc_change_submit + 0x648, og_stock_ch3, 0x910a4281
fm_hook_insn imgdc_change_submit + 0x6b4, og_frame,     0x9109c281
fm_hook_insn imgdc_change_submit + 0x700, og_win,       0x910b8281
fm_hook_bl   imgdc_device_submit + 0x360, og_start
fm_hook_bl   imgdc_device_halt + 0x280,  og_stop

fm_hook_insn xm5_ccd_mode_get_444 + 8, og_ccd_get, 0xd65f03c0
fm_hook_insn xm5_ccd_mode_get_448 + 8, og_ccd_get, 0xd65f03c0
fm_hook_insn xm5_ccd_mode_get_44c + 8, og_ccd_get, 0xd65f03c0
fm_hook_insn af_alt_mode_adjust_exposure_window + 0x2f4, og_ccd_resolve, 0x2a1b03e0
fm_hook_insn ccdrwGetCorrectCaseFmS,            og_ccd_case,    0x51000400
fm_hook_insn xm5_fe_size_setup + 0x2d4,    og_fe_size,     0xb9000281
fm_hook_insn xm5_hdmi_priority_lookup + 0x1d0, og_hdmi,    0x71001c3f
fm_hook_insn menu_setting_value_map_impl,  og_lookup,      0x713d701f

// FE index for 0xd5 (class-3 fallback): mov w19, #0x13 -> #6
fm_hook_code_word xm5_fe_index_select + 0x2b0, 0x528000d3, 0x52800273
// FE size clamp: cmp w0, #0x7ff -> #0xfff (ch3 is 12 bits wide)
fm_hook_code_word xm5_fe_size_clamp + 0x198, 0x713ffc1f, 0x711ffc1f

