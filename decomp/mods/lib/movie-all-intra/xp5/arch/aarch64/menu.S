// X-Processor 5 MEDIA REC SETTING codec rows and BIT RATE values (NOTES.md). The stock ALL-I
// codec values 3 (4:2:0) and 5 (4:2:2) become selectable; BIT RATE gets 720 / 360 Mbps.
#include "fm_hook.h"
#include "movie_all_intra_xp5_target.generated.h"
        .arch armv8-a
#define END 0x7ffffffe
        .section .rodata.allintra, "a"
        .balign 8
        .macro  REC a, b, c
        .quad   0xdfc, 0, \a, \b
        .fill   8, 8, 0
        .endm
ai_codec_children:                      // each ALL-I next to its Long-GOP sibling
        .quad   1,0, 2,0, 4,0, 3,0, 6,0, 5,0, END,0
ai_codec_rec_a:
        REC     0xff000e16, 0xe04
        REC     0xff000e17, 0xe02
        REC     0xff000e18, 0xe06
        REC     0xe05, 0xe05            // 3 "MOV/H.265 420 ALL-I"
        REC     0xff000e19, 0xe08
        REC     0xe07, 0xe07            // 5 "MOV/H.265 422 ALL-I"
        .fill   12, 8, -1
ai_codec_rec_b:
        REC     0xff000ddf, 0xe04
        REC     0xff000de0, 0xe02
        REC     0xff000de2, 0xe06
        REC     0xe05, 0xe05
        REC     0xff000de4, 0xe08
        REC     0xe07, 0xe07
        .fill   12, 8, -1
ai_br_children:
        .quad   0,0, 1,0, 2,0, 3,0, 4,0, 5,0, 6,0, END,0
ai_br_rec:
        REC     ai_s720, ai_s720
        REC     ai_s360, ai_s360
        REC     0x8e2, 0x8e2
        REC     0x8e3, 0x8e3
        REC     0x8e4, 0x8e4
        REC     0x1379, 0x1379
        REC     0x137a, 0x137a
        .fill   12, 8, -1
ai_s720: .asciz "720Mbps"
ai_s360: .asciz "360Mbps"

fm_hook_ptr xm5_codec_node_a + 0x20, ai_codec_children, 0x019d2618, FM_PHASE_STARTUP
fm_hook_ptr xm5_codec_node_a + 0x28, ai_codec_rec_a,    0x019d2668, FM_PHASE_STARTUP
fm_hook_ptr xm5_codec_node_b + 0x20, ai_codec_children, 0x019d5c90, FM_PHASE_STARTUP
fm_hook_ptr xm5_codec_node_b + 0x28, ai_codec_rec_b,    0x019d5ce0, FM_PHASE_STARTUP
fm_hook_ptr xm5_bitrate_node_a + 0x20, ai_br_children,  0x019d2340, FM_PHASE_STARTUP
fm_hook_ptr xm5_bitrate_node_a + 0x28, ai_br_rec,       0x019d23a0, FM_PHASE_STARTUP
fm_hook_ptr xm5_bitrate_node_b + 0x20, ai_br_children,  0x019d59b8, FM_PHASE_STARTUP
fm_hook_ptr xm5_bitrate_node_b + 0x28, ai_br_rec,       0x019d5a18, FM_PHASE_STARTUP
fm_hook_word xm5_bitrate_mode_720, 1, 0, FM_PHASE_STARTUP
fm_hook_word xm5_bitrate_mode_360, 1, 0, FM_PHASE_STARTUP

// ---- Q menu BIT RATE: 720 / 360 Mbps tiles (stock lists only 200..50) ----
#define ICO_720         MOVIE_ALL_INTRA_XP5_MOVIE_ALL_INTRA_TILE_720
#define ICO_360         MOVIE_ALL_INTRA_XP5_MOVIE_ALL_INTRA_TILE_360
        .macro QREC s, ico
        .quad   0xe38, 0, \s, 0, \ico
        .fill   7, 8, 0
        .endm
        .balign 8
ai_qbr_rec:
        QREC    ai_s720, ICO_720
        QREC    ai_s360, ICO_360
        QREC    0x8e2, 0xff000c4f
        QREC    0x8e3, 0xff000c50
        QREC    0x8e4, 0xff000c51
        QREC    0x1379, 0xff000c52
        QREC    0x137a, 0xff000c53
        .fill   12, 8, -1

fm_hook_ptr xm5_qmenu_bitrate_node + 0x20, ai_br_children, 0x0197a670, FM_PHASE_STARTUP
fm_hook_ptr xm5_qmenu_bitrate_node + 0x28, ai_qbr_rec,     0x0197a6d0, FM_PHASE_STARTUP
