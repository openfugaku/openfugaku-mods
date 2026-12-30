// X-Processor 5 playback size gate (NOTES.md).
#include "fm_hook.h"
#include "../../../include/fm_play_sizes.h"
        .arch armv8-a

        .section .text.play_sizes, "ax"
        .balign 4

// The "not found" exit of the leaf xm5_play_size_code: w0/w1 still hold the
// sign-extended width/height, x30 the caller.
size_miss:
        stp     x29, x30, [sp, #-16]!
        bl      FM_StockPlaySizeXp5_missing
        ldp     x29, x30, [sp], #16
        b       xm5_play_size_code + 0x58

fm_hook_insn xm5_play_size_code + 0x54, size_miss, 0x12800000

// Movie class rows. xm5_movie_class_table has no row for the 3:2 open-gate
// sizes. 320x240 moves up into the 640x360 row, then rows 2..4 hold the three
// sizes with the 4K class (6) and the 3:2 aspect of the 6240x4160 row
// (0x18000, 16.16). The rows given up (640x360, 320x180, 320x112) have no play
// size row, so stock cannot play them anyway.
#define CLASS_4K            6           // xm5_movie_class_table class of 3840x2160
#define ASPECT_3X2          0x18000     // 1.5 in 16.16, as the 6240x4160 row
#define WH(w, h)            ((w) | ((h) << 16))

// Class rows 1..4 (12 bytes each: {s16 w, s16 h}, class, aspect).
#define ROW(n)  (xm5_movie_class_table + 12 * (n))
fm_hook_word ROW(1),     WH(320, 240),   WH(640, 360), FM_PHASE_OVERLAYS
fm_hook_word ROW(1) + 4, 2,              3,            FM_PHASE_OVERLAYS
fm_hook_word ROW(2),     WH(FM_PLAY_SIZE_31K_WIDTH, FM_PLAY_SIZE_31K_HEIGHT), WH(320, 240), FM_PHASE_OVERLAYS
fm_hook_word ROW(2) + 4, CLASS_4K,       2,            FM_PHASE_OVERLAYS
fm_hook_word ROW(2) + 8, ASPECT_3X2,     0,            FM_PHASE_OVERLAYS
fm_hook_word ROW(3),     WH(FM_PLAY_SIZE_3K_WIDTH, FM_PLAY_SIZE_3K_HEIGHT), WH(320, 180), FM_PHASE_OVERLAYS
fm_hook_word ROW(3) + 4, CLASS_4K,       2,            FM_PHASE_OVERLAYS
fm_hook_word ROW(3) + 8, ASPECT_3X2,     0,            FM_PHASE_OVERLAYS
fm_hook_word ROW(4),     WH(FM_PLAY_SIZE_2K_WIDTH, FM_PLAY_SIZE_2K_HEIGHT), WH(320, 112), FM_PHASE_OVERLAYS
fm_hook_word ROW(4) + 4, CLASS_4K,       1,            FM_PHASE_OVERLAYS
fm_hook_word ROW(4) + 8, ASPECT_3X2,     0,            FM_PHASE_OVERLAYS
