/* xt2-441 (X-T2 4.41) target header for X-Processor Pro mod builds, force-included into every
 * unit (decomp/mods/targets/xt2-441.json "header"). It sets the switches of the shared libraries
 * where the X-T2 differs from the X-T20 defaults those sources carry. Static evidence unless a
 * line says otherwise.
 */
#ifndef XPP_TARGET_XT2_441_H
#define XPP_TARGET_XT2_441_H

#include "../include/xpp_focal_facts.h"

/* lib/films/live-preview: the X-Processor Pro color unit live view and stills read. */
#define XPP_LIVE_COLOR_BASE 0xfff47000u

/* lib/films/xt20: the profile's matrix scale bytes (step, on, own) sit at 0x9a..0x9c, two later
 * than the X-T20's 0x98..0x9a. film_matrix_row_read 0x156fad8 (321 instructions, the family twin
 * of the X-T20's 0x1519bc0) reads them there; the other profile and params bytes the film hooks
 * use are the X-T20's. Emulator: lib/films/xt20/tests/test_xt2_processing.py. */
#define XPP_FILM_PROFILE_SCALE_STEP 0x9a

/* Stock setting IDs shared XPP sources bind by ID (jpeg-max, noise-reduction, the stock-choice
 * rows, lib/films' film property): the X-T2's located UI_SETP_QUALITY, UI_SETP_NR and
 * UI_SETP_FILM_SIM (facts menu_setting_names), against the X-T20's 0x1ca, 0x1ae and 0x1d4. */
#define XPP_SETP_QUALITY 0x1f1
#define XPP_SETP_NR 0x1d1
#define XPP_SETP_FILM_SIM 0x1fc

/* lib/lifetime: the software-timer dispatcher 0xcdf968 (the X100F 2.12 0xcbc074 and X-T20 2.11
 * 0xcd3bb4 instruction for instruction) runs every timer callback on its own stack: mov r0, sp;
 * ldr r3, [pc, #0x188] (literal 0xcdfb04 = 0x01188000, the target symbol
 * software_timer_dispatch_stack_top); mov sp, r3; stmfd sp!, {r0}; callback blx r5 at 0xcdfa80
 * with sp = 0x1187ffc, 4 mod 8. Mod code built for AAPCS uses NEON stores with a :64 alignment
 * qualifier on stack locals; on the camera such a store takes an Alignment fault and stops the
 * `timer` thread, which also scans the keys: camera, 2026-11-15, cards F, E3 and D3 (CLARITY and
 * COLOR CHROME linked) booted with live view running and every button and the shutter dead.
 * lib/lifetime moves the literal 4 bytes down, so every callback starts 8-aligned at 0x1187ff8.
 * Audit of the RAM image after boot: 0xcdf974 is the literal's only PC-relative load; the value
 * 0x01188000 appears elsewhere only as the page-table entry at 0x89a20 (the guard page above the
 * stack); the only movw/movt pair into 0x1187000..0x1188010 is the stack paint base 0x1187000
 * (0xcdf594, 0x800 bytes), base-relative. */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x01188000u

/* custom-wb-shift: the X-T2's setting IDs (UI_SETP_WB, UI_SETP_WB_TUNING_R; the per-mode
 * tuning pairs keep the X-T20's order and B = R + 13, all 0x28 above the X-T20's), the
 * selected custom slot at ui_info + 0xee93 (0x121c733, read by custom_save 0x1543e20 as the
 * X-T20's 0x14f0eb0 reads ui_info + 0xbc56) and the mod's record bytes. The X-T2's default
 * custom records (0xf7f12c) are non-zero through record byte 0x7f, and a native C1 save on the
 * strict graph board writes only within it, so the mod's three bytes sit at record 0x91..0x95,
 * in the 0x100 bytes stock journals (0xbbc758: store 0xf44 + slot * 0x100, size 0x100). */
#define XPP_UI_SETP_WB 0x1cf
#define XPP_UI_SETP_WB_TUNING_R 0x218
#define XPP_CUSTOM_SLOT_SELECTED 0xee93
#define XPP_CUSTOM_WB_SLOT_MAGIC 0x95

/* lib/films/live-preview: the X-T2 has no live-parameter gate. The X-T20's 10-instruction wrapper
 * 0x1696484 (applies only while byte 0x1aa8665 is zero) has no X-T2 family member; the X-T2 twins of
 * its callers (0x1706fd8, 0x1707048) call the apply 0x17170e8 (the X-T20 0x16a6558's body) directly,
 * and that body starts with the same flag tests and no gate. live_parameters_apply_if_ready is that
 * apply on this body, and the service sees no suspension. */
#define XPP_LIVE_PARAMETERS_UNGATED 1

/* f-log (xpp/movie_menu.c): the X-T2's 9 stock MOVIE SETTING rows (recmenu_movie_table 0xee5ec8, rows
 * 0xec12e4 in the firmware image, stock order). Against the X-T20's 7 the X-T2 adds FULL HD HIGH SPEED
 * REC, PERIPHERAL LIGHT CORRECTION and FULL HD OUTPUT, has no MIC/REMOTE RELEASE, and its MOVIE AF
 * MODE, REC TRIGGER and MIC LEVEL rows have the keys 0x2c, 0x8d and 0x8c. */
#define XPP_MOVIE_MENU_ROWS(X) \
    X(0x05, recmenu_moviepixelsize_table) X(0x8a, recmenu_full_hd_highspeed_movie_table) \
    X(0x0b, recmenu_peripheral_illumination_correction_table) X(0x2c, recmenu_movieafmode_table) \
    X(0x08, recmenu_hdmi_table) X(0x09, recmenu_4kout_table) X(0x0a, recmenu_full_hd_out_table) \
    X(0x8d, recmenu_rec_trigger_table) X(0x8c, recmenu_mic_level_table)
#define XPP_MOVIE_MENU_STOCK_ROWS 9

/* lib/cardio (directory list): the media task's find-first and find-next request codes. The X-T2's
 * builders 0x964ed0 (41 instructions) and 0x96638c (31) are the X-T20's 0x9634bc and 0x964978
 * instruction for instruction (same 0x3c payload, same storage_media_queue and
 * storage_send_request_packet calls) except the code: 0x1377 and 0x1378 for the X-T20's 0x1370 and
 * 0x1371. The X-T2's other media builders are 7 above the X-T20's as well (0x136c -> 0x1373 at
 * 0x956870, 0x137a -> 0x1381 at 0x956d2c). With the X-T20 codes card-films' FUJIMOD\FILMS scan was
 * never answered and held the card queue, so FUJIMOD/SETTINGS.JSN was neither read nor saved
 * (strict graph board and camera, 2026-11-14). */
#define XPP_MEDIA_FIND_FIRST 0x1377
#define XPP_MEDIA_FIND_NEXT 0x1378

/* snap-focus (xpp/readback_hooks.c): the X-T2's lens service runs on task 0x40 (X-T20 0x41: 39 X-T2
 * `bl dispatch_current_task; cmp r0, #0x40` in the lens service, 30 X-T20 `cmp #0x41`). Its reply
 * buffer lens_driver_reply (0x1229148) is 0x44 bytes (lens_initialize_reply_state 0xd4e8ac; X-T20
 * 0x32), and lens_refresh_cached_state 0xd4eaf0 reads the X-T20 0xd3dba0's fields at these offsets.
 * +0x40 is new: copied to lens state +0xb1 beside the three reset bytes and cleared with them. There
 * is no separate zoom-position refresh (X-T20 0xd3cfe0): the only X-T2 reader of reply +0x14/+0/+1,
 * 0xd4f400, is the X-T20 0xd3e4dc instruction for instruction. */
#define XPP_LENS_TASK 0x40
#define XPP_LENS_REPLY_BYTES 0x44
#define XPP_LENS_REPLY_STATUS 0x00
#define XPP_LENS_REPLY_PROFILE 0x01
#define XPP_LENS_REPLY_BROAD_ERROR_1 0x0c
#define XPP_LENS_REPLY_FOCUS_ERROR 0x11
#define XPP_LENS_REPLY_BROAD_ERROR_2 0x13
#define XPP_LENS_REPLY_ZOOM_ERROR 0x14
#define XPP_LENS_REPLY_POLL_ERROR 0x2a
#define XPP_LENS_REPLY_BROAD_ERROR_3 0x2b
#define XPP_LENS_REPLY_RESET_PROFILE 0x3d
#define XPP_LENS_REPLY_RESET_FOCUS 0x3e
#define XPP_LENS_REPLY_RESET_IRIS 0x3f
#define XPP_LENS_REPLY_RESET_EXTRA 0x40
/* osd_element_shown's forced-result load, as on the X-T20. */
#define XPP_OSD_ELEMENT_FORCED_RESULT 0x3c

/* lib/hyperfocal/xpp and snap-focus graphics: OSD record and lens-execution snapshot offsets. The
 * record's aperture halfword is +0x316 (X-T20 +0x1da): X-T2 0x1502d78 reads it from 0x10c72dc after the
 * lens-execution byte +0xb56f gate, where X-T20 0x14b277c reads +0x1da from 0x109c230 after +0x83f1;
 * the record's neighbouring fields move by +0x13c..+0x13e (register-tracked reads through
 * osd_record_state). +0xb56f: 18 of 18 X-T20 +0x83f1 sites in equal-size twins. The snapshot's view
 * orientation is +0xc058 (X-T20 +0x8e88): 8 votes, and 0x24bae34 compares it with 0x2001 as X-T20
 * 0x23b7dd0 does. */
#define XPP_OSD_RECORD_F_NUMBER 0x316
#define XPP_LENS_EXECUTION_BO 0xb56f
#define XPP_OSD_SNAPSHOT_ORIENTATION 0xc058

/* snap-focus visibility hooks: osd_element_shown 0x2503e60 (X-T20 0x23f93c0) returns `mov r0, #1` at
 * +0x48c and `mov r0, r6` at +0x494 (X-T20 +0x4b4/+0x4bc), the targets of its +0x5c and +0x464 branches
 * as of the X-T20's +0x5c and +0x48c; +0x3c is unchanged. Element 3 is the X-T20's (settings 0x2f1/0x2d4
 * = X-T20 0x2b0/0x292 + 0x41, as every element). */
#define XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT 0x48c
#define XPP_OSD_ELEMENT_SETTING_RESULT 0x494
/* lib/still-passes/xpp (PR #742's X-T20 chain): the X-T2 shares the X-T20's 24 MP sensor, so the main
 * still's widths are the X-T20's (S 3:2 = 3008, L 3:2 = 6000 x 4000). On the X-T2 graph board a
 * CLARITY +3 still runs the chain on the L 3:2 plane at 0x80000000 (6000 x 4000, pitch 6000, bank 1,
 * mapped) on the `comp` task (priority 9, core 0): two walks, arena returned, nothing refused or
 * aborted (plans/xt2-still/still_emu.py, 2026-11-14). The X-T2 board's still is a flat grey frame
 * whatever the sensor picture, so the plane's byte order could not be measured there; it is the
 * X-T20's Y0 Y1 Cb Cr until a camera still shows otherwise. */
#define XPP_STILL_MIN_WIDTH 3008u
#define XPP_STILL_MAX_WIDTH 6000u
#define XPP_STILL_MAX_HEIGHT 4000u
#define XPP_STILL_MAX_PITCH 12288u
#define XPP_STILL_BANK0_LO 0x0u
#define XPP_STILL_BANK0_HI 0x0u
#define XPP_STILL_BANK1_LO 0x80000000u
#define XPP_STILL_BANK1_HI 0xc0000000u
#define XPP_PLANE_ORDER 0x03020100u
#define XPP_STILL_MODE_ALLOWED(mode) ((mode) == 3u)
/* lib/still-passes/xpp's shared layout, the X-T20's for the same 6000 x 4000 plane (xt20-211.h): HALATION at
 * 24-pixel cells needs 250 x 167 = 41,750 cells; four 83,520-byte planes plus three 384-column arrays.
 * CLARITY fits in planes 2-3, its scratch and LIGHT LEAKS reuse planes 0-1. */
#define XPP_ARENA_LOW 0u
#define XPP_ARENA_HIGH 0x28c80u
#define XPP_ARENA_HIGH_END 0x51900u
#define XPP_EFFECT_ARENA_BYTES 0x52b00u
#define XPP_HALATION_CELLS 41750u
#define XPP_HALATION_COLUMNS 384u
/* CLARITY's limits for the 6000 x 4000 L plane, as on the X-T20. */
#define X70_CLARITY_MAX_COLUMNS 188u
#define X70_CLARITY_MAX_ROWS 125u
#define X70_CLARITY_MAX_WIDTH 6000u
#define X70_CLARITY_MAX_HEIGHT 4000u
#define XPP_CLARITY_FRAME_WIDTH 6000u
#define XPP_STILL_TRACE 1
/* The still chain's REC scratch (lib/still-passes/xpp/cached_arena.c), 2 MiB as on the X-T20: HALATION
 * plus MIST FILTER alone exceed 1 MiB. Target symbol xpp_still_cached_arena = 0x05200000, inside the cached
 * block 0x051f0000..0x05950000 that kept its pattern on an X-T2 through shooting, movie, playback and RAW
 * CONVERSION (#2400; Inner WB-WA in the camera's L1 table). */
#define XPP_STILL_CACHED_ARENA_BYTES 0x200000u
/* The stock capture record, as on the X-T20 with the block from the drive byte on 0x38 bytes later
 * (X-T20 offsets in parentheses). Kind: the capture-preview resize worker reads it at 0x16bb9dc
 * (e5d83450 ldrb r3, [r8, #0x450]; cmp #0x19) and the flags word next (0x16bb9e8 e5982958, +0x958);
 * X-T20 0x164cb24 +0x418, +0x920. Drive: 0x16c7ae4 (e5d0344c, +0x44c, cmp #0xa jump table; +0x414).
 * COLOR: 0x167a5d8 (e5d53463, +0x463), the twin of the X-T20 reader 0x160d080 (+0x42b). Film:
 * 0x16c7bc8 and 0x16c911c (e5d03464, +0x464, sub #1, cmp #0x10 jump table), the X-T20's FilmMode
 * writer 0x165a710 (+0x42c). The frame halfword at +0x2c precedes the moved block; it is the
 * X-T20's value, with no stock reader located on either body. */
#define XPP_CAPTURE_KIND_OFFSET 0x450u
/* A normal still's kind byte is 0x22, the X-T20's 0x21: at the metadata writer's entry (still_write_metadata
 * 0x1674cb4) on the graph board, a FINE JPEG in REC carries 0x22 in two consecutive shots (2026-12-17; #2400 saw
 * the same on 2026-12-02), and the resize worker 0x16bb088 tests one more kind than its X-T20 twin (cmp r3,
 * #0x20 at 0x16bb148), so the kinds from 0x20 up moved by one. */
#define XPP_CAPTURE_KIND_NORMAL 0x22u
#define XPP_CAPTURE_FLAGS_OFFSET 0x958u
#define XPP_STILL_CAPTURE_DRIVE_OFFSET 0x44c
#define XPP_STILL_CAPTURE_COLOR_OFFSET 0x463
#define XPP_STILL_CAPTURE_FILM_OFFSET 0x464
#define XPP_STILL_CAPTURE_FRAME_OFFSET 0x2c
/* Film bracketing: the stock capture film getter 0xc28bac compares film_bracket_drive_event
 * (0xc1afb4) with 0x5035 (movw r3, #0x5035), as the X-T20's 0xc1f3c8 does; the drive events are
 * 0x5034 and 0x5035 on both bodies. */
#define XPP_STILL_FILM_BRACKET_DRIVE_FIRST 0x5034u
/* The X-T20's still chain, switched on as there (xt20-211.h): the
 * shared preview resize, the processing record, RAW CONVERSION and native MakerNote calls. */
#define XPP_STILL_SHARED_RESIZE 1
#define XPP_STILL_PROCESSING_RECORD 1
#define XPP_STILL_RAW_CONVERSION 1
#define XPP_MAKERNOTE_NATIVE_ABI 1
/* The stock IMAGE SIZE width and height tables 0xf8acbc and 0xf8aedc are word for word the X-T20's
 * 0xf616d0 and 0xf61ffc (M 1:1 2832 x 2832, S 1:1 2000 x 2000). */
#define XPP_STILL_SQUARE_SIZES 2832u, 2000u
/* Single frame is drive kind 0: the drive byte's reader 0x16c7ae4 tests kinds 1..11 (sub #1, cmp #0xa)
 * and leaves 0 to its default, as on the X-T20, which keeps only single frame on the early pass. */
#define XPP_STILL_DRIVE_SINGLE 0u
#define XPP_STILL_EARLY_DRIVES {XPP_STILL_DRIVE_SINGLE}
/* GRAIN EFFECT: the I.Q. row key 0xce (I.Q. table 0xeb53bc keys 0x40 0x42 0xcd 0x1b 0xce for IMAGE SIZE,
 * IMAGE QUALITY, RAW RECORDING, FILM SIMULATION, GRAIN EFFECT; X-T20 0xc9). */
#define XPP_GRAIN_ROW_KEY 0xce
/* The row MONOCHROMATIC COLOR follows. The X-T20's value 0xc8 is its I.Q. table's RAW RECORDING row (the
 * table 0xea38e4 lists 0x3d 0x3f 0xc8 0x18 0xc9 for IMAGE SIZE, IMAGE QUALITY, RAW RECORDING, FILM
 * SIMULATION, GRAIN EFFECT), despite the name; this is the X-T2's RAW RECORDING row 0xcd, so the row sits
 * where it does on the X-T20. */
#define XPP_FILM_SIMULATION_ROW_KEY 0xcdu
/* RAW CONVERSION (PLAY_RAWDEVELOP table 0xeb0f18; X-T20 0xeadc98): the same keys in the same order on both
 * bodies; key 2 opens the film table 0xedc518 and key 3 the GRAIN table 0xe9f6e4, after which the effects
 * rows sit, as on the X-T20. */
#define XPP_RAW_CONVERSION_FILM_SIMULATION_ROW_KEY 3u
/* The X-T20's effect menus: grouped pages with stock-style choices, native per-value captions, and a
 * still chain that leases its scratch on capture. */
#define XPP_DATE_STAMP_GROUPED_MENU 1
#define XPP_MENU_DRAW_LABEL 1
/* tone-curve/xpp as on the X-T20: the full-screen editor, Q choices, the REC parameter request after a
 * change (target symbol rec_setparam), and the I.Q. rows it greys or relabels: HIGHLIGHT TONE 0x20,
 * SHADOW TONE 0x21 and DYNAMIC RANGE 0x1c (I.Q. table 0xeb53bc by caption; X-T20 0x1d, 0x1e, 0x19). The
 * stock HIGHLIGHT and SHADOW tables list +4..-2 on both bodies. */
#define XPP_TONE_CURVE_SCREEN 1
#define XPP_TONE_CURVE_QUICK 1
#define XPP_TONE_CURVE_REC_SETPARAM 1
#define XPP_TONE_CURVE_MIN (-2)
#define XPP_TONE_CURVE_MAX 4
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x20
#define XPP_TONE_CURVE_ROW_SHADOW 0x21
#define XPP_TONE_ROW_DRANGE 0x1c
/* The selected film byte tone-effects reads for MONOCHROMATIC COLOR: the settings getter's UI_SETP_FILM_SIM case
 * (dispatch 0xbeb9bc, setting 0x1fc -> 0xbeec4c) loads movw/movt 0x119287c, mla with the bank stride 0x1724 and
 * ldrb r0, [r3, #0x11f] (0xbeec9c), as the X-T20's case for 0x1d4 loads 0x114c36c, 0x1728, +0x124 (0xbe7b38).
 * The film conversion table 0xe8bbb4 is word for word the X-T20's 0xe76808, so the codes are the X-T20's:
 * MONOCHROME 7..10, ACROS 14..17. */
#define XPP_FILM_SIMS_BANK0 0x119287cu
#define XPP_TONE_FILM_OFFSET 0x11fu
/* CLARITY's row follows SHARPNESS, whose I.Q. row key is 0x1f on the X-T2 (the X-T20's 28 is the
 * X-T2's DYNAMIC RANGE). Graph board, I.Q. page (table 0xeb53bc): keys 0x40 0x42 0xcd 0x1b 0xce 0x1c
 * 0x22 0x20 0x21 0x3 0x1f 0x23 ... for IMAGE SIZE, IMAGE QUALITY, RAW RECORDING, FILM SIMULATION,
 * GRAIN EFFECT, DYNAMIC RANGE, WHITE BALANCE, HIGHLIGHT TONE, SHADOW TONE, COLOR, SHARPNESS, NOISE
 * REDUCTION; the catalog binds FILM_SIM 508 to row key 27, DR 520 to 28, WB 463 to 34. */
#define XPP_IQ_SHARPNESS_KEY 0x1f
/* COLOR CHROME's rows follow GRAIN EFFECT, I.Q. row key 0xce on the X-T2 (the same page's row 4; the
 * catalog binds GRAIN EFFECT setting 42 to row key 206); the X-T20's is 0xc9. */
#define XPP_IQ_GRAIN_EFFECT_KEY 0xceu

/* lib/menu/xpp capacity and reserved identities: the X-T20's (xt20-211.h), collision-free on the X-T2 4.41
 * (menu_layout.capacity and menu_layout.iq_pages.reserved_ids evidence). From #2400. */
#define XPP_MENU_CAPACITY_CHECK 1
#define XPP_MENU_PAGES_MAX 27
#define XPP_MENU_VALUE_POOL 1344
#define XPP_MENU_PAGE_LAYOUTS_MAX 27
#define XPP_MENU_PAGE_ROWS 48
#define XPP_MENU_ENTRY_PROPERTY 0x7101
#define XPP_MENU_ENTRY_QUICK_ID 0x7220
#define XPP_MENU_ENTRY_SETUP_ID 0x7221
#define XPP_MENU_ENTRY_KEY 0xfe
#define XPP_MENU_ENTRY_ITEM 0x7400
#define XPP_MENU_PAGE_ID 0x7600
#define XPP_MENU_PAGE_PLACEHOLDER_ID 0x7640
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7700
#define XPP_MENU_PLACEHOLDER_ITEM 0x7500
#define XPP_MENU_PLACEHOLDER_PROPERTY 0x77ff
/* X-T20 stock-menu engine (lib/menu/xpp FM_XT20_STOCK_MENU with I.Q. pages): the X-T2 4.41 counterparts
 * of the X-T20's xt20-211.h facts, from #1816/#2400 (KaramelliSundae, Mobotto). */
#define FM_XT20_STOCK_MENU 1
#define XPP_MENU_IQ_PAGES 1
#define XPP_MENU_LAYOUT 1
/* UI_SETP_OSD_FRAME (X-T20 0xf1): the X-T2 SCREEN SET-UP list 0xea78d8 row 8 points at
 * setup_osd_frame_table 0xeac9ec, whose setting is 0x112 (FRAMING GUIDELINE). */
#define XPP_SETP_OSD_FRAME 0x112u
/* FRAMING GUIDELINE value icons: setup_osd_frame_table 0xeac9ec's resource records at 0xe94d34 give
 * 0xff000744 (GRID 9), 0xff000745 (GRID 24) and 0xff000746 (HD FRAMING), the X-T20's 0x5d5..0x5d7 artwork. */
#define XPP_SCREEN_FRAMING_FIRST_ICON 0xff000744u
#define XPP_SCREEN_FRAMING_LAST_ICON 0xff000746u
/* MY MENU: the X-T20 adapter (lib/menu/xpp/xt20-211/my_menu.c) with the X-T2 4.41 numbering. Read from the X-T2 image
 * 2026-12-02: tab table 0xf9b954 id 53, rows 0x111..0x120; ADD ITEMS 0xeae600 rows 0x10b..0x110, group tables ids
 * 548..553 with 18/16/9/6/9/7 rows (REC lost one, MOVIE gained three); SETUP's SHOW list 0xe959e8 id 681 (17 rows);
 * RANK 0xf9b9c4 id 449, REMOVE 0xf9c048 id 450; my_menu_stock_count 0x13dc328 loops properties 0x1b0..0x1bf;
 * facts.json UI_SETP_MYMENU_REGISTER 429, UI_SETP_MYMENU 431, UI_SETP_MYMENU_SELECT1 432. ITEM_NONE: the stock
 * default block 0xf980d2 is 00 + sixteen 0x47, row 86 of the selector list (as 0x49 is row 82 = 0x52 on the X-T20). */
#define XPP_MY_MENU_KEY 53
#define XPP_MY_MENU_SELECT_FIRST 432
#define XPP_MY_MENU_SLOT_FIRST 0x111
#define XPP_MY_MENU_ITEM_NONE 0x56
#define XPP_MY_MENU_ADD_SETUP_SHOW_ID 681
#define XPP_MY_MENU_ADD_REC_STOCK_ROWS 9
#define XPP_MY_MENU_ADD_MOVIE_STOCK_ROWS 9
/* MY MENU for lib/menu/xpp/my_menu.c, read from the X-T2 4.41 image: ADD ITEMS 0xeae600 has six group tables
 * (ids 548..553) with 18/16/9/6/9/7 rows (X-T20 0xeac918: 18/16/10/6/6/7); MY MENU SETTING 0xec9744 (id 328,
 * property 0x1ac = UI_SETP_MYMENU_SET) has children ADD ITEMS (id 448), RANK ITEMS (id 449) and REMOVE ITEMS
 * (id 450), the X-T20's 424/425/426; RANK and REMOVE use property 0x1af = UI_SETP_MYMENU (X-T20 0x18c). The
 * sixteen slots are UI_SETP_MYMENU_SELECT1..16 (432..447). UI_SETP_MYMENU_REGISTER is 429 (X-T20 394). */
#define XPP_MY_MENU_CAPACITY 16u
#define XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS 18u
#define XPP_MY_MENU_ADD_FOCUS_STOCK_ROWS 16u
#define XPP_MY_MENU_ADD_FLASH_STOCK_ROWS 6u
#define XPP_MY_MENU_ADD_SETUP_STOCK_ROWS 7u
/* Engine bounds, as on the X-T20 (xt20-211.h). */
#define XPP_MY_MENU_ADD_MAX_ROWS 225u
#define XPP_MY_MENU_RANK_KEY 449u
#define XPP_MY_MENU_REMOVE_KEY 450u
#define XPP_MY_MENU_POSITION_PROPERTY 429u
#define XPP_MY_MENU_EDIT_PROPERTY 431u
#define XPP_MY_MENU_RAIL_MAX_ROWS 16u
#define XPP_MY_MENU_PARENT_MAX_ROWS 64u
#define XPP_FOCAL_MENU_MAX_ROWS 225u
/* Stock REC menu UI modes, as xpp_menu_context.h uses on every XPP body. */
#define XPP_UI_MODE_REC 3u
#define XPP_UI_MODE_PLAY 4u
#define XPP_UI_MODE_SETUP_REC 5u
#define XPP_UI_MODE_SETUP_PLAY 6u
/* Stock key events, by debug-key name (fujimod/catalog/firmware/xt2/4.41/control-ids.generated.json; the
 * X-T2 binding-actions agree for UP 2, DOWN 3, LEFT 4, RIGHT 5, Q 42, Fn1 32, AE-L 0x2023 and AF-L 0x2024). */
#define XPP_KEY_EXE_M 1u
#define XPP_KEY_UP 2u
#define XPP_KEY_DOWN 3u
#define XPP_KEY_LEFT 4u
#define XPP_KEY_RIGHT 5u
#define XPP_KEY_POWER 6u
#define XPP_KEY_S1 7u
#define XPP_KEY_S2 8u
#define XPP_KEY_DISP_B 9u
#define XPP_KEY_K_PLAY 10u
#define XPP_KEY_CMD_PUSH 35u
#define XPP_KEY_CMD_LEFT 0x24u
#define XPP_KEY_CMD_RIGHT 0x25u
#define XPP_KEY_K_Q 42u
#define XPP_KEY_CMD2_L 0x3cu
#define XPP_KEY_CMD2_R 0x3du
#define XPP_KEY_CMD2_PUSH 0x201fu
#define XPP_KEY_AE_LOCK 0x2023u
#define XPP_KEY_AF_LOCK 0x2024u
#define XPP_KEY_FN1 32u
#define XPP_KEY_DELETE 0x203bu
#define XPP_MENU_SETUP_POPUP 0x349
#define XPP_SETP_PIXEL 0x1ec
/* aspect-ratio's IMAGE SIZE integration: the I.Q. row key of IMAGE SIZE (0xeb3d5c {0x40, recmenu_pixel_table
 * 0xebaa24}; X-T20 0xea1ca0 {0x3d}) and the Fn chooser records' title message (fn_pixel_resources 0xe9ef98 word 0
 * 0x4c9; X-T20 0x46e). */
#define XPP_IMAGE_SIZE_IQ_KEY 0x40
#define XPP_IMAGE_SIZE_FN_TITLE 0x4c9
/* The OSDOFFNOERR primary screen: ui_request_uilib's message-0x502 case loads 0x13e (0x15cbe6c e300513e; X-T20
 * 0x1570fcc e300514b) and ORs 0x4000. */
#define XPP_SCREEN_OSD_OFF 0x413e
/* Stock setting IDs, by name: facts.menu_setting_names of firmware/x-t2/4.41/facts.json (UI_SETP_* name ->
 * ID, located from the X-T2 4.41 image) against the X-T20 2.11's same names (firmware/xt20/2.11/facts.json),
 * whose values xt20-211.h uses. UI_SETP_GRAIN and UI_SETP_CUSTOM_SET_CALL keep their X-T20 IDs; the others
 * moved. */
#define XPP_SETP_GRAIN 0x2a            /* UI_SETP_GRAIN */
#define XPP_SETP_ISO 0x264             /* UI_SETP_ISO (X-T20 0x220) */
#define XPP_SETP_EXIF_ISO 0x3a3        /* UI_SETP_EXIF_ISO (X-T20 0x355) */
#define XPP_SETP_CUSTOM_SELECT 0x26    /* UI_SETP_CUSTOM_SET_CALL */
#define XPP_SETP_WB 0x1cf              /* UI_SETP_WB (X-T20 0x1ac) */
#define XPP_SETP_KELVIN 0x1d0          /* UI_SETP_WB_KELVIN (X-T20 0x1ad) */
#define XPP_SETP_WB_RED 0x218          /* UI_SETP_WB_TUNING_R (X-T20 0x1f0) */
#define XPP_SETP_WB_BLUE 0x225         /* UI_SETP_WB_TUNING_B (X-T20 0x1fd) */
#define XPP_SETP_COLOR 0x213           /* UI_SETP_STILLCOLOR (X-T20 0x1eb) */
#define XPP_SETP_SHARPNESS 0x214       /* UI_SETP_SHARPNESS (X-T20 0x1ec) */
#define XPP_SETP_AUTO3_BASE 0x27e      /* UI_SETP_ISOAUTO3_SET_BASE_PSAM (X-T20 0x239) */
#define XPP_SETP_AUTO3_MAX 0x28b       /* UI_SETP_ISOAUTO3_SET_MAX_PSAM (X-T20 0x246) */
#define XPP_SETP_AUTO3_SHUTTER 0x298   /* UI_SETP_ISOAUTO3_SET_LOWSPD_SHUT_PSAM (X-T20 0x253) */
#define XPP_SETP_HIGHLIGHT 0x215       /* UI_SETP_HIGHLIGHT (X-T20 0x1ed) */
#define XPP_SETP_SHADOW 0x216          /* UI_SETP_SHADOW (X-T20 0x1ee) */
#define XPP_SETP_DRANGE 0x208          /* UI_SETP_DRANGE (X-T20 0x1e0) */
/* The X-T20 2.11's native stock-menu integration (FM_XT20_STOCK_MENU: stock-feel Q/Fn icons, native value
 * captions, row grey/hide/relabel, mod Fn/Q assignment persistence). The X-T2 4.41 runs the same menu engine
 * generation: lib/menu/xpp's FM_XT20_STOCK_MENU code reads only target facts (no X-T20 constants), and every
 * fact it needs is declared here or in xt2-441.json for the X-T2. Native I.Q. pages (XPP_MENU_IQ_PAGES): the X-T20's
 * navigation facts (xt20-iq-pages.md) ported to xt2-441.json menu_layout.iq_pages (56 sites byte-checked 2026-11-29). */
#define XPP_MENU_ROW_GREY 1
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_RELABEL 1
/* tone-curve, tone-steps, d-range-priority, film-grain and recipes rows. I.Q. list keys on the X-T2 4.41
 * (graph-board I.Q. page, table 0xeb53bc, 2026-11-15, and quick_selectable_rows 0xedb918): FILM SIMULATION
 * 0x1b, GRAIN EFFECT 0xce, DYNAMIC RANGE 0x1c, HIGHLIGHT TONE 0x20, SHADOW TONE 0x21 (X-T20 0x18, 0xc9, 0x19,
 * 0x1d, 0x1e). Q menu (quick_menu_item_rows 0xe95da0, 27 rows; X-T20 0xeabc68, 29 rows): HIGHLIGHT/SHADOW
 * choices 8/9 keep their places and values (only choice enums above 0x14 moved), NONE is the last row 0x24
 * (X-T20 0x23); the last selectable item is 0x68 (X-T20 0x66). HIGHLIGHT/SHADOW conversion tables run -2..+4
 * as on the X-T20 (16-byte records, 7 keys). EDIT/SAVE CUSTOM SETTING's I.Q. row key is 0x63 (X-T20 0x61).
 * Located by a DeepSeek v4.1-flash job (plans/ds/tone-rows.json) and re-read here (plans/ds/verify.py). */
#define XPP_Q_CHOICE_HIGHLIGHT 8u
#define XPP_Q_CHOICE_SHADOW 9u
#define XPP_Q_CHOICE_NONE 36u
#define XPP_Q_ITEM_NONE 0x68u
/* lib/menu/xpp native Fn keys, call sites, footer texts, icons and SET-UP/SCREEN/SHOOTING keys (menu-engine job; Fn table 0xe746b8, footer object 0x28211bc and SHOOTING list 0xe9c41c also re-read by hand). Ported from the X-T20 2.11 (xt20-211.h); each value was located in the X-T2 4.41 image and
 * its evidence re-read from the image (plans/ds/verify.py). */
/* XPP_MENU_FN_KEYS: X-T20 {0x20, 2, 4, 5, 3, 0x2023, 0x2024, 0x2025}: Found the X-T2 twin of the native Fn-slot lookup (0xb536ac scans the slot/key table at 0xe746b8 with terminator slot 9) and read its nine slot-ordered keys (X-T2 0x00e746b8 data word; 0x00e746bc data word). */
#define XPP_MENU_FN_KEYS {0x20, 0x2034, 2, 4, 5, 3, 0x2023, 0x2024, 0x23}
/* XPP_FN_ASSIGN_TITLE_TYPE: X-T20 9u: Read the object type byte of the X-T2 title object drawn by the matching call (X-T2 0x0279be9c data word; 0x025111b8 bl #0x24b9ffc). */
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
/* XPP_ASSIGN_PAGE_FIRST_ICON: X-T20 0xff000023u: The X-T2 Fn renderer 0x25106c8 draws page sprites 0xff000023..0xff000033 at (530,15), the same IDs as X-T20; catalog 0x23 is the identical 60x30 digit-1 artwork on both bodies (X-T2 0x0279b804 data word; 0x02510cfc bl #0x24b9ffc). */
#define XPP_ASSIGN_PAGE_FIRST_ICON 0xff000023u
/* XPP_ASSIGN_SLASH_ICON: X-T20 0xff000017u: The X-T2 catalog keeps the same digit/slash set; resource 0x17 is the 14x30 slash glyph and a stock page object uses it at 0x2795594 (X-T2 0x02795594 data word; 0x0279559c data word). */
#define XPP_ASSIGN_SLASH_ICON 0xff000017u
/* XPP_ASSIGN_ZERO_ICON: X-T20 0xff000001u: The X-T2 catalog's zero glyph is still resource 0x1 (14x30), used by stock as a type-7 digit object (X-T2 0x02794e5c data word; 0x02794e64 data word). */
#define XPP_ASSIGN_ZERO_ICON 0xff000001u
/* XPP_MENU_OPEN_LOOKUP_RETURN: X-T20 0x138ed54u: The X-T2 twin of X-T20 menu-open 0x138ebbc sets the menu_node open byte and calls menu_table_by_key 0xbf6014; the BL at 0x13ded84 returns to 0x13ded88 (X-T2 0x013ded84 bl #0xbf6014; 0x013ded88 str r0, [r4]). */
#define XPP_MENU_OPEN_LOOKUP_RETURN 0x13ded88u
/* XPP_FOOTER_TEXT_CALLER: X-T20 0x246c730u: Found the X-T2 twin of X-T20 footer draw 0x246c708 at 0x25942dc: it draws the same two objects at +0 and +0x54 (BACK icon 0xff0000d3 matches X-T20 0xff0000f7). The first osd_line_object_draw BL is at 0x2594300, returning to 0x2594304 (X-T2 0x025942ec movw r4, #0x11bc; 0x025942f0 movt r4, #0x282). */
#define XPP_FOOTER_TEXT_CALLER 0x2594304u
/* XPP_FOOTER_TEXT_TYPE: X-T20 9: Read the footer object's type byte (X-T2 0x028211c8 data word; 0x02594300 bl #0x24b9ffc). */
#define XPP_FOOTER_TEXT_TYPE 9
/* XPP_FOOTER_EXIT_TEXT: X-T20 0x94eu: The X-T2 footer object 0x28211bc carries text message id 0x9a4. Parallel footer-hint objects map X-T20 0x94e (documented EXIT) to X-T2 0x9a4 with identical object layout and neighbours (X-T2 0x028211c0 data word; 0x02815e40 data word). */
#define XPP_FOOTER_EXIT_TEXT 0x9a4u
/* XPP_FOOTER_BACK_TEXT: X-T20 0x467u: X-T20 0x467 is the BACK caption (xt20-iq-pages.md). The X-T2 footer-hint object lists align one-for-one (0x94c->0x9a2, 0x94d->0x9a3, 0x94e->0x9a4, 0x94f->0x9a5); the object immediately before 0x94c is 0x467 on X-T20 and 0x4c2 on X-T2, so 0x4c2 is BACK (X-T2 0x02815c48 data word; 0x02815c9c data word). */
#define XPP_FOOTER_BACK_TEXT 0x4c2u
/* fn_overview_assignment_objects: 0x54-byte objects per Fn button (three states, then a stock fallback draw). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 4u
/* XPP_MENU_SETUP_ROOT_POPUP: X-T20 0x333: X-T2 SET-UP root table 0xeadeec has menu id 0x34; its section tables keep the stock class-3 popup ids (SAVE DATA SET-UP 0xee8314 is 0x349), so the root popup is (0x349 & 0xff00) | 0x34 = 0x334 (X-T2 0x00eadeec data word; 0x00ee8314 data word). */
#define XPP_MENU_SETUP_ROOT_POPUP 0x334
/* XPP_SCREEN_FRAMING_GUIDELINE_KEY: X-T20 0xe6u: X-T2 SCREEN SET-UP list 0xea78d8 row index 8 keys 0xec and points at 0xeac9ec, whose setting is 0x112 = UI_SETP_OSD_FRAME (FRAMING GUIDELINE) (X-T2 0x00ea78d8 data word; 0x00ec905c data word). */
#define XPP_SCREEN_FRAMING_GUIDELINE_KEY 0xecu
/* XPP_SHOOTING_MOUNT_ADAPTOR_KEY: X-T20 0x0bu: X-T2 SHOOTING SETTING list 0xeac568 row index 7 keys 0x0d and points at 0xebce18, the same table-id-226 six-lens mount-adaptor table as X-T20's row key 0x0b (X-T2 0x00e9c454 data word; 0x00e9c458 data word). */
#define XPP_SHOOTING_MOUNT_ADAPTOR_KEY 0x0du
/* XPP_ASSIGN_D_RANGE_ICON: X-T20 0xff00061fu: X-T2 48-byte Q badge records at 0xebe4d0 and 0xebe590 carry 0xff000785 and 0xff000789, the byte-identical D-Rng/Color artwork of X-T20 0x61f/0x623, at the same 0xc0 record spacing (X-T2 0x00ebe4d4 data word; 0x00ebe594 data word). */
#define XPP_ASSIGN_D_RANGE_ICON 0xff000785u
/* XPP_ASSIGN_COLOR_ICON: X-T20 0xff000623u: X-T2 badge record 0xebe590 word 1 is 0xff000789; its catalog artwork is byte-identical to X-T20 0x623 (Color) (X-T2 0x00ebe594 data word; 0x033d4fc data word). */
#define XPP_ASSIGN_COLOR_ICON 0xff000789u
/* lib/menu/xpp dynamic pages (recipes, film-editor): the X-T20's switches and sizes. Their fixed
 * IDs 0x7800..0x7eff (menu_entries.c DYN_*) meet no X-T2 stock row key, table ID or setting (menu_tree:
 * max key 0x153, table ID 0x2b0, setting 0x41e). */
/* 20 pages / 400 rows (2026-11-30): the 44-mod card declares 16 pages and 330 rows (recipes 12 pages, 305 rows;
 * disposable 2 / 7; film-editor 2 / 18; emulator read of every page's capacity, plans/tools/dyn_demand.py). At 320 the
 * engine's dyn_prepare set STATUS_TOO_MANY and refused every mod menu row on the card. Bounds kept by menu_entries.c's
 * static asserts: keys 0x7800 + 400 <= 0x7a00, properties 0x7a00 + 400 <= 0x7c00, table IDs 0x7c00 + 20 <= 0x7c80,
 * value IDs 0x7c80 + 400 <= 0x7f00. */
/* 32 pages / 480 rows with #1860's FILM EFFECTS dynamic pages (XPP_MENU_ORDER_DYNAMIC_EFFECTS below): keys 0x7800 + 480
 * <= 0x7a00, properties 0x7a00 + 480 <= 0x7c00, table IDs 0x7c00 + 32 <= 0x7c80, value IDs 0x7c80 + 480 <= 0x7f00. */
#define XPP_MENU_DYNAMIC_PAGES_MAX 32
#define XPP_MENU_DYNAMIC_ROWS_MAX 480
#define XPP_MENU_DYNAMIC_VALUE_ID 0x7c80
#define XPP_MENU_ASSIGN_PERSIST 1
/* MENU THEME (menu-theme/xpp): the X-T2 4.41 menu draw sites, art and light tables. Located by a DeepSeek
 * v4.1-flash job from the X-T20 2.11 spans (plans/ds/menu-theme.json: 46 quoted words re-read, every span starts
 * at the return address of a BL/BLX). Art: background 640x480 0xff000070 (X-T20 0xff00008e), row arrows
 * 0xff000082 (X-T20 0xff0000a7), popup panel 0xff000052 (X-T20 0xff000050), sub-list backdrop 0xff00004c (same).
 * Light table IDs shift by one (the X-T2 menu tree has one more root before the tab group: tabs are nodes 47..54
 * where the X-T20's are 46..53); the I.Q. panels are 0xb9 and 0xca. The X-T20 popup constructor 0x246f5bc is
 * split on the X-T2 into 0x2598914 (text), 0x259b304 (bands/arrows), 0x2599500 (value icons) and 0x259d5ec
 * (values). Text objects are type 18 on the X-T2 (X-T20 16); theme_xpp.c does not test text types. */
#define XPP_MENU_THEME_BACKGROUND_ART 0xff000070u
#define XPP_MENU_THEME_ARROW_ICON 0xff000082u
#define XPP_MENU_THEME_POPUP_ART 0xff000052u
#define XPP_MENU_THEME_SUBLIST_ART 0xff00004cu
#define XPP_MENU_THEME_SUBLIST_KIND 3
#define XPP_MENU_THEME_LIGHT_TABLE_IDS {0, 1, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0xb9, 0xca}
#define XPP_MENU_THEME_SPANS \
    {0x251b868, 0x251bb0d, TITLE}, \
    {0x251bb14, 0x251bb15, BACKGROUND}, \
    {0x251bcdc, 0x251bcdd, POPUP_PANEL}, \
    {0x251bd10, 0x251c231, LABEL}, \
    {0x251c298, 0x251d82d, VALUE}, \
    {0x251d864, 0x251d9ed, ARROW}, \
    {0x2594304, 0x2594315, FOOTER}, \
    {0x2598b9c, 0x25993fd, POPUP_TEXT}, \
    {0x259c758, 0x259c759, BAND}, \
    {0x259d9e8, 0x259ec91, POPUP_TEXT}, \
    {0x259d3f8, 0x259d3f9, BAND}, \
    {0x25a61b4, 0x25a61b5, BAND}, \
    {0x25a66d8, 0x25a66d9, POPUP_TEXT}, \
    {0x25a8cd4, 0x25a8cd5, BAND}, \
    {0x25ad918, 0x25adf7d, LABEL}, \
    {0x25b16d4, 0x25b2065, VALUE}, \
    {0x2514dd8, 0x2514dd9, TITLE}, \
    {0x2515bb8, 0x2515bb9, POPUP_PANEL}, \
    {0x251421c, 0x2514481, PAGE_NUMBER|LIGHT_ONLY}, \
    {0x25144b4, 0x2514da9, SUBLIST_TITLE|LIGHT_ONLY}, \
    {0x25153fc, 0x25153fd, SUBLIST_BACKGROUND|LIGHT_ONLY}, \
    {0x2589420, 0x2589421, FOOTER|LIGHT_ONLY}, \
    {0x2589610, 0x2589611, FOOTER|LIGHT_ONLY}, \
    {0x259c804, 0x259cb61, BAND|LIGHT_ONLY}, \
    {0x259ac14, 0x259b2f9, POPUP_TEXT|LIGHT_ONLY}, \
    {0x259cba8, 0x259ceed, ARROW|LIGHT_ONLY}, \
    {0x25a65ac, 0x25a78fd, POPUP_TEXT|LIGHT_ONLY}, \
    {0x25a8c48, 0x25a9885, BAND|LIGHT_ONLY}, \
    {0x25adfd8, 0x25ae221, ARROW|LIGHT_ONLY}
#define XPP_MENU_THEME_CALLERS_VERIFIED 1
/* REC-menu state (audit.rec_menu_status 0xffe798), recipes on the native I.Q. tables with card files and card
 * films, and ASPECT RATIO's native Fn/Q entries through lib/shape-state: the X-T20's switches. */
/* The I.Q. list is menu 0x2f on this body (word 0 of recmenu_image_table 0xeb53bc; X-T20 0x2e). lib/menu's
 * dynamic pages are tables of that menu. menu_complete_operation 0x153dcdc leaves the menu
 * for REC only for the menu keys of its switch: 0x2f goes to 0x153e100, 0x2e to its default 0x153f078. With 0x2e a
 * half-press on a dynamic page closed the node and left a list without labels on the screen (emulator, 2026-12-22;
 * disposable/walkthroughs/bodies/xt2_film_camera.py). */
#define XPP_MENU_IQ 0x2f
#define XPP_MENU_REC_MENU_OPEN 1
/* From #1860 (Mobotto, camera-tested X-T2 ports): settings its X-T2 sources read. */
/* lib/menu/xpp post.c: keys are due on the SET UP tab too (ui mode SETUP_REC/SETUP_PLAY with menu_open), where
 * FocalUI's hand-off walks (emulator 2026-11-21). */
#define XPP_MENU_POST_IN_SETUP 1
/* focalized-ui/xpp/mode_switch.c: what stock's tab-list handler 0x0146c924 checks before it leaves REC. */
#define XPP_FOCAL_DIRECT_MODE_SWITCH 1
#define XPP_MODE_SWITCH_RECORD_PARAMETER 0x60u
#define XPP_MODE_SWITCH_SHOT_CATEGORIES {0x20d0000u, 0x2030000u}
#define XPP_MODE_SWITCH_SHOOTING_MENU 5u
#define XPP_MODE_SWITCH_SETUP_MENU 7u

/* lib/camera-state/xpp (NOTES.md there; from #2400): instruction hooks after the stock stores of ui_mode and of
 * the record transition halfword ui_record_transition 0x1c2c450 (state vector 0x1c2c420 + machine 24 * 2;
 * X-T20 0x1bb053c + 0x30). Every X-T2 store of the halfword is listed (an image scan for movw/movt
 * 0x1c2c420 + strh [rX,#0x30] finds nine; the X-T20 has thirteen): the first writer 0x141c120 stores 1
 * and 2 where the X-T20 0x13cb5e4 stores 1/2/3/1/3, so actions 2-4 and 17 have no X-T2 site and stay
 * undefined (hooks.S skips them). Reset 0x140f940 clears the 117 states as X-T20 0x13beb20 and returns
 * once, at 0x140fd98. The dispatcher store 0x13dfff0 (strh r3,[r2,r4], r4 = index * 2) is the X-T20
 * 0x13902e8 instruction for instruction. The UI task is 1: the only `bl dispatch_current_task; cmp r0,#1`
 * on either body is the same instruction of twin functions (X-T20 0x150ecbc, X-T2 0x156436c). Every
 * displaced word re-read from the X-T2 image. */
#define FM_CAMERA_UI_TASK 1
#define FM_CAMERA_MODE_SET_WORD 0xe8bd8818
#define FM_CAMERA_MODE_COMMIT_WORD 0xe3a06000
#define FM_CAMERA_MODE_INITIALIZE_WORD 0xe3a04000
#define FM_CAMERA_MODE_RECOVERY_WORD 0xe3a00004
#define FM_CAMERA_TRANSITION_RESET_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_0_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_1_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_PREPARE_WORD 0xe30d38a0
#define FM_CAMERA_TRANSITION_PREPARE_ALT_WORD 0xe30d48a0
#define FM_CAMERA_TRANSITION_ACTION_14_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_16_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_18_BRANCH_WORD 0xea000007
#define FM_CAMERA_TRANSITION_ACTION_18_CALL_WORD 0xeb0316b8
#define FM_CAMERA_TRANSITION_ACTION_19_CALL_WORD 0xeb0316a9
#define FM_CAMERA_TRANSITION_DISPATCH_WORD 0xe1a00005
/* The mod region 0x2e70000 is out of branch reach of the three ui_mode store sites (0xc03640, 0xc10f68,
 * 0xc137ac): hooks.S long-branches them. The setter's site is its final pop with another function's entry
 * after it, so the store before it (strb r4,[r2,r3] at 0xc0363c, ui_camera_mode_set_after_store - 4) and the pop are
 * patched; the commit and initialize sites take their next words (strb r6,[r4,r3]; movw r3,#0xb1d1). An
 * image scan finds no branch and no literal targeting 0xc03640, 0xc10f6c or 0xc137b0. */
#define FM_CAMERA_MODE_SET_STORE 0xe7c24003
#define FM_CAMERA_MODE_COMMIT_NEXT 0xe7c46003
#define FM_CAMERA_MODE_INITIALIZE_NEXT 0xe30b31d1

/* Focalized UI on the shared XPP Focal menus (focalized-ui xpp_targets, as the X-T20): the X-T2 4.41
 * counterparts of the X-T20 facts, located by stock name or content in the X-T2 image, the loaded
 * message catalog and the resource table. Values without a note
 * are the shared engine's, as on the X-T20. */
#define FM_XPP_NATIVE_FOCAL_MENU 1
#define XPP_IMAGE_SIZE_STOCK_SIZES 3u
#define XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY 0x20u
#define XPP_RECIPES_RECEIVE_BY_SOUND 0
/* The rear command dial's press: stock key table 0xeefbe4 maps key index 0x1f to 0x23 (CMD_PUSH),
 * where the X-T20's 0xec6e10 maps it to 0x2025. */
#define XPP_KEY_CMD_PUSH_REAR_DIAL 0x23u
#define XPP_KEY_DRV_PANO 0x502eu
#define XPP_KEY_DRV_MOV 0x5036u
/* Mode controls whose press leaves a live picker: the drive dial (the X-T2 has no auto lever). */
#define XPP_FOCAL_LIVE_PICKER_EXIT_KEYS {XPP_KEY_DRV_PANO, XPP_KEY_DRV_MOV}
#define XPP_FOCAL_Q_HOLD_MS 508u
/* REC tab selector and tabs: I.Q. 47 .. MOVIE 51, SET UP 52, MY MENU 53 (X-T20 46..50, 51, 52). */
#define XPP_FOCAL_MENU_TAB_LIST_KEY 0u
#define XPP_FOCAL_MENU_IQ_TAB 0u
#define XPP_FOCAL_SHOOTING_TABS 5u
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#define XPP_FOCAL_HAS_MY_MENU 0
#else
#define XPP_FOCAL_HAS_MY_MENU 1
#endif
#define XPP_FOCAL_HAS_TEXT_FIELDS 1
#define XPP_FOCAL_HAS_IQ_PICKER 1
#define XPP_FOCAL_LCD_SCENE 1u
#define XPP_FOCAL_EVF_SCENE 2u
#define XPP_FOCAL_MENU_SUBMIT_SLOT 3u
#define XPP_FOCAL_ENTRY_REDRAW_SLOT 4u
/* Editor tables (UI_MENU_TBLID_* name pool order) and properties (UI_SETP_* names). */
#define XPP_FOCAL_EDITOR_INTERVAL_TABLE 221u
#define XPP_FOCAL_EDITOR_TIME_TABLE 447u
#define XPP_FOCAL_EDITOR_TIME_SELECT_TABLE 326u
#define XPP_FOCAL_EDITOR_DATETIME_TABLE 325u
#define XPP_FOCAL_EDITOR_ISO_TABLE 225u
#define XPP_FOCAL_EDITOR_ISO_AUTO_TABLE 310u
#define XPP_FOCAL_PROP_DATE_FORMAT 76u
#define XPP_FOCAL_PROP_TIME_SELECT 82u
#define XPP_FOCAL_PROP_TIME_SIGN 84u
#define XPP_FOCAL_PROP_TIME_HOUR 85u
#define XPP_FOCAL_PROP_TIME_MINUTE 86u
#define XPP_FOCAL_PROP_LCD_BRIGHTNESS 62u
#define XPP_FOCAL_PROP_EVF_BRIGHTNESS 63u
#define XPP_FOCAL_PROP_LCD_COLOR 67u
#define XPP_FOCAL_PROP_EVF_COLOR 68u
#define XPP_FOCAL_INTERVAL_PROPERTIES 470u, 471u, 472u, 473u
#define XPP_FOCAL_DATE_ORDER_KEYS { 0, 2, 1 }
/* No X-T2 list's preview behavior is measured yet: every list applies on OK. */
#define XPP_FOCAL_LIST_APPLY_ON_OK 0u
#define XPP_FOCAL_LIST_PREVIEW_CANCEL 1u
#define XPP_FOCAL_LIST_PREVIEW_KEEP 2u
#define XPP_FOCAL_LIST_PREVIEW_FACTS
#define XPP_FOCAL_MF_ASSIST_TABLE 213u
#define XPP_FOCAL_MF_STANDARD_TABLE 294u
#define XPP_FOCAL_FN_ISO_AUTO_TABLE 99u
/* IMAGE QUALITY Fn icons, paired with the X-T20's 0x435..0x439 by artwork content. */
#define XPP_FOCAL_QUALITY_FN_ICONS { 0xff0005adu, 0xff0005aeu, 0xff0005afu, 0xff0005b0u, 0xff0005b1u }
#define XPP_FOCAL_ROW_ICON_INDEX_LIMIT 0x1000u
#define XPP_FOCAL_MENU_ACTIVATE_EVENT 0x10
#define XPP_FOCAL_FN_APPLY_FLAGS 0xf000u
#define XPP_FOCAL_WB_SHIFT_MIN (-9)
#define XPP_FOCAL_WB_SHIFT_MAX 9
#define XPP_FOCAL_Q_ASSIGN_BADGE_WORD 4u
#define XPP_FOCAL_Q_COLUMNS 4u
#define XPP_FOCAL_CHECKLIST_ON_KEY 0u
#define XPP_FOCAL_CHECKLIST_OFF_KEY 1u
/* Grouped shooting sections, X-T2 row keys matched to the X-T20's by caption. The X-T2's SHOOTING
 * SETTING tab has no SCENE POSITION and no PHOTOMETRY row (dials); its ISO row is ISO AUTO SETTING. */
#define XPP_FOCAL_SHOOTING_SECTIONS \
    {"IMAGE QUALITY", 0u, 0, {0x40, 0x42, 0xcd, 0x60, 0xcf, 0x61, 0x5f, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"EXPOSURE", 2u, 0, {0x00, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"IMAGE PROCESSING", 0u, 1, \
        {0x22, 0x1b, 0xce, 0x1c, 0x20, 0x21, 0x03, 0x1f, 0x23, 0x62, 0x63, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"AF/MF SETTING", 1u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"LENS SETTING", 2u, 0, {0x3f, 0x0d, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"SHOOTING SETTING", 2u, 1, {0x30, 0x8f, 0x89, 0x55, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"FLASH SETTING", 3u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"MOVIE SETTING", 4u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}},
#define XPP_FOCAL_TEXT_BYTES 256u
#define XPP_FOCAL_TEXT_FIELDS \
    {493, 581, 4, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x95f, 0, "0000.JPG"}, \
    {494, 580, 3, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x960, '_', "0000.JPG"}, \
    {498, 586, 50, 0x32, 0, 0xb75, 0, 0}, \
    {626, 586, 50, 0x32, 0, 0xb75, 0, 0}, \
    {627, 586, 50, 0x32, 0, 0xb75, 0, 0}, \
    {628, 586, 50, 0x32, 0, 0xb75, 0, 0}, \
    {499, 587, 50, 0x32, 0, 0xb77, 0, 0}, \
    {629, 587, 50, 0x32, 0, 0xb77, 0, 0}, \
    {630, 587, 50, 0x32, 0, 0xb77, 0, 0}, \
    {631, 587, 50, 0x32, 0, 0xb77, 0, 0},
/* DISPLAY REC (UI_SETP_DISPLAY_REC 882) and the stock toast captions LCD ONLY, EVF ONLY, EYE SENSOR.
 * The toast geometry is the X-T20's measurement: both bodies lay the LCD out at 720x480 and the EVF at
 * 1024x768. */
#define XPP_FOCAL_PROP_DISPLAY_REC 882u
#define XPP_FOCAL_DISPLAY_REC_LCD 0u
#define XPP_FOCAL_DISPLAY_REC_EVF 1u
#define XPP_FOCAL_DISPLAY_REC_EYE 2u
#define XPP_FOCAL_BANNER_LCD_CAPTION 0x3c0u
#define XPP_FOCAL_BANNER_EVF_CAPTION 0x3c1u
#define XPP_FOCAL_BANNER_EYE_CAPTION 0x3c3u
#define XPP_FOCAL_BANNER_LCD_METRICS { 90.0f, 298.0f, 540.0f, 32.0f, 28u }
#define XPP_FOCAL_BANNER_EVF_METRICS { 90.0f, 335.0f, 540.0f, 36.0f, 31u }
#define XPP_FOCAL_BANNER_MS 3350u
#define XPP_FOCAL_SETUP_TAB_KEY 52u
#define XPP_FOCAL_MENU_TABS \
    { 47u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 48u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 49u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 50u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 51u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { XPP_FOCAL_SETUP_TAB_KEY, FOCAL_ACCENT_BLUE, 1, FOCAL_ASSET_TAB_SETUP_1 }, \
    { XPP_MY_MENU_KEY, FOCAL_ACCENT_MY_MENU, 0, FOCAL_ASSET_TAB_CAMERA_1 }
#define XPP_FOCAL_MESSAGE_LIMIT 0x10000u
#define XPP_FOCAL_DIRECT_TEXT_MIN 0x10000u
#define XPP_FOCAL_DIRECT_TEXT_LIMIT 0x40000000u
#define XPP_FOCAL_MENU_TITLE_WORD 0u
#define XPP_FOCAL_MENU_CAPTION_WORD 1u
#define XPP_FOCAL_MENU_VALUE_WORD 1u
#define XPP_FOCAL_MENU_OPTION_WORD 2u
#define XPP_FOCAL_MENU_STRIP_ART_WORD 4u
#define XPP_FOCAL_MENU_DRIVE_TABLE 219u
#define XPP_FOCAL_MENU_RESET_TABLE 330u
#define XPP_FOCAL_MENU_CUSTOM_PICKER_TABLE 201u
#define XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE 351u
/* Stock confirmation strings, message IDs matched to the X-T20's by their loaded text: FORMAT, SHOOTING
 * MENU RESET and SET-UP RESET with the OK/CANCEL buttons. */
#define XPP_CONFIRM_DIALOGS \
    XPP_CONFIRM_DIALOG(0x82cu, 0x9f7u, 0x39cu, 0x39eu, 0x3a5u, 0x3a6u) \
    XPP_CONFIRM_DIALOG(0x88cu, 0x39fu, 0x3a3u, 0x3a4u, 0x3a5u, 0x3a6u) \
    XPP_CONFIRM_DIALOG(0x88du, 0x3a0u, 0x3a1u, 0x3a2u, 0x3a5u, 0x3a6u)
#define XPP_CONFIRM_DIALOG(caption, title, first, second, accept, cancel) \
    { (caption), (title), (first), (second), (accept), (cancel) },
/* C_REC_MENU states of the Pixel Mapping confirmation, run and notice: the twin of the X-T20's
 * 0x142aa48 (0x14782c0) stores 0x1f and 0x20 where the X-T20 stores 0x1d and 0x1e. */
#define XPP_FOCAL_NATIVE_DIALOG_FIRST 0x1eu
#define XPP_FOCAL_NATIVE_DIALOG_LAST 0x20u
/* MY MENU's title (message 0x614) and unused entry key (my_menu_stock_count compares with 0x68; the
 * X-T20's with 0x66). */
#define XPP_FOCAL_MENU_MY_TITLE 0x614u
#define XPP_FOCAL_MENU_MY_EMPTY_KEY 0x68u
#define XPP_FOCAL_MENU_ROWS_PER_PAGE 8u
#define XPP_FOCAL_MENU_TAB_CAPACITY 7u
#define XPP_FOCAL_MENU_FIXED_TABS 6u
#define XPP_FOCAL_MENU_MY_TAB 6u
#define XPP_FOCAL_SECTION_PROPERTY 6u
#define XPP_FOCAL_AXIS_MIN_ROWS 3u
#define XPP_FOCAL_VALUE_MAX_WIDTH 200u
#define XPP_FOCAL_Q_TABLE 2u
#define XPP_FOCAL_Q_TILES 16u
#define XPP_FOCAL_Q_SECTION_PROPERTY XPP_FOCAL_SECTION_PROPERTY
#define XPP_FOCAL_Q_TITLE_WORD 0u
#define XPP_FOCAL_Q_CAPTION_WORD 2u
#define XPP_FOCAL_Q_ART_WORD 3u
#define XPP_FOCAL_Q_MAX_VALUES 64u
#define XPP_FOCAL_Q_STATE_OFFSET 32u
#define XPP_FOCAL_Q_PROP_NONE 467u
#define XPP_FOCAL_Q_PROP_CUSTOM_SETTING 38u
#define XPP_FOCAL_Q_PIXEL_L_LAST 4u
#define XPP_FOCAL_Q_PIXEL_M_LAST 8u
/* ISO's automatic choices: ISO 612, ISO AUTO SETTING MAX 642, keys AUTO1..AUTO3 0x20..0x22 in the X-T2's
 * three-row ISO list; their artwork is FUNCMENU_ISOAUTO_SET_TBL's (table key 0x37, X-T20 0x36), field 6. */
#define XPP_FOCAL_Q_PROP_ISO 612u
#define XPP_FOCAL_Q_PROP_ISO_AUTO 642u
#define XPP_FOCAL_Q_ISO_AUTO_FIRST 0x20u
#define XPP_FOCAL_Q_ISO_AUTO_LAST 0x22u
#define XPP_FOCAL_Q_ISO_TABLE 0x37u
#define XPP_FOCAL_Q_ISO_FIELD 6u
#define XPP_FOCAL_Q_GVFF_MAGIC 0x46465647u
#define XPP_FOCAL_Q_VALUE_GAP 8u
#define XPP_FOCAL_Q_MOD_ICON_TAG 0xff00f000u
#define XPP_FOCAL_Q_MOD_ICON_MASK 0xfffff000u
#define XPP_FOCAL_Q_PROP_QUALITY 497u
#define XPP_FOCAL_Q_PROP_FOCUS 562u
#define XPP_FOCAL_Q_PROP_FOCUS_MOVIE 568u
#define XPP_FOCAL_Q_PROP_FOCUS_AREA 822u
#define XPP_FOCAL_Q_PROP_FACE_DETECT 877u
/* input_settings: byte 0 is 0x2c in MOVIE and the face-detect mode is byte 0xb2 (X-T20 0x9a): the
 * twin of the X-T20's override-icon read (0x24fb258 -> 0x251c4a0) compares it with 2. */
#define XPP_FOCAL_Q_RECORD_MODE_MOVIE 0x2cu
#define XPP_FOCAL_Q_MANUAL_FOCUS_MODE 0u
#define XPP_FOCAL_Q_RAW_QUALITY_KEY 4u
#define XPP_FOCAL_Q_FACE_METERING_KEY 0u
#define XPP_FOCAL_Q_FACE_MODE_EXCLUDED 2u
#define XPP_FOCAL_Q_FACE_FOCUS_AREA_LIMIT 2u
#define XPP_FOCAL_Q_FACE_MODE_OFFSET 0xb2u
#define XPP_FOCAL_Q_ICON_FACE_PHOTOMETRY 0xff000629u
#define XPP_FOCAL_Q_ICON_MF 0xff0008ebu
#define XPP_FOCAL_Q_ICON_RAW_SIZE 0xff00060eu
#define XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE 525u
#define XPP_FOCAL_FN_KELVIN_TABLE 103u
#define XPP_FOCAL_STOCK_SCREENS \
    188, XPP_WB_TABLE_ID, 200, 205, 227, 228, 324, 328, 356, 424, 485, \
    448, 449, XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE, XPP_FOCAL_FN_KELVIN_TABLE, \
    548, 549, 550, 551, 552, 553
/* FUNCTION (Fn) SETTING: the body is the stock GVFF 0xff0000f0 (416x384, the same four panel paths
 * first); each marker is the green box of the button's own stock callout (0xff0000e6..0xff0000ee in
 * row order Fn1..Fn6, AE-L, AF-L, R-DIAL), x scaled by 467/416 as the page draws the body; the
 * X-T20's markers are the same derivation of its callouts 0x10a..0x111 within two pixels. */
#define XPP_FN_BUTTON_TABLE 357u
#define XPP_FN_CHOOSER_TABLE 486u
#define XPP_FN_DIAGRAM_ARTWORK 0xff0000f0u
#define XPP_FN_DIAGRAM_FIRST_PATH 4u
#define XPP_FN_DIAGRAM_LEFT 61
#define XPP_FN_DIAGRAM_TOP 60
#define XPP_FN_DIAGRAM_WIDTH 467
#define XPP_FN_DIAGRAM_HEIGHT 384
#define XPP_FN_ROWS_TOP 72
#define XPP_FN_MARKER_RED 0x78u
#define XPP_FN_MARKER_GREEN 0xdcu
#define XPP_FN_MARKER_BLUE 0x00u
#define XPP_FN_MARKERS \
    {295, 230, 15, 3}, {178, 82, 11, 11}, {297, 304, 20, 9}, {291, 311, 9, 21}, {317, 311, 8, 20}, \
    {297, 329, 20, 9}, {274, 239, 10, 10}, {326, 239, 9, 10}, {294, 243, 21, 6}
#define XPP_SETP_PHOTOMETRY 791u
/* WHITE BALANCE: the shift map 0xff00006a (300x300, the X-T20's 0xff000085 by content), tuning
 * properties 536/549, RECMENU_WB_TBL id 191 with the X-T20's keys (custom 1..3, color temperature 4). */
#define XPP_WB_SHIFT_MAP_ART 0xff00006au
#define XPP_WB_TUNING_R 536u
#define XPP_WB_TUNING_B 549u
#define XPP_WB_TABLE_ID 191u
#define XPP_WB_CUSTOM_FIRST 1u
#define XPP_WB_KELVIN 4u
/* Live picker fields in the active settings bank: the current-bank path of each stock setter stores
 * WB +0xfb, Kelvin +0xfc, film +0x11f, ACROS filter +0x120, MONOCHROME filter +0x121 (X-T20 0x100,
 * 0x101, 0x124, 0x125, 0x126). */
#define XPP_LIVE_WB_OFFSET 0xfbu
#define XPP_LIVE_WB_KELVIN_OFFSET 0xfcu
#define XPP_LIVE_WB_PROPERTY 463u
#define XPP_LIVE_REBUILD_AUX_PROPERTY 874u
#define XPP_LIVE_WB_KELVIN_PROPERTY XPP_SETP_KELVIN
#define XPP_LIVE_FILM_OFFSET 0x11fu
#define XPP_LIVE_FILM_FILTER_1_OFFSET 0x120u
#define XPP_LIVE_FILM_FILTER_2_OFFSET 0x121u
/* GL host: the X-T2's LCD OSD is 720x480 at the X-T20's buffers, its EVF output 1024x768, and the stock
 * EGL code takes graphics semaphore 0x3b (0xcd03ec, the X-T20's 0xcc3ff4). */
#ifndef XPP_GL_EVF_DOUBLE_BUFFER
#define XPP_GL_EVF_DOUBLE_BUFFER 1
#endif
#ifndef XPP_GL_EVF_DEFER_CLEAR
#define XPP_GL_EVF_DEFER_CLEAR 1
#endif
#define XPP_OSD_PUBLISH_CRUMBS 1
#define XPP_GL_LCD_WIDTH 720u
#define XPP_GL_LCD_HEIGHT 480u
#define XPP_GL_BACKING_WIDTH 1024u
#define XPP_GL_BACKING_HEIGHT 512u
#define XPP_GL_COPY_TILE_ROWS 8u
#define XPP_GL_EGL_SEMAPHORE 0x3bu
#define XPP_GL_EVF_PANEL 1u
#define XPP_GL_EVF_OUTPUT_EXTENT (((1024u - 1u) << 16) | (768u - 1u))
#define XPP_GL_EVF_LOGICAL_WIDTH 720u
#define XPP_GL_EVF_LOGICAL_HEIGHT 540u
#define XPP_GL_EVF_PAGE_WIDTH 1024u
#define XPP_GL_EVF_PAGE_HEIGHT 768u
#define XPP_GL_EVF_PAGE_ORIGIN_Y 0u
#define XPP_GL_EVF_BAND_HEIGHT (XPP_GL_EVF_PAGE_HEIGHT / 2u)
#define XPP_GL_EVF_BAND_VIEWPORT_Y 0u
#define XPP_GL_EVF_BAND_VIEWPORT_HEIGHT XPP_GL_EVF_BAND_HEIGHT
/* lib/spare-memory/xpp: the stock graphics pool and its semaphore 0x66 (graphics_pool_reset 0xde33c0,
 * the X-T20's 0xdd1650); the allocator checks the pool's live base and size against these. */
#define FM_SPARE_POOL_BASE 0x03e4d000u
#define FM_SPARE_POOL_BYTES 0x00a00000u
#define FM_SPARE_EXTENT_COUNT 1024u
#define FM_SPARE_SEMAPHORE 0x66u
/* CS0 internal-storage read window: 64 MiB at 0xf0000000, as on the X-T20 (the stock driver
 * addresses CS0 below 0xf4000000). The camera's flash backup through the stock reader returned
 * 67,108,864 bytes. */
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "XT2"

#endif
