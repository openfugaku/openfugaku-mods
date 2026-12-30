// X-M5 FW 1.30 - fast open gate 3K: data words.
//
// Movie size slot 3 (FHD 17:9, eaPixel 7) gets aspect 1 and a 3072 x 2048 video size; HEVC
// rows 22/23 encode size 7 aspect 1; ccd mode 0xd5 becomes a movie mode (descriptor, readout
// flags, front-end parameters). Map mode 0 buffer pools are laid out for 2048-row planes
// (0xb01000 bytes per plane at line offset 0x1600):
//   pool 0x16: 13 slots (stock 16) of Y+C from 0x62f93000
//   pool 0x06: 2 encoder reference slots of 0x1200000 (stock 0x595000)
//   pool 0x18: 7 slots (stock 12), pool 0x15: 7 slots (stock 11), Bank 2 Y / Bank 3 C
//   pool 0x0f: the 7 movie stream buffers moved behind them, in map mode 3 bank order
// Every new plane stays inside the area the other map modes use for the same pools and
// clear of every other map mode 0 plane (checked when the table was derived).
// Each line: address, new word, stock word.

#include "fm_hook.h"

// xm5_movie_pixel_aspect_table
fm_hook_word xm5_movie_pixel_aspect_table + 0x28, 0x00000001, 0x00000007, FM_PHASE_STARTUP

// xm5_video_width_fhd179
fm_hook_word xm5_video_width_fhd179 + 0x0, 0x00000c00, 0x00000654, FM_PHASE_STARTUP

// xm5_video_height_fhd179
fm_hook_word xm5_video_height_fhd179 + 0x0, 0x00000800, 0x00000438, FM_PHASE_STARTUP

// xm5_pool0f_mm0
fm_hook_word xm5_pool0f_mm0 + 0x8, 0x23618000, 0x21d42000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0x38, 0x29525000, 0x27c4f000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0x60, 0x00000000, 0x00000002, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0x68, 0x2f432000, 0xa72cc000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0x98, 0xa865b000, 0xad1d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0xc8, 0xdadd5000, 0xd9a46000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0xf8, 0xe0ce2000, 0xdf953000, FM_PHASE_STARTUP
fm_hook_word xm5_pool0f_mm0 + 0x128, 0xe6bef000, 0xe5860000, FM_PHASE_STARTUP

// xm5_pool16_mm0
fm_hook_word xm5_pool16_mm0 + 0x10, 0x63a94000, 0x6356c000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x18, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x38, 0x64595000, 0x63b45000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x40, 0x65096000, 0x6411e000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x48, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x4c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x68, 0x65b97000, 0x646f7000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x70, 0x66698000, 0x64cd0000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x78, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x7c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x98, 0x67199000, 0x652a9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xa0, 0x67c9a000, 0x65882000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xa8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xac, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xc8, 0x6879b000, 0x65e5b000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xd0, 0x6929c000, 0x66434000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xd8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xdc, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0xf8, 0x69d9d000, 0x66a0d000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x100, 0x6a89e000, 0x66fe6000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x108, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x10c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x128, 0x6b39f000, 0x675bf000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x130, 0x6bea0000, 0x67b98000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x138, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x13c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x158, 0x6c9a1000, 0x68171000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x160, 0x6d4a2000, 0x6874a000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x168, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x16c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x188, 0x6dfa3000, 0x68d23000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x190, 0x6eaa4000, 0x692fc000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x198, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x19c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1b8, 0x6f5a5000, 0x698d5000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1c0, 0x700a6000, 0x69eae000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1c8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1cc, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1e8, 0x70ba7000, 0x6a487000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1f0, 0x716a8000, 0x6aa60000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1f8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x1fc, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x218, 0x721a9000, 0x6b039000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x220, 0x72caa000, 0x6b612000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x228, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x22c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x248, 0x737ab000, 0x6bbeb000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x250, 0x742ac000, 0x6c1c4000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x258, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool16_mm0 + 0x25c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP

// xm5_pool06_mm0
fm_hook_word xm5_pool06_mm0 + 0x18, 0x01200000, 0x00595000, FM_PHASE_STARTUP
fm_hook_word xm5_pool06_mm0 + 0x38, 0x22418000, 0x217ad000, FM_PHASE_STARTUP
fm_hook_word xm5_pool06_mm0 + 0x48, 0x01200000, 0x00595000, FM_PHASE_STARTUP

// xm5_pool18_mm0
fm_hook_word xm5_pool18_mm0 + 0x18, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x1c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x38, 0x9f74e000, 0x9f226000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x40, 0xd1ec8000, 0xd19a0000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x48, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x4c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x68, 0xa024f000, 0x9f7ff000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x70, 0xd29c9000, 0xd1f79000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x78, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x7c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x98, 0xa0d50000, 0x9fdd8000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xa0, 0xd34ca000, 0xd2552000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xa8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xac, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xc8, 0xa1851000, 0xa03b1000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xd0, 0xd3fcb000, 0xd2b2b000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xd8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xdc, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0xf8, 0xa2352000, 0xa098a000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x100, 0xd4acc000, 0xd3104000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x108, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x10c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x128, 0xa2e53000, 0xa0f63000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x130, 0xd55cd000, 0xd36dd000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x138, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool18_mm0 + 0x13c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP

// xm5_pool15_mm0
fm_hook_word xm5_pool15_mm0 + 0x8, 0xa3954000, 0xa3279000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x10, 0xd60ce000, 0xd59f3000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x18, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x1c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x38, 0xa4455000, 0xa3852000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x40, 0xd6bcf000, 0xd5fcc000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x48, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x4c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x68, 0xa4f56000, 0xa3e2b000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x70, 0xd76d0000, 0xd65a5000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x78, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x7c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x98, 0xa5a57000, 0xa4404000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xa0, 0xd81d1000, 0xd6b7e000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xa8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xac, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xc8, 0xa6558000, 0xa49dd000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xd0, 0xd8cd2000, 0xd7157000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xd8, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xdc, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0xf8, 0xa7059000, 0xa4fb6000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x100, 0xd97d3000, 0xd7730000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x108, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x10c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x128, 0xa7b5a000, 0xa558f000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x130, 0xda2d4000, 0xd7d09000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x138, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP
fm_hook_word xm5_pool15_mm0 + 0x13c, 0x00b01000, 0x005d9000, FM_PHASE_STARTUP

// xm5_pool_desc_mm0
fm_hook_word xm5_pool_desc_mm0 + 0x2a0, 0x00000007, 0x0000000b, FM_PHASE_STARTUP
fm_hook_word xm5_pool_desc_mm0 + 0x2c0, 0x0000000d, 0x00000010, FM_PHASE_STARTUP
fm_hook_word xm5_pool_desc_mm0 + 0x300, 0x00000007, 0x0000000c, FM_PHASE_STARTUP

// xm5_ccd_d5_fe
fm_hook_word xm5_ccd_d5_fe + 0x0, 0x00000040, 0x00000020, FM_PHASE_STARTUP
fm_hook_word xm5_ccd_d5_fe + 0x4, 0x00000002, 0x00000006, FM_PHASE_STARTUP

// xm5_ccd_d5_rflag
fm_hook_word xm5_ccd_d5_rflag + 0x0, 0x00008400, 0x00008401, FM_PHASE_STARTUP

// xm5_hevc_mode_table
fm_hook_word xm5_hevc_mode_table + 0x1bc, 0x00000001, 0x00000008, FM_PHASE_STARTUP
fm_hook_word xm5_hevc_mode_table + 0x1c0, 0x00000001, 0x00000000, FM_PHASE_STARTUP
fm_hook_word xm5_hevc_mode_table + 0x1c8, 0x00000400, 0x00000000, FM_PHASE_STARTUP
fm_hook_word xm5_hevc_mode_table + 0x1d0, 0x00000001, 0x00000009, FM_PHASE_STARTUP
fm_hook_word xm5_hevc_mode_table + 0x1d4, 0x00000002, 0x00000000, FM_PHASE_STARTUP
fm_hook_word xm5_hevc_mode_table + 0x1dc, 0x00000400, 0x00000000, FM_PHASE_STARTUP

// xm5_ccd_d5_desc
fm_hook_word xm5_ccd_d5_desc + 0x0, 0xa0000003, 0xa0010005, FM_PHASE_STARTUP
fm_hook_word xm5_ccd_d5_desc + 0x8, 0x00000001, 0x00000000, FM_PHASE_STARTUP
