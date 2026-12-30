#ifndef XPRO3_200_XP4_TARGET_H
#define XPRO3_200_XP4_TARGET_H

/* xpro3-200-xp4 (X-Pro3 2.00 SD card target) header for X-Processor 4 mod builds, force-included
 * into every unit (decomp/mods/targets/xpro3-200-xp4.json "header"). It sets the stock numbers
 * where the X-Pro3 differs from the defaults the shared code and mods state for the X-T3 5.11.
 * Static evidence from the stock image (2026-12-03), unless a line says otherwise. */

/* aspect-ratio (aspect_xp4.h). IMAGE SIZE is UI_SETP_PIXEL property 0x3b9 (the X-T3's 0x2d5):
 * the four menu table headers with the pixel rows name it (recmenu_pixel_table and the others,
 * target symbol_evidence), setp_apply_row and setp_effective_get dispatch it through their jump
 * tables. The pixel table 0x1419138 has 24 rows of 20 bytes {key, size, aspect, ...}: L, M and S
 * at key size * 7 + aspect (aspects 1 3:2, 2 16:9, 3 1:1 valid; 0 and 4..6 are 3120x2080
 * placeholders with the valid byte clear), the 1.25x size (size 3) at keys 21..23 for aspects
 * 1..3. setp_effective_get's case reads eaPixel at INPUT + 0x6b and eAspect at INPUT + 0x70
 * (ldrb r3, [r3, #0x70] at 0x1f01530) where the X-T3 reads + 0x65 and + 0x6a; eRecordMode
 * (INPUT + 0) 0x2d is movie (the X-T3's 0x2c) in that case, af_point_property and the pixel row
 * apply tail. af_point_property and af_point_store compare the AF point properties 0x5b5 and
 * 0x5b6 where the X-T3 compares 0x4a3 and 0x4a4. */
#define XP4_IMAGE_SIZE_PROPERTY 0x3b9u
#define XP4_IMAGE_SIZE_KEY_STEP 7u
#define XP4_IMAGE_SIZE_KEY_LARGE 20u
#define XP4_INPUT_ASPECT_OFFSET 0x70u
#define XP4_RECORD_MODE_MOVIE 0x2du
#define XP4_AF_POINT_PROPERTY_X 0x5b5
#define XP4_AF_POINT_PROPERTY_Y 0x5b6

/* aspect-ratio capture (capture.c, crop.c). still_header_build 0x202bcfc calls exif_record_fill
 * 0x209f3b0 at +0x174 (0x202be70) after storing four stack words (sp+0..+0xc), where the X-T3 calls
 * it at +0x120 with three; raf_info_build 0x201faa4 calls raf_info_prepare 0x20b05b8 at +0x80
 * (0x201fb24) with two, as the X-T3 (read in the stock image). The still preview is a 640x480 frame
 * whose 3:2 picture is written as 640x426 from row 27, so the crop takes its centered 424 rows from
 * row 28: an emulator trace of the preview's resize job (#2094, 2026-11-29); the X-E4 has
 * the same frame. */
#define XP4_STILL_PREVIEW_WIDTH 640
#define XP4_STILL_PREVIEW_HEIGHT 480
#define XP4_STILL_PREVIEW_TOP 28
#define XP4_STILL_PREVIEW_PICTURE 424

/* aspect-ratio (menu.c): the I.Q. list's IMAGE SIZE row (recmenu_image_rows[0] at 0x13ce198 is
 * {0x5d, 0x13e2f98}, the child recmenu_pixel_table; the X-T3's key is 0x57). ASPECT RATIO and
 * SURROUND VIEW follow it. */
#define XPP_IMAGE_SIZE_ROW 0x5d
/* aspect-ratio dial.c: ASPECT RATIO as a COMMAND DIAL SETTING function (dial_lists.c). */
#define XP4_DIAL_ASPECT 1

/* lib/menu/screen-overlays/xp4 and lib/framing/xp4 (x70_osd_frame.h). The rear screen is 900 x 600:
 * in REC and in the menu vglib renders a 900 x 600 surface (vg_render_frame display -1, its full
 * vg_clear_rect), and osd_present_display hands display 0 a 900 x 600 A,B,G,R pixmap whose rows are
 * 912 pixels apart (each of its opaque pixels matched the scanout at stride 912 only; emulator,
 * stock boot, 2026-12-03). The viewfinder keeps the X-T3 numbers: not measured on this body, but the
 * aspect-ratio surround sits in place in the EVF on an X-Pro3 2.00 (SD card boot, 2026-12-03). */
#define XPP_OVERLAY_LCD_WIDTH 900
#define XPP_OVERLAY_LCD_HEIGHT 600
/* lib/framing/xp4: the UI display device byte (0 LCD, 1 EVF, 2 OVF, 3 OVF_SW), +0xbe of the UI state
 * 0x29836fc: the display request builder reads it at 0x2018430 and 0x2018444 (range 0..3, a jump
 * table), and 0x200c1d8 reads it as 0x2983020 + 0x79a. The value names are from #2094; in the
 * optical viewfinder the surround is not drawn. */
#define XPP_UI_DEVICE_ADDR 0x29837bau
/* aspect-ratio bright_frame.c: the optical finder's bright frame follows an added ratio. The body
 * has an OVF whose frame bright_frame_project (target symbol) projects. */
#define XP4_OVF_BRIGHT_FRAME 1
/* lib/framing/xp4: the body has disp_rear_output_state and disp_layer_bit4_set (target symbols), so the rear
 * screen's overlay layer is kept on when stock clears it in REC without a menu. */
#define XP4_REAR_LAYER_KEEP 1
/* lib/stock-display/xp4/framing/redraw.c: the overlay's full OSD redraw request byte (target symbol osd_overlay_redraw_flag). */
#define XP4_OSD_OVERLAY_REDRAW 1

/* lib/caches (A7): no uncached alias, as the X-T3 (target "uncached_alias" 0x0). The library's
 * default mask 0x40000000 would turn the still plane's 0xc0000000 (below) into 0x80000000. */
#define XPP_UNCACHED_ALIAS_MASK 0u
/* lib/caches: every range is maintained by line (DCCMVAC / DCCIMVAC to the point of coherency),
 * never by the firmware's whole-cache routine (xpp_dcache_clean_invalidate_both). On the camera
 * HALATION's composite, whose written rows are the whole plane (52 MB at L) and so went to that
 * routine, ran (status 0, 6055 lit cells) but left no glow in the JPEG (SD card boot, 2026-12-03). The emulator has no caches, so it showed the glow. */
#define XPP_CPU_CACHE_BULK_BYTES 0xffffffffu

/* lib/still-passes (xp4: xpp/x100f-212/chain.c). The still JPEG request's begin-handler slot
 * xpp_still_begin_slot 0x3c04424 holds metadata_begin_compression 0x3c02238 (#2094; the X-T3's are
 * 0x395145c and 0x394e81c). Both lie in the DAT section 7 overlay, outside every resident image, so
 * the slot is written in the overlay phase, as on the X-T3, and the handler is a long call (45 MiB
 * from located-0). The encoder descriptor (request + 0xa0) is the X-T3's: word 6 the source, word 7
 * its address bits 32..33 (the encoder program 0x1f6bcdc writes word 6 to 0xfffa0100 and word 7 & 3
 * to 0xfff4a740 through 0x10b1660; a nonzero word 7 runs no pass). 26 MP sizes as the X-T3: L 6240 x
 * 4160, M 4416 x 2944, S 3120 x 2080, 1:1 2944 and 2080. The plane windows are DRAM 0x04000000 ..
 * 0x60000000 and 0xc0000000..0xf0000000. The L plane is at 0xc0000000 with a 6256-pixel pitch
 * (an emulator shot; the camera) or at 0x434e6000: an earlier card
 * read that source at the encoder program on the camera, translated identity to Normal memory,
 * and its glow written there reached the JPEG (cards 43zx..44y, whose window refused 0xc0000000).
 * The X-T3's 0x40000000 bound refused it (the camera's refused main). A source outside them, or a MiB not mapped
 * read/write in the live first-level table (xpp_l1_table_ptr), runs no pass. Continuous drive is input_settings + 4 at 1 or
 * 2 (#2094: setter 0x1016c94, the X-E4's values; not read on this body). aspect-ratio's
 * FM_StillSavedWindowAsked lays the passes out on its crop. */
#define XPP_STILL_SOURCE_INDEX 6u
#define XPP_STILL_MEM_TYPE_INDEX 7u
#define XPP_STILL_LONG_CALL_BEGIN 1
#define XPP_STILL_BEGIN_SLOT_PHASE FM_PHASE_OVERLAYS
#define XPP_STILL_MIN_WIDTH 3120u
#define XPP_STILL_MAX_WIDTH 6240u
#define XPP_STILL_MAX_HEIGHT 4160u
#define XPP_STILL_SQUARE_SIZES 2944u, 2080u
#define XPP_STILL_SOURCE_CROP 1
#define XPP_STILL_BANK0_LO 0x04000000u
#define XPP_STILL_BANK0_HI 0x60000000u
#define XPP_STILL_BANK1_LO 0xc0000000u
#define XPP_STILL_BANK1_HI 0xf0000000u
#define XPP_STILL_DRIVE_CONTINUOUS() (input_settings[4] == 1u || input_settings[4] == 2u)

/* halation (lib/still-passes/xpp/light.c): the cell planes hold L 3:2 6240 x 4160 at 24-pixel cells (260 x 174),
 * and the glow is sized against the 6240-pixel frame (the X100F's is 6000), so L is scale 1. */
#define XPP_HALATION_CELLS 45240u
/* halation: lib/halation's glow light (glow.c, in this body's wiring) makes the light: COLOR SOURCE, SIZE ULTRA. */
#define FM_HALATION_GLOW 1
/* tone-effects xpp/tone_effects.c: the X-Pro3's rows (xpp/xpro3/menu.inc) in place of the FILM EFFECTS rows, and no
 * aperture readout yet (VIGNETTE's f-number reads as unknown: wide open). */
#define XPP_TONE_MENU_FILE "xpro3/menu.inc"
#define XPP_TONE_NO_APERTURE 1
#define FM_HALATION_FRAME_WIDTH 6240u
/* lib/settings/timer: SETTINGS.JSN's first read at power-on is stepped this often, then every 300 ms (at most 8 s);
 * lib/xpp-settings: FM_BootBackground is delivered as soon as the overlays are in. */
#define XPP_SETTINGS_BOOT_PERIOD_MS 20u

/* lib/films/picker/xpro3-200-xp4 (its README.md), from the X-E4's (lib/films/xe4):
 * nine added films (the X-E4's eight on their keys 0x20..0x27, ETERNA BLEACH BYPASS on 0x28) and their list artwork
 * from lib/films/xt3-icons/xpro3-200-xp4; no name plate (the X-Pro3 overlay has no 350x68 plate element). The film builders are the
 * X-E4's instruction for instruction (masked compare) except: the identity flag is profile +0x143 (X-E4 +0x144) in
 * film_matrix_row_read 0x1f29a7c and film_chroma_build 0x1f23d7c; the status snapshot film byte is +0x78 (X-E4 +0x88,
 * the live-params -0x10); tone_shape_merge_build is inlined into 0x1f22a3c, so LEICA X's HIGHLIGHT -1 hooks its slider
 * reader tone_shape_slider_read 0x1f227b8 (the X-E4 0x1febda0, single caller on both bodies). */
#define XP4_FILMS_XPRO3 1
/* FILM SIMULATION: recmenu_fsim_table 0x13cd540, 22 rows, no ETERNA BLEACH BYPASS (c3 18) on this body (looks.c). */
#define XPP_SETP_FILM_SIM 0x3d4
/* REC film icon = PROVIA's second 36x36 icon (FILM SIMULATION row word 6, X-E4 0x3a9); the information screen's FILM
 * tile is 60x30 (X-E4 0x70a). Emulator probe (#2094). */
#define XP4_FILM_REC_ICON 0x38a
#define XP4_FILM_INFO_ICON 0x6a3
#define XP4_FILM_PROFILE_IDENTITY 0x143
#define XP4_FILM_SNAPSHOT_FILM 0x78
/* Live view's image-parameter profile (the X-E4 0x2c3836c; 8 literals, e.g. 0x20f3490). Every live build passes it;
 * the still build at capture uses the capture request's own profile (emulator: 0x2f0f9d8). */
#define XP4_FILM_LIVE_PROFILE 0x298d754
#define XP4_FILM_TONE_SLIDER_READ 1
/* LEICA X HIGHLIGHT -1 in the profile code (+0x53): whole steps, one code each, 4 = 0 (band lookup 0x1f227f8, 9
 * columns; the X-E4 0x1febde0 has 17 for half steps, 8 = 0, two codes a step). Emulator: code 4 at HIGHLIGHT 0. */
#define XP4_FILM_HIGHLIGHT_STEP 1
#define XP4_FILM_TEXT_COLOR_FIRST 0x641  /* COLOR 0x13e5f48 records word 1: +4..-4 = 0x641..0x649 (X-E4 0x39c) */
#define XP4_FILM_SOURCE_PROPERTY 0x330   /* the movie-film source (X-E4 0x372): uilib_property_value 0x3580924 */
#define XP4_FILM_HIGHLIGHT_LOWEST 2
/* HIGHLIGHT TONE and SHADOW TONE (tone-steps/xp4): properties 0x3fc and 0x3fe (Q tables 131/133, TONE CURVE 458/459; the
 * X-T3 0x31e/0x320). The tone shape takes whole-step codes 2..8 (4 = 0), so a half step blends two curves
 * (tone-steps/xp4/xpro3-200-xp4/engine.c). */
#define XP4_TONE_HIGHLIGHT_PROPERTY 0x3fc
#define XP4_TONE_SHADOW_PROPERTY 0x3fe
/* SUB MONITOR film box (lib/films/picker/xpro3-200-xp4 submon.c): the request for PROVIA's box (cdot glyph 0x12e) draws the
 * added film's own box (#2094's submon.c; emulator), and every film box gets stock's STANDARD battery glyph
 * (submon_battery_glyphs, ui_battery_status) in its bottom left corner. */
#define XPP_FILM_SUBMON 1

/* HIGHLIGHT metering transport layout (lib/metering/xpp/include/FM_metering_xpp_layout.h).
 * Static reading against the X-T20 2.11 twins; not yet run in the emulator. The capture copies
 * 0xcc bytes at +0x28 from the request pointer at dispatcher storage +0xc; first-plane bounded read at +0x1374 (cell
 * offset in r4). Working request: seed +0x10, bias +0x14, photometry +0x12; a measured frame tests ([+8] & 5) == 5
 * where the X-T20 tests [+6] == 1. The processor copies 0xc4 bytes at +0x98; its photometry flag +0x50 selects the
 * normalizer's live-brightness branch (0x21de3f8, X-T20 +0x4a at 0x17682b4) and its frame weight is +0x24 (0x21ecfc4,
 * X-T20 +0x20 at 0x17720c8). Send copy at +0x174 with the queue in r6; both receivers' `ldr r2, [r1, #4]` at +0x54
 * with the descriptor in r5. Scene job: luma +0x20, baseline +0x30, secondary +0x4d, forces-primary +0x49/+0x6d.
 * The idle live-view target hook stays off until its registers are derived (0x21edb74). */
#define XPP_METERING_CAPTURE_COPY_CALL 0x28
#define XPP_METERING_PRIMARY_CELL_CALL 0x1374
#define XPP_METERING_CAPTURE_REQUEST_INDIRECT 1
#define XPP_METERING_CAPTURE_REQUEST_BYTES 0xcc
#define XPP_METERING_CAPTURE_PHOTOMETRY 0x12
#define XPP_METERING_REQUEST_SEED 0x10
#define XPP_METERING_REQUEST_BIAS 0x14
#define XPP_METERING_REQUEST_MEASURES(request) (((request)[8] & 5) == 5)
#define XPP_METERING_PROCESS_COPY_CALL 0x98
#define XPP_METERING_PROCESS_REQUEST_BYTES 0xc4
#define XPP_METERING_PROCESS_PHOTOMETRY 0x50
#define XPP_METERING_SEND_COPY_CALL 0x174
#define XPP_METERING_SEND_QUEUE_REG "r6"
#define XPP_METERING_RECEIVE_HEADER 0x54
#define XPP_METERING_RECEIVE_DESCRIPTOR_REG "r5"
#define XPP_METERING_JOB_LUMA 0x20
#define XPP_METERING_JOB_BASELINE 0x30
#define XPP_METERING_JOB_SECONDARY 0x4d
#define XPP_METERING_JOB_PROFILE 0x49
#define XPP_METERING_JOB_OPTION 0x6d
#define XPP_METERING_WORKING_WEIGHT 0x24
#define XPP_METERING_NO_PREVIEW_TARGET 1

/* HIGHLIGHT photometry choice (lib/exposure/xpp/added-photometry/selection.c): UI_SETP_PHOTOMETRYMODE 0x385 (name pair 0x23207e8);
 * keys MULTI 0, CENTER 1, SPOT 2, AVERAGE 3 (pairs 0x2326980), so recipe order MULTI, SPOT, AVERAGE, CENTER WEIGHTED
 * is 0, 2, 3, 1. The REC status packet of MULTI is not located yet: the REC badge stays stock. */
#define XPP_SETP_PHOTOMETRY 0x385u
#define XPP_PHOTOMETRY_RECIPE_KEYS 0, 2, 3, 1
#define XPP_HIGHLIGHT_INFO_MULTI_ICON 0u

/* fm_xpp_context.h: the X-Pro3's ThreadX runs on four cores. The kernel indexes
 * tx_current_threads 0x5b570 and tx_interrupt_states 0x5b4f8 with MPIDR & 3 (0x401a0..0x401a8,
 * 0x402f4..0x402fc). With the X-T20's two-core limit, every metering job on cores 2 and 3 was
 * treated as an unknown context and left on stock MULTI (camera test of card 10, 2026-12-05). */
#define XPP_CONTEXT_CORES 4u

/* lib/menu/xp4/function_dispatch.c: the Fn dispatch value answered for a button a mod row owns. IMAGE SIZE's case 0
 * takes another route in the OVF; case 3 opens the chooser in every finder (see there). */
#define XPP_FN_OWNED_VALUE 3

/* lib/custom-setting-extras on the X-Pro3 2.00 (C1-C7 keep mod values beside stock's record): halation's three
 * and HIGHLIGHT ROLLOFF's one today, room for the card's others. */
#define FM_CUSTOM_EXTRA_RECORD_LIMIT 16
#define FM_CUSTOM_EXTRAS_MAX 16
/* lib/custom-slots/xp4/copy-slot: custom_profile_copy's entry hook goes in at startup. As a main-phase patch it
 * never took here (emulator, 2026-12-15: the word stayed 0xe92d48f0 while the other main-phase sites were patched),
 * so no save moment opened and C1-C7 stored no mod values. */
#define CUSTOM_SLOTS_XP4_COPY_AT_STARTUP 1
/* No X-Pro3 build ever wrote FUJIMOD/CSLOTS.BIN, so the extras build without its import. */
#define FM_CUSTOM_EXTRA_LEGACY_IMPORT 0

#endif
