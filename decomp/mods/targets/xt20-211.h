/* xt20-211 (X-T20 2.11) target header for X-Processor Pro mod builds, force-included into every
 * unit (decomp/mods/targets/xt20-211.json "header"). It sets the shared libraries' switches and
 * stock addresses for this body. Static evidence unless a line says otherwise.
 */
#ifndef XPP_TARGET_XT20_211_H
#define XPP_TARGET_XT20_211_H

#include "../include/xpp_focal_facts.h"

/* Grouped effect menus with stock-style choices and live preview where supported. */
#define XPP_DATE_STAMP_GROUPED_MENU 1
/* Idle live view can stop issuing overlay passes before the welcome sheet is ready. */
#define XPP_WELCOME_START_WORK 1
#define XPP_WELCOME_FOCAL_TEXT "Focal's menus on the X-T20: the tab rail, spring scrolling and touch."

/* Color unit registers shared by live view and stills. */
#define XPP_LIVE_COLOR_BASE 0xfff47000u

/* lib/lifetime: stock's software-timer dispatcher 0xcd3bb4 runs every callback on its own stack,
 * loading the top 0x01142000 from the literal 0xcd3d50 (ldr r3, [pc, #0x188] at 0xcd3bc0) and then
 * pushing the old sp, so callbacks start at sp = 0x1141ffc, 4 mod 8 (callback blx r5 at 0xcd3ccc).
 * Mod code built for AAPCS uses NEON stores with a :64 alignment qualifier on stack locals, for
 * example resolve under x70_json_resolve (vst1.8 {d16-d17}, [sp+32 :64]), reached from the
 * card-film loader's timer callback. Such a store takes an Alignment fault whatever SCTLR.A says and stops the
 * `timer` thread. lib/lifetime moves the literal 4 bytes down, so every timer callback starts
 * 8-aligned at 0x1141ff8. The literal's only load is 0xcd3bc0 and no other code builds an address
 * in the top 16 bytes of this stack (X-T20 section). */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x01142000u

/* SNAP FOCUS: lens task and stock reply layout. See lib/focus/xpp/preset/readback.md.
 * lens_focus_reply is a separate symbol at the signed position field; its error
 * byte is +7 there and +0x0f from lens_driver_reply. */
#define XPP_LENS_TASK 0x41u
#define XPP_LENS_REPLY_BYTES 0x32u
#define XPP_LENS_REPLY_STATUS 0u
#define XPP_LENS_REPLY_PROFILE 1u
#define XPP_LENS_REPLY_FOCUS_ERROR 0x0fu
#define XPP_LENS_REPLY_ZOOM_ERROR 0x11u
#define XPP_LENS_REPLY_POLL_ERROR 0x25u
#define XPP_LENS_REPLY_RESET_PROFILE 0x2fu
#define XPP_LENS_REPLY_RESET_FOCUS 0x30u
#define XPP_LENS_REPLY_RESET_IRIS 0x31u
#define XPP_LENS_REPLY_BROAD_ERROR_1 0x0au
#define XPP_LENS_REPLY_BROAD_ERROR_2 0x10u
#define XPP_LENS_REPLY_BROAD_ERROR_3 0x26u
#define XPP_LENS_ZOOM_REFRESH 1
/* Lens execution snapshot's orientation halfword. See lib/focus/xpp/preset/graphics-path.md. */
#define XPP_OSD_SNAPSHOT_ORIENTATION 0x8e88u
/* Snap Focus's badge stands above stock's command dial label (APERTURE and others): x 120 to 357, y 360 to 389. */
#define XPP_OSD_LCD_SNAP_BADGE_FLOOR 360
/* Result instructions in osd_element_shown, replayed by the visibility hooks. */
#define XPP_OSD_ELEMENT_FORCED_RESULT 0x3c
#define XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT 0x4b4
#define XPP_OSD_ELEMENT_SETTING_RESULT 0x4bc

/* DATE FOLDERS: stock keeps the new suffix but overwrites the folder and
 * file digits from the DCFCC cache while its queue is pending and FRAME NO.
 * is CONTINUOUS. */
#define XPP_DATE_FOLDERS_CATALOG_QUEUE_HEAD 0x009acaf8u
#define XPP_DATE_FOLDERS_CATALOG_QUEUE_TAIL 0x009acafcu
#define XPP_DATE_FOLDERS_FRAME_MODE 0x011d5dcdu

/* lib/still-passes/xpp: the still JPEG request's begin-handler slot is the target symbol `xpp_still_begin_slot` (0x292d47c, the
 * data word {0x18, metadata_begin_compression} at 0x292d478), and stock begin is
 * `metadata_begin_compression` (0x292b3e0). Both are target symbols; this header carries only
 * the constants that are not addresses.
 *
 * A main still: the smallest stock IMAGE SIZE width on this body is S 3:2 = 3008 (the thumbnail
 * is 160 and the preview 320). The seg5 width and height tables at 0xf616d0/0xf61ffc list
 * M 1:1 as 2832 x 2832 and S 1:1 as 2000 x 2000. Those sizes also qualify for primary requests.
 * The plane's limits: L 3:2 is 6000 x 4000 on the same sensor as the X100F. */
#define XPP_STILL_SHARED_RESIZE 1
/* BACK/PLAY and rear dial: xpp/input_profile.c. S2=8 was traced at lib/menu's
 * input filter from a GPIO press. The rear command dial posts 0x24/0x25, the
 * front one 0x3c/0x3d. */
/* XPP_CARDIO_UI_STATE remains undefined: no verified u16 REC operation-state
 * counterpart. */
#define XPP_STILL_MIN_WIDTH 3008u
#define XPP_STILL_SQUARE_SIZES 2832u, 2000u
#define XPP_STILL_MAX_WIDTH 6000u
#define XPP_STILL_MAX_HEIGHT 4000u
#define XPP_STILL_MAX_PITCH 12288u
/* raw-crop-file: still_save_name_build's (0x16033f4) call of text_append_counted that appends the
 * extension (".RAF" / ".JPG", 5 bytes) to the path it built, at 0x1603828. */
#define XPP_STILL_NAME_EXTENSION_CALL 0x434u
/* Where a plane may lie. The X100F note (X100F research notes "camera test I") places the main
 * picture at 0x80000000, the start of DRAM bank 1, mapped by the firmware only for a shot. The
 * graph-board trace (decomp/mods/clarity/xpp/README.md) records this body's L 3:2 plane source as
 * 0x80000000 (6000 x 4000, pitch 6000), mapped read/write in the kernel's live table during the
 * begin call. Bank 0 is refused (empty window) because no plane was seen there and the card
 * regions (0x2b70000..0x3160000) lie inside the X100F's bank-0 window. */
#define XPP_STILL_BANK0_LO 0x0u
#define XPP_STILL_BANK0_HI 0x0u
#define XPP_STILL_BANK1_LO 0x80000000u
#define XPP_STILL_BANK1_HI 0xc0000000u
/* The still plane's byte order, from the graph-board still's sample against its decoded JPEG
 * (decomp/mods/clarity/xpp/README.md, "Plane byte order"): word 0x03020100, the X70's
 * Y0 Y1 Cb Cr, so the chain never rewrites the window. */
#define XPP_PLANE_ORDER 0x03020100u
/* JPEG begin runs passes only in REC. The RAW conversion adapter uses a
 * separate, converter-owned boundary before JPEG compression. */
#define XPP_STILL_MODE_ALLOWED(mode) ((mode) == 3u)
/* Native primary-screen request on the accepted REC-to-PLAY transition. */
#define XPP_SCREEN_OSD_OFF 0x414bu
#define XPP_STILL_RAW_CONVERSION 1
#define XPP_STILL_CAPTURE_FRAME_OFFSET 0x2c
/* Still profile slot call: its caller keeps the developer options in r5.
 * Options +0x14 points to the shot record's +0x1d84 and +3 is native COLOR. */
#define XPP_STILL_PROFILE_SHOT_LINK_OFFSET 0x14
#define XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET 0x1d84
/* COLOR and both tone mappers resolve native level 4 to neutral index 4. */
#define XPP_PREPARED_LUT 1
#define XPP_PREPARED_LUT_NEUTRAL 4u
/* Card films publish through the staged snapshot catalog (lib/films xpp/cards.c),
 * as on the X-E3: the loader fills `staged` and the UI task swaps it into the
 * published array under catalog_lock, so a profile build never reads a recipe
 * being rewritten. Builds copy their card recipe at latch time (lib/films/xt20). */
#define XPP_FILM_CARD_SNAPSHOTS 1
#define XPP_STILL_PROFILE_COLOR_OFFSET 3
#define XPP_FILM_PROFILE_COLOR_INDEX_OFFSET 0x55
#define XPP_STILL_PROFILE_DRIVE_OFFSET 2
#define XPP_STILL_PROFILE_FILM_BRACKET 5
#define XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET 0x18f0
#define XPP_STILL_CAPTURE_DRIVE_OFFSET 0x414
/* Drive kinds in that byte, probed from the shot record in the emulator (work/opencode/
 * xt20-lut-cl-oc-01/report.md): 0 single frame and Self-timer (the two share the value), 1 CL,
 * 4 AE BKT, 5 FILM SIMULATION BKT (the value the developer options carry at +2, above),
 * 6 DYNAMIC RANGE BKT, 8 ISO BKT, 9 WHITE BALANCE BKT. CH produced no development in the
 * emulator, so its value is unknown. Panorama reports 0 with capture kind 0x1d, not
 * NORMAL_CAPTURE. Stock finishes one single-frame development before it accepts the next
 * exposure, so only those drives keep the early pass (lib/still-passes/xpp/leased/resize.c);
 * continuous and bracketed drives walk the main JPEG at its own begin instead, and their preview
 * and thumbnail take the passes at preview size on the JPEG task. */
#define XPP_STILL_DRIVE_SINGLE 0u
#define XPP_STILL_DRIVE_CL 1u
#define XPP_STILL_DRIVE_AE_BKT 4u
#define XPP_STILL_DRIVE_FILM_BKT XPP_STILL_PROFILE_FILM_BRACKET
#define XPP_STILL_DRIVE_DR_BKT 6u
#define XPP_STILL_DRIVE_ISO_BKT 8u
#define XPP_STILL_DRIVE_WB_BKT 9u
#define XPP_STILL_EARLY_DRIVES {XPP_STILL_DRIVE_SINGLE}
#define XPP_STILL_SMALL_PREVIEW 1
/* RAW+JPEG: 0x164cfe8 derives the RAF's 1920 x 1280 preview before the JPEG's preview. */
#define XPP_STILL_RAF_PREVIEW 1
/* Native FilmMode writer 0x165a710 (e5d0342c): capture record's stored film. */
/* 0x160d080 reads record +0x42b (e5d5342b) into options +3 for
 * 0x1525548/0x1524db4, which maps COLOR 0 (code 4) and the eight steps. */
#define XPP_STILL_CAPTURE_COLOR_OFFSET 0x42b
/* 0x1524db4 maps codes 0..8 to profile indices 8..0. 0x15156d0
 * reads scale IDs 0x9fc6..0x9fce from 0x18fc55c in index order. */
#define XPP_STILL_CAPTURE_COLOR_LEVELS {154, 147, 141, 134, 128, 122, 115, 109, 102}
#define XPP_STILL_CAPTURE_FILM_OFFSET 0x42c
/* Film bracketing is sourced from either of these native drive events. */
#define XPP_STILL_FILM_BRACKET_DRIVE_FIRST 0x5034u
#define XPP_RAW_CONVERSION_FILM_SIMULATION_ROW_KEY 3u
/* The 21 KiB of immutable NEGATIVE tables fit in located-1, leaving the
 * executable region room for the native Focal pages. */
#define FM_NEGATIVE_LUT_PLACEMENT(name) X70_DATA_REGION(name)
#define FM_NEGATIVE_CHROMA_PLACEMENT(name) X70_DATA_REGION(name)
/* lib/still-passes/xpp's shared layout (include/xpp_still.h): HALATION at 24-pixel cells
 * needs 250 x 167 = 41,750 cells, rounded to 41,760 entries per 83,520-byte plane.
 * Four planes plus three 384-column unsigned-int arrays use 338,688 bytes.
 * CLARITY's shot fits in planes 2-3; its scratch and LIGHT LEAKS reuse planes 0-1.
 * Nothing is reserved while the effects are off. */
#define XPP_HALATION_CELLS 41750u
#define XPP_HALATION_COLUMNS 384u
#define XPP_ARENA_LOW 0u
#define XPP_ARENA_HIGH 0x28c80u
#define XPP_ARENA_HIGH_END 0x51900u
#define XPP_EFFECT_ARENA_BYTES 0x52b00u
/* The still chain's REC scratch is the cached block at target symbol xpp_still_cached_arena
 * (lib/still-passes/xpp/cached_arena.c): one owner, no device while held, cleaned and invalidated
 * at release because stock's movie/media work memory claims the range later. RAW CONVERSION in
 * PLAY leases an uncached graphics-pool extent instead. The reservation holds the shared
 * scratch (XPP_EFFECT_ARENA_BYTES) followed by every active pass's private workspace; HALATION
 * (68,940 B) plus MIST FILTER (783,552 B) already exceed 1 MiB, and CLARITY and LIGHT LEAKS add
 * theirs, so 2 MiB fits the complete effects set with headroom. The block stays inside DRAM
 * 0x5210000..0x6779000, which read all 0xff on the camera (see facts.json). */
#define XPP_STILL_CACHED_ARENA_BYTES 0x200000u
/* One traversal for all passes (lib/still-passes/xpp/fused). */
#define XPP_STILL_FUSED 1
/* X-T20's continuous-drive byte has not been located. Leave
 * XPP_STILL_DRIVE_CONTINUOUS undefined: continuous-drive skipping is unqualified. */
/* X-T20 2.11 ui_setp.json (beside x-t20-2.11.all.sym.elf): UI_SETP_GRAIN
 * 0x2a, UI_SETP_ISO 0x220, UI_SETP_EXIF_ISO 0x355. The image's recmenu_grain_table
 * at 0xeaad14 starts with 2e002a00 (property 0x2a); recmenu_image_rows at
 * 0xea1ca0 row 4 is {0xc9, 0xeaad14}. setp_conv_tables[0x220] points to
 * 0xe6bb84; [0x355] points to 0xe6d6a4, while X100F's EXIF id 0x35a is NULL. */
#define XPP_SETP_GRAIN 0x2a
#define XPP_SETP_CUSTOM_SET_CALL 0x26

/* Stock IMAGE SIZE property, I.Q. row key, and Fn/Q value records.
 * See recmenu_image_rows (0xea1ca0), fn_pixel_resources and
 * quickmenu_pixel_resources (0xec3d54). */
#define XPP_SETP_PIXEL 0x1c5u
#define XPP_IMAGE_SIZE_IQ_KEY 61u
#define XPP_IMAGE_SIZE_FN_TITLE 0x46eu
#define XPP_IMAGE_SIZE_Q_TITLE 0xaefu
#define XPP_IMAGE_SIZE_Q_ICON_WORD 4
#define XPP_IMAGE_SIZE_ASPECT_STRIDE 4u
#define XPP_IMAGE_SIZE_STOCK_SIZES 3u
#define XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY 0x20u
#define XPP_IMAGE_SIZE_MOVIE_DRIVE 0x2cu
/* Primary descriptor selection and the L1 range checked by the preview hook. */
#define XPP_CAPTURE_KIND_OFFSET 0x418u
/* A normal still's kind byte: 0x21 at the metadata writer on the graph board; the still kinds a RAF can
 * carry are 0x21..0x24 (DR 200 % / 400 % add to it). */
#define XPP_CAPTURE_KIND_NORMAL 0x21u
#define XPP_STILL_CAPTURE_KINDS 4u
#define XPP_CAPTURE_FLAGS_OFFSET 0x920u
#define XPP_PREVIEW_L1_MIN 0x40000u
#define XPP_PREVIEW_L1_END 0x2c00000u
#define XPP_SETP_ISO 0x220
#define XPP_SETP_EXIF_ISO 0x355
#define XPP_FILM_SIMULATION_ROW_KEY 0xc8u
#define XPP_GRAIN_ROW_KEY 0xc9
/* Recipes use the native I.Q. tables and the PSAM AUTO3 conversion rows. */
#define XPP_RECIPES_FULL 1
#define XPP_RECIPES_CARD_FILMS 1
#define XPP_RECIPES_EDIT_ROW 0x61
/* RECEIVE BY SOUND (focalized-ui/xt20_receive_by_sound*.c, recipes/receive*.c):
 * the RECIPES row, the receiver's Focal page and the song staff. 0 leaves the
 * feature out of the image while its sources stay: those units compile empty,
 * the RECIPES page has no row, and focalized-ui's xt20-211 "libs" in mod.json
 * leave out acoustic-modem and xpp-audio-capture (this backend links the whole
 * manifest list, so the libraries cannot be conditional there). Turning it
 * back on: set this to 1 and restore those two library names in mod.json. */
#define XPP_RECIPES_RECEIVE_BY_SOUND 1
/* Native custom_profile_copy (0xbedf54) plus the ISO proxy row of EDIT/SAVE
 * CUSTOM SETTING (0xeb3810). The intervals identify stock property IDs. */
#define XPP_RECIPES_CUSTOM_PROFILE_COVERS(setting) ( \
    ((setting) >= 0x1ac && (setting) <= 0x1ae) || \
    ((setting) >= 0x1d4 && (setting) <= 0x1d6) || \
    ((setting) >= 0x1eb && (setting) <= 0x1ee) || \
    ((setting) >= 0x237 && (setting) <= 0x239) || \
    ((setting) >= 0x244 && (setting) <= 0x246) || \
    ((setting) >= 0x251 && (setting) <= 0x253) || \
    (setting) == XPP_SETP_DRANGE || (setting) == XPP_SETP_GRAIN || \
    (setting) == XPP_SETP_ISO || (setting) == 0x20e || \
    (setting) == 0x222 || (setting) == 0x229)
#define XPP_SETP_CUSTOM_SELECT 0x26
#define XPP_SETP_FILM_SIM 0x1d4
/* MOVIE MODE's one setting for picture size and frame rate: choice table 234
 * (0xeb8140), values 0-3 4K, 8-13 FHD, 14-19 HD. */
#define XPP_SETP_MOVIE_MODE 0x1be
#define XPP_SETP_WB 0x1ac
#define XPP_SETP_KELVIN 0x1ad
#define XPP_SETP_WB_RED 0x1f0
#define XPP_SETP_WB_BLUE 0x1fd
#define XPP_SETP_COLOR 0x1eb
#define XPP_SETP_SHARPNESS 0x1ec
#define XPP_SETP_NR 0x1ae
#define XPP_SETP_AUTO3_BASE 0x239
#define XPP_SETP_AUTO3_MAX 0x246
#define XPP_SETP_AUTO3_SHUTTER 0x253
/* Use 32-pixel cells on the full 6000 x 4000 plane, as on X100F. The finer mask keeps
 * the X70's mid-frequency contrast response. The shot and scratch fit in the shared
 * effect arena's existing HIGH and LOW slices. */
#define X70_CLARITY_MAX_COLUMNS 188u
#define X70_CLARITY_MAX_ROWS 125u
#define X70_CLARITY_MAX_WIDTH 6000u
#define X70_CLARITY_MAX_HEIGHT 4000u
/* The chain records the last main still's channel, window, task and a plane sample for the
 * graph-board checks (decomp/mods/clarity/xpp/README.md); the words are in the mod region. */
#define XPP_STILL_TRACE 1
/* Disposable's dynamic I.Q. pages work independently of static page layouts.
 * The menu assignment graph tests establish menu_node +0x850 as the open byte;
 * ui_mode stays REC (3) on the I.Q. list and its popups. */
/* Recipes, Disposable and the aspect-ratio editor share the dynamic pages. Page values
 * begin at 0x7c80 to give their rows room in the 0x7800..0x7eff arena. */
#define XPP_MENU_DYNAMIC_PAGES_MAX 20
#define XPP_MENU_DYNAMIC_ROWS_MAX 359
#define XPP_MENU_DYNAMIC_VALUE_ID 0x7c80
#define XPP_MENU_REC_MENU_OPEN 1
/* The SET UP tab runs in ui mode SETUP_REC (5) with the menu up (emulator:
 * tab taps into SET UP): lib/menu posts keys there too. */
#define XPP_MENU_POST_IN_SETUP 1
/* focalized-ui moves stock between REC and SETUP_REC with stock's own calls instead of walking its
 * tab list with keys (focalized-ui/xpp/mode_switch.c). The parameter and categories are the ones
 * stock's tab-list handler 0x0141f698 checks before it leaves REC. */
#define XPP_FOCAL_DIRECT_MODE_SWITCH 1
#define XPP_MODE_SWITCH_RECORD_PARAMETER 0x60u
#define XPP_MODE_SWITCH_SHOT_CATEGORIES {0x20d0000u, 0x2030000u}
#define XPP_MODE_SWITCH_SHOOTING_MENU 5u
#define XPP_MODE_SWITCH_SETUP_MENU 7u
/* Physical Fn events in FUNC property order (native index lookup at 0xb533e4). */
#define XPP_MENU_FN_KEYS {0x20, 2, 4, 5, 3, 0x2023, 0x2024, 0x2025}
/* AF-L's physical input and conversion kind used by native C_REC Fn dispatch. */
#define XPP_SNAP_AF_LOCK_KEY 0x2024u
#define XPP_SNAP_FN_CONVERSION 0x18u
/* AF/MF table 47 row 9 opens MF ASSIST (table 211). */
#define XPP_AFMF_MF_ASSIST_KEY 0x7du
/* lib/menu/xpp capacity and reserved identities for the integrated card.
 * See lib/menu/xpp/xt20-capacity.md and menu_layout.capacity in the target JSON. */
#define XPP_MENU_CAPACITY_CHECK 1
#define XPP_MENU_PAGES_MAX 44
/* The release selection is charged 1,703 choice slots (mod_menu_manifest_xpp.py). */
#define XPP_MENU_VALUE_POOL 1824
#define XPP_MENU_PAGE_LAYOUTS_MAX 30
#define XPP_MENU_PAGE_ROWS 48
#define XPP_MENU_ENTRY_PROPERTY 0x70e1
#define XPP_MENU_ENTRY_QUICK_ID 0x72d0
#define XPP_MENU_ENTRY_SETUP_ID 0x72d1
#define XPP_MENU_ENTRY_KEY 0xfe
/* The highest stock FUNCTION (Fn) or quick menu value (HISTOGRAM). Mod values count down from
 * XPP_MENU_ENTRY_KEY and stay above it: 190 assignable settings. test_capacity_facts.py reads it
 * from the stock lists. */
#define XPP_MENU_STOCK_KEY_MAX 64
#define XPP_MENU_ENTRY_ITEM 0x74c0
#define XPP_MENU_PAGE_ID 0x7600
#define XPP_MENU_PAGE_PLACEHOLDER_ID 0x7640
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7700
#define XPP_MENU_PLACEHOLDER_ITEM 0x75e0
#define XPP_MENU_PLACEHOLDER_PROPERTY 0x77ff
/* lib/cardio: use the registered volume's open export, which fixes the
 * lower builder's wait argument to zero and leaves FRAME NO. counters alone.
 * The outer storage_open_file_async wrapper updates those counters even for
 * non-DCF paths when FRAME NO. property 9 stores 1. The same callback/path/
 * mode and stock SD filesystem handler remain in use. Callback bodies run
 * on the owned worker, including early synchronous errors. */
#define XPP_CARDIO_ASYNC_OPEN 1
/* Stock's protect request: storage_request_readonly_path (0xce0ab8, callback, path, option),
 * drive export +0x68 = builder 0x956c44 (media request 0x136e, {callback, path, option}). */
#define XPP_CARDIO_READONLY 1
/* That media request. A protect then counts as our own card work, so the next job (the RAW after its JPEG)
 * starts at once and not after XPP_CARDIO_MEDIA_QUIET_MS. */
#define XPP_CARDIO_READONLY_REQUEST 0x136eu
#define XPP_CARDIO_DELETE 1
#define XPP_CARDIO_DELETE_REQUEST 0x1374u
#define XPP_CARDIO_DELETE_PAYLOAD_BYTES 0x38u
/* FUJIMOD\SETTINGS.JSN saves are lib/settings' checked in-place writes, read
 * back before they count (required by custom-wb-shift's SD settings owner). */
#define XPP_SETTINGS_SAFE_SAVE 1
/* XPP_SETTINGS_SLICE (xt20-211.json): settings work in stock's software-timer dispatcher runs in short
 * units, as on the X100F (x100f-212.h). In the emulator, one 2.6 ms tick while live view starts could make stock's
 * exposure handshake miss its frame: ERR_SYSTEM_HALT 0x901b, and the menu no longer opens. */
#define XPP_CARDIO_TASK_ISSUE 1
#define XPP_CARDIO_WORKER 1
/* Owned callback-bank sessions share the checked worker, token and medium
 * gates. Physical capture/SD card latency qualification is tracked in the PR. */
#define XPP_CARDIO_SESSIONS 1
#define XPP_CARDIO_DRIVE_INDEX 0x01144148u
#define XPP_CARDIO_DRIVE_EXPORTS 0x011432b8u
#define XPP_CARDIO_OPEN_EXPORT 0x74u
/* Request ownership and cancellation:
 * firmware/xt20/2.11/cardio.json pins X-T20 instructions and function hashes.
 * The quiet/timeout values are initial shared policy, not measured media limits. */
#define XPP_CARDIO_WATCHDOG 1
#define XPP_CARDIO_REQUEST_TIMEOUT_MS 5000u
#define XPP_CARDIO_MAX_LEAKS 4
#define XPP_CARDIO_STOCK_GATE 1
#define XPP_CARDIO_STOCK_TOKENS 0x009c054cu
#define XPP_CARDIO_TOKEN_SEMAPHORE 0x47u
#define XPP_CARDIO_MEDIA_BUSY 0x009c1880u
#define XPP_CARDIO_MEDIA_LAST 0x009c1884u
#define XPP_CARDIO_MEDIA_HELD 0x009c0608u
#define XPP_CARDIO_MEDIA_QUIET_MS 2000
/* The quiet time for listings and reads while FM_Cardio_stockSettled holds. Stock's PLAY entry sends its
 * last card request before the picture page (screen 218) opens, and none follows until a key. */
#define XPP_CARDIO_SETTLED_QUIET_MS 100
#define XPP_CARDIO_EXEC_GATE 1
#define XPP_CARDIO_EXEC_COPY_AT 0x94u
#define XPP_CARDIO_OPEN_REQUEST 0x1382u
#define XPP_CARDIO_OPEN_MODE 0x38u
#define XPP_CARDIO_MEDIA_QUEUE 0x009c187cu
#define XPP_CARDIO_MEDIAMSG_OPEN_DONE 0x00967c04u
#define XPP_CARDIO_MEDIAMSG_CALLBACK 0x009c061cu
#define XPP_CARDIO_BATCH 1
#define XPP_CARDIO_READ_REQUEST 0x1383u
#define XPP_CARDIO_WRITE_REQUEST 0x1384u
#define XPP_CARDIO_CLOSE_REQUEST 0x1385u
#define XPP_CARDIO_CLOSE_SIZED_REQUEST 0x1386u
/* The stock request builder at 0x96403c sends seek; the handler at 0x966a8c
 * saves payload word zero and calls it with the native seek result. */
#define XPP_CARDIO_SEEK_REQUEST 0x1387u
/* The find handlers at 0x966088 and 0x966234 consume payload word zero. */
#define XPP_MEDIA_FIND_FIRST 0x1370u
#define XPP_MEDIA_FIND_NEXT 0x1371u
/* The directory find builders 0x9649f4 and 0x964a14 post 0x1372 and 0x1373
 * (dispatch table 0x988220; lib/cardio/xpp/listing.c). Defining the
 * file codes above must not disable them: lib/cardio nests its defaults under
 * #ifndef XPP_MEDIA_FIND_FIRST. */
#define XPP_MEDIA_FIND_FIRST_DIRECTORY 0x1372u
#define XPP_MEDIA_FIND_NEXT_DIRECTORY 0x1373u
#define XPP_CARDIO_OTA_BATCH 1
/* Last-write text "YYYY.MM.DD HH:MM:SS" in the find-first/find-next record; the record also
 * carries path +0, attributes +0x30, bytes +0x34, allocated +0x38 and created text +0x3c. */
#define XPP_MEDIA_FIND_WRITTEN_AT 0x50
/* The media task's folder scan requests: 0x1372/0x1373 return directories only (handlers
 * 0x959f1c/0x95a000; their scan helpers 0x96a1b0/0x96a428 set the type byte +0x46 to 1),
 * while 0x1370/0x1371 return files only. A folder result is the path with a trailing
 * backslash. */
#define XPP_MEDIA_FIND_FOLDER_FIRST 0x1372
#define XPP_MEDIA_FIND_FOLDER_NEXT 0x1373
/* SHOT_QUIET, REC_INIT and STILL_OPEN remain off: the complete C_REC
 * predicate is not yet qualified. DMA_SAFE remains off pending consumer
 * alignment/whole-line buffer qualification. See the guard evidence note. */


/* tone-effects: aperture label 0x23eab7c loads *osd_record_state +0x1da
 * (e30031da e19250b3), then divides the u16 by 100 for display.
 * UI_SETP_FILM_SIM (ui_setp.json: 0x1d4), getter 0xbe7b28..0xbe7b38,
 * loads bank 0x114c36c + bank*0x1728 +0x124. Stored MONOCHROME 7..10,
 * ACROS 14..17 (film_conv_table 0xe76808). No film persistence is enabled. */
#define XPP_TONE_OSD_F_NUMBER 0x1da
#define XPP_TONE_FILM_OFFSET 0x124u
#define XPP_FILM_SIMS_BANK0 0x114c36cu
/* The native menu's generated choice capacity is 48; WC/MG's 19 values fit
 * directly, without the X100F-only dynamic-page configuration. */
#define XPP_TONE_NATIVE_MONO 1
/* x70_tone_tables (lib/tone-effects/include/x70_tone_fx.h): 256 + 1024 +
 * 2048 + 6*4 = 3352 bytes, plus 63 for alignment = 3415 heap bytes while
 * enabled. Shuffle owns only records; both leave the 338688-byte arena unchanged. */

/* Native REC I.Q. list pages; X-T20 static facts and graph qualification are
 * recorded in lib/menu/xpp/xt20-iq-pages.md. */
#define XPP_MENU_IQ_PAGES 1
#define FM_XT20_STOCK_MENU 1
/* lib/picture-metadata/xpp: the UserComment of the Exif IFD (row 20 of 0xec92c0, value offset 0x184,
 * 256 bytes) is filled at exif_ifd_write 0xc24b60's entry. */
#define XPP_RECIPE_EXIF 1
/* Return of BL 0xeb04acfe at 0x013cc1d8 (SETPARAM -> setp_apply_row).
 * Fn Film Simulation opens and moves the cursor through this preview call.
 * Native SET checkpoints that row without applying it again. */
#define XPP_MENU_PREVIEW_APPLY_ROW_RETURN 0x013cc1dcu

/* DIAL SETTING is a drawn page (lib/bindings, dial_page.h). A dial assigned
 * there takes effect, and one given back to stock returns to its physical
 * position, once the menu closes. */
#define XPP_CONTROLS_DIAL_PAGE 1
/* Its dials and levers (lib/bindings, dial_body.h) and their drawings. */
#define XPP_CONTROLS_DIAL_BODY "dial_body_xt20.h"
#define XPP_CONTROLS_DIAL_ART "dial_art_xt20.generated.h"
/* Stock-feel overlay rendering icon registered by the screen cache's XPP asset provider. */
#define XPP_SCREEN_CACHE_RENDERING_ICON 1
#define FM_XPP_NATIVE_FOCAL_MENU 1
/* The Focal screens take THEME and TEXT SIZE (focalized-ui/fm_look.h). */
#define FM_FOCAL_LOOK 1
#define FM_SETUP_UPDATE_MANUAL_RESTART 1
#define FM_SETUP_UPDATE_PRESERVE_STORE 1
#define FM_SETUP_BOOT_KEY_CAPTION "Delete"
#define FM_SETUP_BOOT_KEY_ID "delete"
/* The rear command dial pushed in, the shape of stock icon 0x0ed. */
#define FM_SETUP_BOOT_DIAL_ICON X70_ICON_DIAL_REAR_PUSH
#define XPP_FOCAL_NATIVE_TOUCH 1
#define XPP_SETUP_SHORT_LIST_MAX 6u
#define XPP_FN_DISPATCH_SLOTS 8u
#define XPP_FN_DISPATCH_ORDINARY_VALUE 4u
#define FM_FILM_AUTHORED_METADATA 1
/* The film stage has a curve for each channel: card films keep theirs. */
#define FM_FILM_RGB_CURVES 1
#define FM_SHAPE_EXTERNAL_ASPECT_READER 1
#define XPP_MAKERNOTE_NATIVE_ABI 1
#define XPP_STILL_PROCESSING_RECORD 1
/* Stock REC menu UI modes. */
#define XPP_UI_MODE_REC 3u
#define XPP_UI_MODE_PLAY 4u
#define XPP_UI_MODE_SETUP_REC 5u
#define XPP_UI_MODE_SETUP_PLAY 6u
/* Stock's single-frame playback pages as osd_current_screen reports them:
 * 218 standard, 220 information off, 226 histogram, 228 information (seen on
 * the graph board, 2026-12-07), 232 favorites. Stock's DISP cycle is
 * 218 -> 220 -> 226 -> 232 -> 218 (measured with the playback page on the
 * X-T20 emulator, 2026-12-08); the nine-frame index (345), zoom (246) and the
 * playback menu (263) lie outside. */
#define XPP_PLAY_FRAME_SCREEN_FIRST 218u
#define XPP_PLAY_FRAME_SCREEN_LAST 231u
#define XPP_PLAY_INFO_SCREEN_OFF 220u
#define XPP_PLAY_INFO_SCREEN_HISTOGRAM 226u
#define XPP_PLAY_INFO_SCREEN_FAVORITES 232u
/* Stock events named by the X-T20 control catalog. */
/* VIEW MODE button: catalog event 8244 (0x2034), row-7/view_mode_button.
 * Emulator xpp_menu_input observed 0x2034 press flags 0, release flags 0x800;
 * stock playback switches the panel on it. */
#define XPP_KEY_VIEW_MODE 0x2034u
/* Eye sensor: stock eye_sensor_poll publishes 0x2b near (0xc765f8) and 0x82b
 * away (0xc76594); eye_sensor_publish_key forwards them as raw keys. */
#define XPP_KEY_EYE_SENSOR 0x2bu
#define XPP_KEY_EYE_SENSOR_RELEASE 0x82bu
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
/* Stock's UI event UI_EVT_MODECHG (0xa000 + UI_EVT 5, ui_names_tail.c entry
 * 2565) as the key filter sees it: on the camera it arrives first when a half
 * press leaves PLAY, before S1 itself (ff80 recordings um7z-1, um8d-1). */
#define XPP_UI_EVENT_MODECHG 0xa005u
#define XPP_KEY_CMD_PUSH 35u
#define XPP_KEY_CMD_LEFT 0x24u
#define XPP_KEY_CMD_RIGHT 0x25u
#define XPP_KEY_K_Q 42u
#define XPP_KEY_CMD2_L 0x3cu
#define XPP_KEY_CMD2_R 0x3du
#define XPP_KEY_CMD2_PUSH 0x201fu
/* The AE-L and AF-L buttons and Delete reach the UI as notification codes,
 * the Fn button as the key code 32 (below X70_MENU_KEY_NOTIFICATION_MIN, so
 * lib/menu pairs its press and release). Measured in the X-T20 emulator with
 * the Focal menu open and in REC ("AF-L, AE-L, Fn1, Delete and the rear dial
 * push inside the Focal menu"). */
#define XPP_KEY_AE_LOCK 0x2023u
#define XPP_KEY_AF_LOCK 0x2024u
#define XPP_KEY_FN1 32u
#define XPP_KEY_DELETE 0x203cu
/* The rear command dial's press reaches the UI as 0x2025, not as the
 * catalog's CMD_PUSH (35): key index 31 (GPIO bank 0 bit 13, catalog
 * scanner row 6; the hardware log calls it the front dial's push) resolves to
 * 0x2025 in the stock key table at 0xec6e10, and no X-T20 key index yields 35. Stock's REC menu takes
 * 0x2025 as SET and pushes the focused row's child table. */
#define XPP_KEY_CMD_PUSH_REAR_DIAL 0x2025u
#define XPP_KEY_RL_AUTO 0x2020u
#define XPP_KEY_DRV_FILTER 0x2022u /* Control catalog drive dial row 63 has no debug key. */
#define XPP_KEY_DRV_PANO 0x502eu
/* Single, CL, CH, BKT1 and BKT2 (catalog rows 65 to 69): the detents that keep
 * the exposure mode, for which stock's Q stays open. */
#define XPP_KEY_DRV_ONE 0x5031u
#define XPP_KEY_DRV_BKT2 0x5035u
#define XPP_KEY_DRV_MOV 0x5036u
/* Mode controls whose press leaves a live picker: the auto lever and the drive dial. */
#define XPP_FOCAL_LIVE_PICKER_EXIT_KEYS \
    {XPP_KEY_RL_AUTO, XPP_KEY_DRV_FILTER}, {XPP_KEY_DRV_PANO, XPP_KEY_DRV_MOV}
#define XPP_FOCAL_Q_HOLD_MS 508u
/* The Focal page owns Q's keys and touches (focalized-ui/xpp/q_session.h). A Q
 * held this long on its grid opens EDIT/SAVE QUICK MENU. */
#define XPP_FOCAL_Q_SESSION 1
#define XPP_FOCAL_Q_EDIT_HOLD_MS 1500u

/* Native MY MENU table, persisted slots, and stock row bounds. */
#define XPP_MY_MENU_KEY 52u
#define XPP_MY_MENU_SELECT_FIRST 397u
#define XPP_MY_MENU_SLOT_FIRST 0x107u
#define XPP_MY_MENU_ITEM_NONE 0x52u
#define XPP_MY_MENU_CAPACITY 16u
#define XPP_MY_MENU_ADD_SETUP_SHOW_ID 601u
#define XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS 18u
#define XPP_MY_MENU_ADD_FOCUS_STOCK_ROWS 16u
#define XPP_MY_MENU_ADD_REC_STOCK_ROWS 10u
#define XPP_MY_MENU_ADD_FLASH_STOCK_ROWS 6u
#define XPP_MY_MENU_ADD_MOVIE_STOCK_ROWS 6u
#define XPP_MY_MENU_ADD_SETUP_STOCK_ROWS 7u
/* Rows one ADD ITEMS list holds: its stock rows plus every declared entry and page, the
 * most a card can offer there (I.Q., the largest stock group, has 18). Every top-level
 * mod row is a candidate, so a fixed smaller bound silently dropped a whole group.
 * my_menu.c asserts this covers XPP_MENU_ENTRIES + XPP_MENU_PAGES + the I.Q. stock rows. */
#define XPP_MY_MENU_ADD_MAX_ROWS 306u
#define XPP_MY_MENU_RANK_KEY 425u
#define XPP_MY_MENU_REMOVE_KEY 426u
#define XPP_MY_MENU_POSITION_PROPERTY 394u
#define XPP_MY_MENU_EDIT_PROPERTY 396u
#define XPP_MY_MENU_RAIL_MAX_ROWS 16u
#define XPP_MY_MENU_PARENT_MAX_ROWS 64u

/* REC tab selector, tab presentation, and stock MY MENU editing routes. */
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

/* VGLIB scene selector bytes and submission slots. */
#define XPP_FOCAL_LCD_SCENE 1u
#define XPP_FOCAL_EVF_SCENE 2u
#define XPP_FOCAL_MENU_SUBMIT_SLOT 3u
#define XPP_FOCAL_ENTRY_REDRAW_SLOT 4u

/* Menu editor table IDs, stock properties and DATE FORMAT row keys. */
#define XPP_FOCAL_EDITOR_INTERVAL_TABLE 221u
#define XPP_FOCAL_EDITOR_TIME_TABLE 423u
/* MOUNT ADAPTOR SETTING: the list of six lenses, the page of digits under
 * FOCAL LENGTH SETTING, the lens in use, stock's digit properties (hundreds,
 * tens, units: its setter writes the lens in use) and the lenses' focal
 * lengths in mm. Stock keeps one for LENS 5 and LENS 6 only. */
#define XPP_FOCAL_MOUNT_LENS_TABLE 226u
#define XPP_FOCAL_EDITOR_FOCAL_LENGTH_TABLE 413u
#define XPP_FOCAL_PROP_MOUNT_LENS 0x6cu
#define XPP_FOCAL_PROP_FOCAL_LENGTH_DIGITS 0x6fu
#define XPP_FOCAL_PROP_MOUNT_FOCAL_LENGTH 0x72u
#define XPP_FOCAL_MOUNT_LENS_SETTABLE 4u
#define XPP_FOCAL_EDITOR_TIME_SELECT_TABLE 320u
#define XPP_FOCAL_EDITOR_DATETIME_TABLE 319u
#define XPP_FOCAL_EDITOR_ISO_TABLE 225u
#define XPP_FOCAL_EDITOR_ISO_AUTO_TABLE 304u
#define XPP_FOCAL_PROP_DATE_FORMAT 77u
#define XPP_FOCAL_PROP_TIME_SELECT 83u
#define XPP_FOCAL_PROP_TIME_SIGN 85u
#define XPP_FOCAL_PROP_TIME_HOUR 86u
#define XPP_FOCAL_PROP_TIME_MINUTE 87u
#define XPP_FOCAL_PROP_LCD_BRIGHTNESS 63u
#define XPP_FOCAL_PROP_EVF_BRIGHTNESS 64u
#define XPP_FOCAL_PROP_LCD_COLOR 68u
#define XPP_FOCAL_PROP_EVF_COLOR 69u
/* EVF BRIGHTNESS: 0 AUTO, 1 MANUAL, which uses XPP_FOCAL_PROP_EVF_BRIGHTNESS. */
#define XPP_FOCAL_PROP_EVF_BRIGHTNESS_MODE 66u
#define XPP_FOCAL_PROP_SHUTTER_VOLUME 54u
#define XPP_FOCAL_PROP_SHUTTER_SOUND 55u
/* The displays ui_request_display_brightness and ui_request_display_color
 * take, and the brightness level that means AUTO. */
#define XPP_DISPLAY_OUTPUT_LCD 0xd1u
#define XPP_DISPLAY_OUTPUT_EVF 0xd2u
#define XPP_DISPLAY_BRIGHTNESS_AUTO 11u
/* ui_request_system_beep operations 11..13 play SHUTTER SOUND's SOUND 1..3
 * (stock's list calls 13 and 12 on rows SOUND 3 and SOUND 2). */
#define XPP_BEEP_SHUTTER_SOUND_1 11u
#define XPP_FOCAL_INTERVAL_PROPERTIES 435u, 436u, 437u, 438u
/* NUMBER OF TIMES infinity: RECMENU_INTERVAL_TIMES_TBL (0xeb1180) row 0 is
 * key 0 with resource icon 0xff0005ce, then 999..1; selecting it stores
 * UI_SETP_INTERVAL_TIMES (438) as 0 at bank +0x3c (emulator-measured). */
#define XPP_FOCAL_INTERVAL_TIMES_INFINITY 1
#define XPP_FOCAL_DATE_ORDER_KEYS { 0, 2, 1 }

/* What stock's own screen does with a value list when the cursor moves, and
 * what BACK then leaves behind (Focal's X-T20 menu_model.c reads one fact per
 * table id). Every entry was measured on a stock 2.11 boot in the emulator;
 * the evidence is the emulator run in
 * work/opencode/xt20-bug-iso-oc-02/report.md, which lists, per list, the
 * settings-bank byte that changed on the move and whether it came back after
 * BACK (POWER MANAGEMENT's two lists in
 * work/opencode/xt20-bug-apo-oc-01/report.md). A list with no entry applies
 * on OK only, as before. */
#define XPP_FOCAL_LIST_APPLY_ON_OK 0u
#define XPP_FOCAL_LIST_PREVIEW_CANCEL 1u
#define XPP_FOCAL_LIST_PREVIEW_KEEP 2u
#define XPP_FOCAL_LIST_PREVIEW_FACTS \
    /* I.Q.: image size, image quality, raw recording, grain effect, dynamic */ \
    /* range, highlight tone, shadow tone, color, sharpness, noise reduction, */ \
    /* long-exposure NR, lens modulation optimizer, color space */ \
    {184u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {185u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {186u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {188u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {189u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {191u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {192u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {193u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {194u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {195u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {196u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {197u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {198u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* AF/MF SETTING's leaf value lists (tables 204..217) */ \
    {204u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {205u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {206u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {208u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {210u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {212u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {213u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {214u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {215u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {217u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* MOUNT ADAPTOR SETTING's lens list: the cursor puts the lens in use, */ \
    /* BACK leaves it, and every row of a lens's page works on that lens */ \
    {XPP_FOCAL_MOUNT_LENS_TABLE, XPP_FOCAL_LIST_PREVIEW_KEEP}, \
    /* The ISO list (previous task's evidence, restated here) */ \
    {XPP_FOCAL_EDITOR_ISO_TABLE, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* SET UP > SOUND SET-UP: AF BEEP VOL., SELF-TIMER BEEP VOL., OPERATION */ \
    /* VOL., SHUTTER VOLUME, SHUTTER SOUND, PLAYBACK VOLUME */ \
    {326u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {327u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {328u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {329u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {330u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {331u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* SHOOTING SETTING > ISO > AUTO1: the ISO AUTO editor's DEFAULT */ \
    /* SENSITIVITY, MAX. SENSITIVITY and MIN. SHUTTER SPEED lists */ \
    {410u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {411u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {412u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* SET UP > POWER MANAGEMENT (table 245, property 74): AUTO POWER OFF */ \
    /* (table 358, property 75, six values, settings bank 0 byte 0x90) and */ \
    /* PERFORMANCE (table 359, property 388, settings bank 0 byte 0xf7) */ \
    {358u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {359u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    /* The page the earlier probe reached by row count instead: SET UP row */ \
    /* 0x43 opens table 246, whose first two lists are tables 360 and 361 */ \
    {360u, XPP_FOCAL_LIST_PREVIEW_CANCEL}, \
    {361u, XPP_FOCAL_LIST_PREVIEW_CANCEL},

/* Menu and Fn row metadata from their stock table headers and resources. */
#define XPP_MENU_SETUP_POPUP 0x34bu
#define XPP_FOCAL_MF_ASSIST_TABLE 211u
#define XPP_FOCAL_MF_STANDARD_TABLE 288u
#define XPP_FOCAL_FN_ISO_AUTO_TABLE 100u
#define XPP_FOCAL_QUALITY_FN_ICONS { 0xff000435u, 0xff000436u, 0xff000437u, 0xff000438u, 0xff000439u }
/* The stock and linked icon records use a 12-bit resource index. */
#define XPP_FOCAL_ROW_ICON_INDEX_LIMIT 0x1000u
#define XPP_FOCAL_MENU_ACTIVATE_EVENT 0x10
#define XPP_FOCAL_FN_APPLY_FLAGS 0xf000u
#define XPP_FOCAL_WB_SHIFT_MIN (-9)
#define XPP_FOCAL_WB_SHIFT_MAX 9

/* Q assignment table IDs, properties, artwork word, and grid width. */
#define XPP_FOCAL_Q_ASSIGN_BADGE_WORD 4u
#define XPP_FOCAL_Q_COLUMNS 4u

/* The display customization checklist stores a hidden item as its OFF key. */
#define XPP_FOCAL_CHECKLIST_ON_KEY 0u
#define XPP_FOCAL_CHECKLIST_OFF_KEY 1u

/* Grouped shooting sections in stock tab and row-key order. */
#define XPP_FOCAL_SHOOTING_SECTIONS \
    {"IMAGE QUALITY", 0u, 0, {0x3d, 0x3f, 0xc8, 0x5e, 0xca, 0x5f, 0x5d, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"EXPOSURE", 2u, 0, {0x36, 0x00, 0x16, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"IMAGE PROCESSING", 0u, 1, \
        {0x1f, 0x18, 0xc9, 0x19, 0x1d, 0x1e, 0x03, 0x1c, 0x20, 0x60, 0x61, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"AF/MF SETTING", 1u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"LENS SETTING", 2u, 0, {0x3c, 0x0b, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"SHOOTING SETTING", 2u, 1, {0x2d, 0x8c, 0x87, 0x53, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"FLASH SETTING", 3u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"MOVIE SETTING", 4u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}},

/* Maximum stock string property width for the menu keyboards below. */
#define XPP_FOCAL_TEXT_BYTES 256u

/* Stock keyboard and layer tables: ID, property, edit/read length, flags, title and fixed text. */
#define XPP_FOCAL_TEXT_FIELDS \
    {464, 0x3cc, 4, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x901, 0, "0000.JPG"}, \
    {465, 0x3cb, 3, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x902, '_', "0000.JPG"}, \
    {467, 0x216, 50, 0x32, 0, 0xad7, 0, 0}, \
    {550, 0x216, 50, 0x32, 0, 0xad7, 0, 0}, \
    {551, 0x216, 50, 0x32, 0, 0xad7, 0, 0}, \
    {552, 0x216, 50, 0x32, 0, 0xad7, 0, 0}, \
    {468, 0x217, 50, 0x32, 0, 0xad9, 0, 0}, \
    {553, 0x217, 50, 0x32, 0, 0xad9, 0, 0}, \
    {554, 0x217, 50, 0x32, 0, 0xad9, 0, 0}, \
    {555, 0x217, 50, 0x32, 0, 0xad9, 0, 0},

/* DISPLAY REC values, stock toast captions and measured stock toast geometry. */
#define XPP_FOCAL_PROP_DISPLAY_REC 0x325u
#define XPP_FOCAL_DISPLAY_REC_LCD 0u
#define XPP_FOCAL_DISPLAY_REC_EVF 1u
#define XPP_FOCAL_DISPLAY_REC_EYE 2u
#define XPP_FOCAL_BANNER_LCD_CAPTION 0x366u
#define XPP_FOCAL_BANNER_EVF_CAPTION 0x367u
#define XPP_FOCAL_BANNER_EYE_CAPTION 0x369u
#define XPP_FOCAL_BANNER_LCD_METRICS { 90.0f, 298.0f, 540.0f, 32.0f, 28u }
#define XPP_FOCAL_BANNER_EVF_METRICS { 90.0f, 335.0f, 540.0f, 36.0f, 31u }
#define XPP_FOCAL_BANNER_MS 3350u

/* Focal stock menu table and rail facts. MY MENU is the optional final tab. */
#define XPP_FOCAL_SETUP_TAB_KEY 51u
#define XPP_FOCAL_MENU_TABS \
    { 46u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 47u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 48u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 49u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 50u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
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
#define XPP_FOCAL_MENU_RESET_TABLE 325u
#define XPP_FOCAL_MENU_CUSTOM_PICKER_TABLE 200u
#define XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE 343u
#define XPP_FOCAL_MENU_MAX_ROWS 306u
/* The strings stock's own confirmation dialog draws, from the stock text catalog (base
 * pointer at 0x2924fb8; 8-byte records whose text is UTF-16 with ASCII bytes as 0xe100+n).
 * Each row whose OK opens stock's dialog names its strings by the row's stock caption text
 * id (stable when mod rows are inserted around it): title, first line (0 = none), second
 * line (0 = none), accept and cancel buttons.
 * The ids are the ones stock's dialog itself resolved while it was up (emulator probe,
 * 2026-12-02): FORMAT 0x342 (SD-card glyph + "FORMAT OK?") / 0x344 "ERASE ALL DATA" /
 * 0x34b "OK" / 0x34c "CANCEL"; the resets 0x349/0x34a and 0x347/0x348 with the same
 * buttons. Titles are the plain text ids stock drew (0x9a5, 0x345, 0x346), so no leading
 * artwork reaches the title bar. */
#define XPP_CONFIRM_DIALOGS \
    XPP_CONFIRM_DIALOG(0x7cbu, 0x9a5u, 0x342u, 0x344u, 0x34bu, 0x34cu) \
    XPP_CONFIRM_DIALOG(0x82bu, 0x345u, 0x349u, 0x34au, 0x34bu, 0x34cu) \
    XPP_CONFIRM_DIALOG(0x82cu, 0x346u, 0x347u, 0x348u, 0x34bu, 0x34cu)
#define XPP_CONFIRM_DIALOG(caption, title, first, second, accept, cancel) \
    { (caption), (title), (first), (second), (accept), (cancel) },
/* C_REC_MENU owns the confirmation, calibration job and result notice. */
#define XPP_FOCAL_NATIVE_DIALOG_FIRST 0x1cu
#define XPP_FOCAL_NATIVE_DIALOG_LAST 0x1eu
/* The title and unused entry key in the native MY MENU table. */
#define XPP_FOCAL_MENU_MY_TITLE 0x5c1u
#define XPP_FOCAL_MENU_MY_EMPTY_KEY 0x66u
#define XPP_FOCAL_MENU_ROWS_PER_PAGE 8u
#define XPP_FOCAL_MENU_TAB_CAPACITY 7u
#define XPP_FOCAL_MENU_FIXED_TABS 6u
#define XPP_FOCAL_MENU_MY_TAB 6u
#define XPP_FOCAL_SECTION_PROPERTY 6u
#define XPP_FOCAL_AXIS_MIN_ROWS 3u
#define XPP_FOCAL_VALUE_MAX_WIDTH 200u
/* lib/focal/xpp-menu-model/xpp/q.c: the stock Q table (QUICK_SELECTABLE_TBL at 0xeac4b8,
 * id 2, property 6, 16 rows in reading order) whose rows are the Q tiles. Row
 * resources' word 0 names the tile; a value record's words 3 and 4 carry up
 * to two stock 0xff value artwork ids, word 2 the caption; stock's row state
 * bytes follow the menu node at +32. The facts below are the special cases
 * that file reads (the X-T20 Q screen, focalized-ui/xt20_q_screen.c, read the
 * same numbers before it moved). */
#define XPP_FOCAL_Q_TABLE 2u
/* Immutable ROM table of all Q-selectable settings (QUICK_SELECTABLE_TBL at
 * 0xeac4b8, property 6): always populated from boot even before Q opens in REC
 * and even when a tile is removed or replaced by a mod. */
#define XPP_FOCAL_Q_SELECTABLE_TABLE 3u
#define XPP_FOCAL_Q_TILES 16u
#define XPP_FOCAL_Q_SECTION_PROPERTY XPP_FOCAL_SECTION_PROPERTY
#define XPP_FOCAL_Q_TITLE_WORD 0u
#define XPP_FOCAL_Q_CAPTION_WORD 2u
#define XPP_FOCAL_Q_ART_WORD 3u
#define XPP_FOCAL_Q_MAX_VALUES 64u
#define XPP_FOCAL_Q_STATE_OFFSET 32u
/* A value row that names no setting. */
#define XPP_FOCAL_Q_PROP_NONE 0x1b0u
/* The custom-setting slot's value is the selected custom bank, not a property. */
#define XPP_FOCAL_Q_PROP_CUSTOM_SETTING 0x26u
/* IMAGE SIZE's artwork-only records: the size class stands in when it cannot
 * be drawn. */
#define XPP_FOCAL_Q_PIXEL_L_LAST 4u
#define XPP_FOCAL_Q_PIXEL_M_LAST 8u
/* ISO's automatic choices (AUTO .. AUTO 6400) compose their artwork from the
 * automatic ISO property's own row in table 0x36, field 6. */
#define XPP_FOCAL_Q_PROP_ISO 0x220u
#define XPP_FOCAL_Q_PROP_ISO_AUTO 0x23du
#define XPP_FOCAL_Q_ISO_AUTO_FIRST 0x20u
#define XPP_FOCAL_Q_ISO_AUTO_LAST 0x22u
#define XPP_FOCAL_Q_ISO_TABLE 0x36u
#define XPP_FOCAL_Q_ISO_FIELD 6u
/* A mod Q value's icon word: the mod's declared label names it. */
/* Stock Q value artwork files: the GVFF container's magic word (the ink probe
 * skips the canvas plate, their first path). Stock spaces a value's icon and
 * number 8 pixels apart, as its own Q screen shows them; the shared value
 * draws the same spacing between the trimmed pieces. */
#define XPP_FOCAL_Q_GVFF_MAGIC 0x46465647u
#define XPP_FOCAL_Q_VALUE_GAP 8u
#define XPP_FOCAL_Q_MOD_ICON_TAG 0xff00f000u
#define XPP_FOCAL_Q_MOD_ICON_MASK 0xfffff000u
/* Stock's override icons (0x024fac70): the setting another control holds. */
#define XPP_FOCAL_Q_PROP_QUALITY 0x1cau
#define XPP_FOCAL_Q_PROP_FOCUS 0x20au
#define XPP_FOCAL_Q_PROP_FOCUS_MOVIE 0x20cu
#define XPP_FOCAL_Q_PROP_FOCUS_AREA 0x2f1u
#define XPP_FOCAL_Q_PROP_FACE_DETECT 0x320u
#define XPP_FOCAL_Q_RECORD_MODE_MOVIE 0x2cu
/* The face-detect mode byte of the input settings block (0x024fac70). */
#define XPP_FOCAL_Q_MANUAL_FOCUS_MODE 0u
#define XPP_FOCAL_Q_RAW_QUALITY_KEY 4u
#define XPP_FOCAL_Q_FACE_METERING_KEY 0u
/* Second BL to metering_adjust_scene_report (0x1751b08) at 0x1752ff4, word
 * c3faffeb, read from the registered image: r0=r6 job, r1=r8 input,
 * r2=fp-0x304 report. The capture meter path alternate to the live
 * processor's metering_scene_report_call (targets/xt20-211.json). */
#define XPP_METERING_SCENE_REPORT_CALL2 0x1752ff4u
/* BL 0x174bb90 at 0x1753038 in the capture meter path: r0 = sxth chosen
 * halfword (fp-0xc2/-0xc4), stack args from job+0x1c.., read from image. */
#define XPP_METERING_CAPTURE_SOLVE_CALL 0x1753038u
/* Stock interval start (disassembled): busy gate, setp_set STATUS=1 +
 * COUNT=0, menu_request_op(2, 0x25), ui_record_control_dispatch_candidate;
 * returns -1/2 when accepted, else clears STATUS/COUNT itself. Its two
 * setp_set calls were traced at 0x1426a64/0x1426a74 during stock END. */
#define XPP_INTERVAL_START_FUNCTION 0x1426a30u
#define XPP_METERING_CAPTURE_SOLVE_TARGET_LO 0xbb90u
#define XPP_METERING_CAPTURE_SOLVE_TARGET_HI 0x174u
#define XPP_FOCAL_Q_FACE_MODE_EXCLUDED 2u
#define XPP_FOCAL_Q_FACE_FOCUS_AREA_LIMIT 2u
#define XPP_FOCAL_Q_FACE_MODE_OFFSET 0x9au
#define XPP_FOCAL_Q_ICON_FACE_PHOTOMETRY 0xff000252u
#define XPP_FOCAL_Q_ICON_MF 0xff000253u
#define XPP_FOCAL_Q_ICON_RAW_SIZE 0xff000254u
#define XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE 493u
#define XPP_FOCAL_FN_KELVIN_TABLE 104u
/* These screens use stock's own draw and input transaction. */
#define XPP_FOCAL_STOCK_SCREENS \
    187, XPP_WB_TABLE_ID, 199, 204, 227, 228, 318, 322, 347, 404, 460, \
    424, 425, XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE, XPP_FOCAL_FN_KELVIN_TABLE, \
    508, 509, 510, 511, 512, 513
/* Native 80x48 Q editor badges for DYNAMIC RANGE and COLOR. */
#define XPP_ASSIGN_D_RANGE_ICON 0xff00061fu
#define XPP_ASSIGN_COLOR_ICON 0xff000623u
/* The same badges of the settings a mod row without artwork belongs to. */
#define XPP_ASSIGN_FILM_ICON 0xff00061du
#define XPP_ASSIGN_MF_ASSIST_ICON 0xff00062au
#define XPP_ASSIGN_MOVIE_ICON 0xff000632u
#define XPP_ASSIGN_BRIGHTNESS_ICON 0xff000635u
#define XPP_ASSIGN_RAW_ICON 0xff000639u
/* SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING: the stock camera body
 * that page draws beside its eight buttons, and the focused button's marker.
 * The body is the stock GVFF vector 0xff000113 (416x384, payload sha256
 * 2ac2892f…): zeroing its payload in the running image removes the body from
 * that page (emulator, 2026-12-01). The boxes are that page's markers as the
 * LCD shows them, in stock's button order (Fn1..Fn5, AE-L, AF-L, R-DIAL), and
 * the diagram's box is where the page draws the body (x 61..528, y 60..443). */
/* Stock functions of the Fn chooser (table 461) and of the Q editor's list (460) by key: the tab
 * and heading the assignment sheet shows them under. The empty choice has no place. */
#define XPP_FN_ASSIGNMENT_PLACES \
    {0x08u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x26u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x09u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x19u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x0au, FOCALIZED_ASSIGNMENT_IMAGE, "FILE"}, {0x0bu, FOCALIZED_ASSIGNMENT_IMAGE, "FILE"}, \
    {0x0cu, FOCALIZED_ASSIGNMENT_IMAGE, "FILE"}, {0x30u, FOCALIZED_ASSIGNMENT_IMAGE, "GRAIN"}, \
    {0x16u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, {0x3eu, FOCALIZED_ASSIGNMENT_FOCUS, 0}, \
    {0x14u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, {0x15u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, \
    {0x1au, FOCALIZED_ASSIGNMENT_FOCUS, 0}, {0x11u, FOCALIZED_ASSIGNMENT_FOCUS, "WHILE PRESSED"}, \
    {0x10u, FOCALIZED_ASSIGNMENT_FOCUS, "WHILE PRESSED"}, \
    {0x00u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x02u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x18u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x0du, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x2eu, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x04u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x0eu, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x21u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x37u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x0fu, FOCALIZED_ASSIGNMENT_SHOOTING, "WHILE PRESSED"}, \
    {0x12u, FOCALIZED_ASSIGNMENT_SHOOTING, "WHILE PRESSED"}, \
    {0x2bu, FOCALIZED_ASSIGNMENT_FLASH, 0}, {0x2cu, FOCALIZED_ASSIGNMENT_FLASH, 0}, \
    {0x2du, FOCALIZED_ASSIGNMENT_FLASH, 0}, \
    {0x35u, FOCALIZED_ASSIGNMENT_MOVIE, 0}, \
    {0x2fu, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}, {0x1du, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}, \
    {0x40u, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}, {0x3fu, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}
#define XPP_Q_ASSIGNMENT_PLACES \
    {0x07u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x03u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x02u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x08u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x09u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x0au, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x0bu, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x04u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, \
    {0x00u, FOCALIZED_ASSIGNMENT_IMAGE, 0}, {0x05u, FOCALIZED_ASSIGNMENT_IMAGE, "FILE"}, \
    {0x06u, FOCALIZED_ASSIGNMENT_IMAGE, "FILE"}, {0x1fu, FOCALIZED_ASSIGNMENT_IMAGE, "GRAIN"}, \
    {0x0du, FOCALIZED_ASSIGNMENT_FOCUS, 0}, {0x20u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, \
    {0x10u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, {0x13u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, \
    {0x22u, FOCALIZED_ASSIGNMENT_FOCUS, 0}, \
    {0x01u, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x0cu, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x1au, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, {0x1du, FOCALIZED_ASSIGNMENT_SHOOTING, 0}, \
    {0x0eu, FOCALIZED_ASSIGNMENT_FLASH, 0}, {0x14u, FOCALIZED_ASSIGNMENT_FLASH, 0}, \
    {0x0fu, FOCALIZED_ASSIGNMENT_MOVIE, 0}, {0x16u, FOCALIZED_ASSIGNMENT_MOVIE, 0}, \
    {0x17u, FOCALIZED_ASSIGNMENT_SETUP, 0}, {0x18u, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}, \
    {0x19u, FOCALIZED_ASSIGNMENT_SETUP, "SCREEN"}
#define XPP_FN_CHOICE_NONE 0x39u
/* The tabs' pictograms in the stock font: IN USE, I.Q., AF/MF, SHOOTING, FLASH, MOVIE, SET UP. */
#define XPP_ASSIGNMENT_TAB_GLYPHS {0xf112u, 0xf055u, 0xf18au, 0xf02au, 0xf205u, 0xf1c9u, 0xf300u}
#define XPP_FN_BUTTON_TABLE 348u
#define XPP_FN_CHOOSER_TABLE 461u
/* LARGE INDICATORS DISP. SETTING: rows L1..R4 (keys 2..9) open one value table on UI_SETP_INF_SET_LEFT1, and
 * stock picks the slot from ui_info +0x82b5, the key of the row it has open (written at 0x142fd18 and 0x1433c4c).
 * The property's getter case (0x1500b30) and apply case (0x14fcb7c) turn that key into the slot's own property
 * through 0xbf06b8: 2 -> 0x17a (LEFT1) .. 9 -> 0x181 (RIGHT4). */
#define XPP_LARGE_INDICATOR_TABLE 346u
#define XPP_LARGE_INDICATOR_PROPERTY 0x17au
#define XPP_LARGE_INDICATOR_SLOTS 8u
#define XPP_LARGE_INDICATOR_FIRST_KEY 2u
#define XPP_UI_INFO_LARGE_INDICATOR ((volatile unsigned char *)(ui_info + 0x82b5))
#define XPP_FN_DIAGRAM_ARTWORK 0xff000113u
#define XPP_FN_DIAGRAM_FIRST_PATH 4u
#define XPP_FN_DIAGRAM_LEFT 61
#define XPP_FN_DIAGRAM_TOP 60
#define XPP_FN_DIAGRAM_WIDTH 467
#define XPP_FN_DIAGRAM_HEIGHT 384
/* Match the shared X70 page's first row while retaining the stock body position. */
#define XPP_FN_ROWS_TOP 72
/* Focal solid paint channels for the stock marker color in XPP scanout. */
#define XPP_FN_MARKER_RED 0x78u
#define XPP_FN_MARKER_GREEN 0xdcu
#define XPP_FN_MARKER_BLUE 0x00u
/* The marker of each button, in the diagram's own coordinates: x, y, w, h. */
#define XPP_FN_MARKERS \
    {132, 38, 13, 4}, {315, 302, 23, 10}, {308, 309, 10, 24}, {335, 309, 10, 24}, \
    {315, 330, 23, 10}, {281, 235, 8, 8}, {333, 236, 8, 8}, {298, 237, 26, 6}
/* DELETE, which stock does not list: the left one of the two round buttons beside the finder. */
#define XPP_FN_DELETE_MARKER {145, 236, 8, 8}
/* The native 8-row list renderers have page predicates and sprites for 1–9. */
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
#define XPP_ASSIGN_PAGE_FIRST_ICON 0xff000023u
#define XPP_ASSIGN_SLASH_ICON 0xff000017u
#define XPP_ASSIGN_ZERO_ICON 0xff000001u
/* SCREEN SET-UP row 8 (setup_show_table): FRAMING GUIDELINE. */
#define XPP_SCREEN_FRAMING_GUIDELINE_KEY 0xe6u
/* UI_SETP_OSD_FRAME: SCREEN SET-UP's stock FRAMING GUIDELINE choice list. */
#define XPP_SETP_OSD_FRAME 0xf1u
/* FRAMING GUIDELINE value icons, SETUP_OSD_FRAME_TBL resource word 1. */
#define XPP_SCREEN_FRAMING_FIRST_ICON 0xff0005d5u
#define XPP_SCREEN_FRAMING_LAST_ICON 0xff0005d7u
/* SHOOTING SETTING row 8 (RECMENU_REC_TBL): MOUNT ADAPTOR SETTING. */
#define XPP_SHOOTING_MOUNT_ADAPTOR_KEY 0x0bu
/* Native per-value captions include Color Chrome's film-owned state. */
#define XPP_MENU_DRAW_LABEL 1
#define XPP_MENU_LAYOUT 1
/* lib/menu/xpp-assignments: mod Fn/Q assignments are the "xpp_assignments" section of
 * FUJIMOD/SETTINGS.JSN, by entry title, so a card build that adds or reorders entries keeps them. */
#define XPP_MENU_ASSIGN_PERSIST 1
#define XPP_MENU_OPEN_LOOKUP_RETURN 0x138ed54u
#define XPP_FOOTER_TEXT_CALLER 0x246c730u
#define XPP_FOOTER_TEXT_TYPE 9
#define XPP_FOOTER_EXIT_TEXT 0x94eu
#define XPP_FOOTER_BACK_TEXT 0x467u
/* fn_overview_assignment_objects: 0x54-byte objects per Fn button (three states, then a stock fallback draw). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 4u
/* PHOTOMETRY menu and REC packets. See lib/menu-stock-choices/photometry/native-icon-readers.md. */
#define XPP_SETP_PHOTOMETRY 0x2d3u
#define XPP_PHOTOMETRY_MENU 1
#define XPP_HIGHLIGHT_INFO_MULTI_ICON 0xff000370u
#define XPP_HIGHLIGHT_REC_LCD_MULTI_ICON 0xff000161u

/* focus-peaking: 0x1802988 calls lv_display_prepare (0x16ada50), returning here.
 * Passive LCD/EVF graph traces and exact X-T20 2.11 bytes: focus-peaking/xpp/xt20-handoff.md. */
#define XPP_PEAKING_CALLER_RETURN 0x0180298cu
/* Preserve the existing banded peaking path and live input layout. */
#define XPP_PEAKING_FOCUS_MODE (input_settings[0x48u])
#define XPP_PEAKING_MF_ASSIST_OFFSET 0x4f5u
#define XPP_PEAKING_MF_PEAK_LEVEL_OFFSET 0x4f7u
/* Completed video-plane publication calls lv_display_scale; see lib/screen/xpp/live-stretch/README.md. */
#define XPP_LIVE_VIDEO_SCALE_RETURN 0x016adfc0u
/* WHITE BALANCE shift map: stock gradient resource 0xff000085, 300 by 300 (`resource_size`
 * 0x26697b0 reports {width,height} = {300,300}, kind 2). A stock OSD object record at
 * 0x0026b51f0 holds this id with extent 0x012c012c, and the payload (46892 bytes, sha256
 * 8f85326f9fcf68e5c78b14f78a397cd5e8ec9962e0a6b6fb48c57f6822dab0c8) is byte-identical to the
 * X70's shift map 0xff000270 (decomp/mods/focalized-ui/assets/resources-x70-110.json). */
#define XPP_WB_SHIFT_MAP_ART 0xff000085u
#define XPP_WB_TUNING_R 0x1f0u
#define XPP_WB_TUNING_B 0x1fdu
/* RECMENU_WB_TBL (0xeb0648) dispatches custom measurement for keys 1–3
 * and opens the color-temperature table for key 4. */
#define XPP_WB_TABLE_ID 190u
#define XPP_WB_CUSTOM_FIRST 1u
/* custom-wb-shift: the camera's 2D WB SHIFT grid inside EDIT/SAVE CUSTOM SETTING
 * (SM 0x47 state 8 <-> state 0x0c, cloned grid subtrees, dirty check). Used on
 * an X-T20 2.11 on 2026-11-17; decomp/mods/custom-wb-shift/NOTES.md. */
#define XPP_CUSTOM_WB_NATIVE_GRID 1
/* The C1-C7 pairs are in the wb_shift_slots section of FUJIMOD/SETTINGS.JSN.
 * Pairs that earlier versions left in the custom record are only read. */
#define XPP_CUSTOM_WB_SD_SETTINGS 1
#define XPP_CUSTOM_WB_RECORD_PAIRS 1
#define XPP_UI_SETP_MOVIE_REC XPP_SETP_MOVIE_REC
#define XPP_UI_SHOOTING_SETTINGS_REQUEST 0x020c0000u
/* Live picker fields in the active settings bank and its previous-value mirror.
 * WB mode and Kelvin stores: 0xbc4bb4 and 0xbc4d94. Film and filter stores:
 * 0xbc70ac, 0xbc728c and 0xbc746c. */
#define XPP_LIVE_WB_OFFSET 0x100u
#define XPP_LIVE_WB_KELVIN_OFFSET 0x101u
/* The WB shift of each type: UI_SETP_WB_TUNING_R_AUTO (0x1f1) and _B_AUTO
 * (0x1fe) onward, 12 types each, interleaved R and B bytes. backup_set_field
 * cases 0xbc4d9c (R, AUTO) .. 0xbc6170 (B, UNDERWATER). */
#define XPP_LIVE_WB_SHIFT_OFFSET 0x102u
#define XPP_LIVE_WB_SHIFT_TYPES 12u
#define XPP_LIVE_WB_PROPERTY 0x1acu
/* INPUT rebuild 0xc1a0d4 reads and writes this auxiliary property. Its
 * canonical reload would discard the transient fields written by SETPARAM. */
#define XPP_LIVE_REBUILD_AUX_PROPERTY 0x31du
#define XPP_LIVE_WB_KELVIN_PROPERTY XPP_SETP_KELVIN
#define XPP_LIVE_FILM_OFFSET 0x124u
#define XPP_LIVE_FILM_FILTER_1_OFFSET 0x125u
#define XPP_LIVE_FILM_FILTER_2_OFFSET 0x126u
#define XPP_WB_KELVIN 4u
/* MENU THEME: recorded LCD/EVF objects and X-T20 2.11 BL sites; see
 * menu-theme/xpp/README.md for per-caller evidence and excluded artwork.
 * List artwork at LR 0x2411c90; row arrows at 0x2413bec..0x2413d74. */
#define XPP_MENU_THEME_BACKGROUND_ART 0xff00008eu
#define XPP_MENU_THEME_POPUP_ART 0xff000050u
#define XPP_MENU_THEME_ARROW_ICON 0xff0000a7u
#define XPP_MENU_THEME_SUBLIST_ART 0xff00004cu
/* Menu dispatcher 0x23fe258 calls the sublist renderer for descriptor kind 3.
 * Kind 0 covers the main tab renderer and the verified I.Q. choice panels. */
#define XPP_MENU_THEME_SUBLIST_KIND 3
#define XPP_MENU_THEME_LIGHT_TABLE_IDS {0, 1, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0xb8, 0xc9}
#define XPP_MENU_THEME_SPANS \
    {0x2409f88, 0x2409f89, TITLE},        /* SET-UP title, text at (90,15) */ \
    {0x240ac08, 0x240ac09, POPUP_PANEL},  /* SET-UP popup ff000050, 405x411 */ \
    {0x24119e4, 0x2411c89, TITLE},        /* list title and page numbers at y=15 */ \
    {0x2411c90, 0x2411c91, BACKGROUND},   /* list artwork ff00008e, 640x480 */ \
    {0x2411e74, 0x2411e75, POPUP_PANEL},  /* ff000050, 405x411 at (235,27) */ \
    {0x2411ea8, 0x24123c9, LABEL},        /* eight 330x32 labels, y=68+48*row */ \
    {0x2412dd8, 0x2413bb5, VALUE},        /* eight 150x32 values at x=468 */ \
    {0x2413bec, 0x2413d75, ARROW},        /* eight ff0000a7 arrows at x=618 */ \
    {0x246c730, 0x246c741, FOOTER},       /* EXIT text and BACK icon, y=450/447 */ \
    {0x246f9b0, 0x24701b1, POPUP_TEXT},   /* popup choices, 330x32 at x=53 */ \
    {0x247157c, 0x247157d, BAND},         /* popup selection, 364x42 */ \
    {0x2471ad8, 0x2472859, POPUP_TEXT},   /* popup choice values, 100x32 at x=300 */ \
    {0x2473a88, 0x2473a89, BAND},         /* list selection, 534x42; category edge excluded */ \
    {0x24748b0, 0x24748b1, BAND},         /* SET-UP list selection, 551x42 */ \
    {0x2474de4, 0x2474de5, POPUP_TEXT},   /* SET-UP popup choice, 330x32 */ \
    {0x24773cc, 0x24773cd, BAND},         /* SET-UP popup selection, 364x42 */ \
    {0x247d538, 0x247dba9, LABEL},        /* SET-UP strings, 330x32 at x=103 */ \
    {0x247f970, 0x24802f5, VALUE},        /* SET-UP values, 150x32 at x=468 */ \
    {0x24094c4, 0x2409719, PAGE_NUMBER | LIGHT_ONLY}, \
    {0x2409768, 0x2409f59, SUBLIST_TITLE | LIGHT_ONLY}, \
    {0x240a3f4, 0x240a3f5, SUBLIST_BACKGROUND | LIGHT_ONLY}, \
    {0x245fcfc, 0x245fcfd, FOOTER | LIGHT_ONLY}, \
    {0x245feec, 0x245feed, FOOTER | LIGHT_ONLY}, \
    {0x2471628, 0x24719a1, BAND | LIGHT_ONLY}, \
    {0x24728e4, 0x247302d, POPUP_TEXT | LIGHT_ONLY}, \
    {0x2473094, 0x2473381, ARROW | LIGHT_ONLY}, \
    {0x2474cb8, 0x2476001, POPUP_TEXT | LIGHT_ONLY}, \
    {0x2477340, 0x24787a5, BAND | LIGHT_ONLY}, \
    {0x247dc08, 0x247de51, ARROW | LIGHT_ONLY},
#define XPP_MENU_THEME_CALLERS_VERIFIED 1
/* SET-UP root popups use its lookup key 0x33 with the stock SET-UP popup kind.
 * The native draw context tests the low byte against the parent (xt20-polish.md). */
#define XPP_MENU_SETUP_ROOT_POPUP 0x333
#define XPP_SETUP_ROOT_OPTION_HEAD { XPP_MENU_SETUP_ROOT_POPUP }
/* Stock I.Q. headers in the X-T20 2.11 image: recmenu_highlight_table 0xe91260
 * word 0 = 0x01ed002e, shadow 0xebd5bc = 0x01ee002e, dynamic range
 * 0xe8d6d8 = 0x01e0002e. recmenu_image_table rows 0xea1ca0 identify the
 * HIGHLIGHT/SHADOW/DYNAMIC RANGE keys 0x1d/0x1e/0x19. */
#define XPP_SETP_HIGHLIGHT 0x1ed
#define XPP_SETP_SHADOW 0x1ee
#define XPP_SETP_DRANGE 0x1e0

/* Native film bracketing carrier. See custom-settings-bkt/NOTES.md. */
/* SHOOTING SETTING row 1 in RECMENU_REC_TBL. */
#define XPP_SHOOTING_BKT_ROW_KEY 0x85u
#define XPP_AE_BKT_DRIVE 4u
#define XPP_AE_BKT_OPERATION 2u
#define XPP_BKT_REQUEST_FRAME_OFFSET 0x18f0u
#define XPP_BKT_REQUEST_MEMBER_OFFSET 0x1d84u
#define XPP_BKT_METADATA_REQUEST_LINK_OFFSET 0x14u
#define XPP_BKT_FILM_DRIVE 5u
/* Still white balance inputs at 0x160957c..0x16095dc and 0x1609a38..0x1609a48.
 * RAW CONVERSION gets the exposure's unshifted AUTO triplet at 0x16715b4. */
#define XPP_BKT_REQUEST_DRIVE_OFFSET 0x414u
#define XPP_BKT_REQUEST_WB_SHIFT_OFFSET 0x428u
#define XPP_BKT_REQUEST_WB_CALIBRATION_OFFSET 0x838u
#define XPP_BKT_REQUEST_WB_CORRECTION_OFFSET 0x436u
#define XPP_BKT_REQUEST_WB_KELVIN_OFFSET 0x478u
#define XPP_BKT_REQUEST_WB_EXPOSURE_OFFSET 0xcf0u
#define XPP_BKT_REQUEST_WB_AUTO_GAINS_OFFSET 0xcd6u
#define XPP_BKT_REQUEST_WB_SENSITIVITY_OFFSET 0x18bcu
#define XPP_BKT_REQUEST_WB_MODE_OFFSET 0x27d4u
/* Still record: set, every later stage drops the record and writes no file. */
#define XPP_RECORD_CANCEL_OFFSET 0x2c93u
/* $INPUT, as record_settings_copy_site hands it over: byte offsets and values
 * from stock's own log text and name tables of each field's setter. */
#define XPP_RECORD_SETTINGS_FOCUS 0x48u         /* eModeFocus, stock's MODE_FOCUS_* names */
#define XPP_RECORD_FOCUS_AF_C 5u                /* CAF_MULTI, AREA, ZONE, CENTER; AF-S's are 1..4 */
#define XPP_RECORD_SETTINGS_SIZE 0x49u          /* eImageSize */
#define XPP_RECORD_SETTINGS_ASPECT 0x4du        /* eAspect */
#define XPP_RECORD_SETTINGS_QUALITY 0x4bu       /* eQuality */
#define XPP_RECORD_SETTINGS_RAW 0x4eu           /* eCcdRaw */
#define XPP_RECORD_SETTINGS_SHUTTER_TYPE 0x65u  /* eShutterType */
#define XPP_RECORD_SETTINGS_BURST_RATE 0x4ccu   /* eModeRecFps */
/* The fastest rate of the ordinary burst; 0x15ce480 sorts 3, 4 and 5 frames/s
 * into it, 8, 11 and 14 with the electronic shutter into the fast one, and
 * refuses the rest. */
#define XPP_RECORD_BURST_RATE_5 2u
/* input_record_mode's value for M (stock's MODE_RECORD_MANUAL). */
#define XPP_RECORD_MODE_MANUAL 0x24u
/* record_scene_brightness's copy: its size and the scene's Bv in 1/100 EV. */
#define XPP_SCENE_BRIGHTNESS_BYTES 0x32u
#define XPP_SCENE_BRIGHTNESS_OFFSET 0x16u
#define XPP_LENS_F_NUMBERS 128u
/* osd_record_state: the f-number the aperture label shows, 1/100. */
#define XPP_RECORD_STATE_F_NUMBER 0x1dau
#define XPP_RECORD_QUALITY_FINE 1u
#define XPP_RECORD_SHUTTER_ELECTRONIC 1u
/* backup_get dispatches these contiguous per-mode rows to bank +0x102..0x119. */
#define XPP_BKT_WB_RED_FIRST 0x1f1u
#define XPP_BKT_WB_BLUE_FIRST 0x1feu
#define XPP_BKT2_DRIVE_EVENT 0x5035u
#define XPP_SETP_BKT_SELECT 0x27eu
#define XPP_SETP_BKT2_TYPE 0x2c5u
#define XPP_BKT_FILM_CHOICE 2u
#define XPP_BKT_CUSTOM_SETTINGS_CHOICE 5u
#define XPP_BKT_FILM_ROW_KEY 3u
#define XPP_BKT_SELECT_ROWS(X) \
    X(0) X(1) X(XPP_BKT_FILM_CHOICE) X(4) X(3)
/* The index in the header of bkt1_setting_table and of its five stock popups. */
#define XPP_BKT_OPTION_HEAD { 0x354 }
#define XPP_BKT_PAGE_ROWS(X) \
    X(0, bkt_select_table) \
    X(1, bkt_ae_table) \
    X(2, bkt_iso_table) \
    X(XPP_BKT_FILM_ROW_KEY, bkt_film_table) \
    X(4, bkt_wb_table)
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x1d
#define XPP_TONE_CURVE_ROW_SHADOW 0x1e
/* Setting ordinals in the X-T20 2.11 UI_SETP_ name pool (facts menu_setting_names): STATUS_MOVIE_REC 989,
 * MOVIE_FPS 448, SHUTTER_SPEED 738, _M 740, SHUTTER_DIAL 745, SHUTTER_AUTOMANUAL 628. */
#define XPP_SETP_MOVIE_REC 0x3ddu
#define XPP_SETP_MOVIE_FPS 0x1c0u
#define XPP_SETP_SHUTTER_SPEED 0x2e2u
#define XPP_SETP_SHUTTER_SPEED_M 0x2e4u
#define XPP_SETP_SHUTTER_DIAL 0x2e9u
#define XPP_SETP_SHUTTER_AUTOMANUAL 0x274u
/* Q assignment keys 8/9/35 in RECMENU_QMENU_SELECT1_TBL, and corresponding
 * QUICK_SELECTABLE_TBL items. NONE uses stock child UIMENUCOM_QUICKMENU_NONE_TBL. */
#define XPP_TONE_CURVE_QUICK 1
#define XPP_Q_CHOICE_HIGHLIGHT 8u
#define XPP_Q_CHOICE_SHADOW 9u
#define XPP_Q_CHOICE_NONE 35u
#define XPP_Q_ITEM_NONE 0x66u
#define XPP_TONE_ROW_DRANGE 0x19
/* setp_conv_tables 0xf6f0c8: HIGHLIGHT/SHADOW columns 3 hold 40,30,20,10,
 * 0,-10,-20 (tenths), so key = 4 - value over -2..+4. Popup editor only. */
/* tone-curve/xpp: the X-T20's live-view step, as stock's own I.Q. popup runs it. rec_setparam
 * (0x14970f8, the REC parameter request; target symbol) makes reccont rebuild live view's tone
 * stage; setp_apply_row alone changed the input block but left live view on the old curve
 * (emulator, card dev1: the video plane unchanged at 0 and +4 while stock's popup moved it). */
#define XPP_TONE_CURVE_REC_SETPARAM 1
/* tone-curve/xpp: the X70's full screen over live view instead of the two-row popup, as on the
 * X100F (x100f-212.h XPP_TONE_CURVE_SCREEN). Its scale is the X70's 640x480 layout scaled to the
 * canvas (tone_curve_scale_x/y), so the 720x480 rear screen and the viewfinder both draw it. */
#define XPP_TONE_CURVE_SCREEN 1
#define XPP_TONE_CURVE_MIN (-2)
#define XPP_TONE_CURVE_MAX 4
#define XPP_D_RANGE_PRIORITY_TONE_KEY_MAX 6
/* X-T20 tone-steps stores its half-step section in FUJIMOD/SETTINGS.JSN. */
#define XPP_TONE_STEPS_SETTINGS_SECTION "tone-steps"
/* Enable the shared row-rule and relabel APIs for the stock I.Q. list above. */
#define XPP_MENU_ROW_GREY 1
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_RELABEL 1

/* aspect-ratio uses lib/shape-state's shared screen document and catalog; the
 * X-T20 chooser supplies native Fn/Q entries rather than a private settings file. */
#define XPP_SHAPE_ASPECT_ENTRIES 1


/* lib/camera-state/xpp: checked post-store instruction words; see its NOTES.md. */
#define FM_CAMERA_UI_TASK 1
#define FM_CAMERA_MODE_SET_WORD 0xe8bd8818
#define FM_CAMERA_MODE_COMMIT_WORD 0xe3a06000
#define FM_CAMERA_MODE_INITIALIZE_WORD 0xe3a04000
#define FM_CAMERA_MODE_RECOVERY_WORD 0xe3a00004
#define FM_CAMERA_TRANSITION_RESET_WORD 0xe12fff1e
#define FM_CAMERA_TRANSITION_ACTION_0_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_1_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_2_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_3_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_4_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_PREPARE_WORD 0xe30730e0
#define FM_CAMERA_TRANSITION_PREPARE_ALT_WORD 0xe30740e0
#define FM_CAMERA_TRANSITION_ACTION_14_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_16_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_17_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_18_BRANCH_WORD 0xea000007
#define FM_CAMERA_TRANSITION_ACTION_18_CALL_WORD 0xeb0320ed
#define FM_CAMERA_TRANSITION_ACTION_19_CALL_WORD 0xeb0320de
#define FM_CAMERA_TRANSITION_DISPATCH_WORD 0xe1a00005

/* lib/xpp-gl (Focal presentation): the X-T20 EVF is the same display controller
 * output as the rear LCD (output 1; stock commits it through 0xca6168 which
 * calls 0xca47ec(1), disassembly at 0xca6168 `mov r0,#1`), but the stock frame
 * programs the block for 1024x768: the output extent word becomes 0x03ff02ff,
 * the video plane 1024x682 at row 43, group format 1 and the window-0 enable
 * bit stay set, and window 0 spans the panel (extent 1024x768, row skip 0,
 * opacity 0x80). The two 1024x768 stock OSD buffers (0x354d000/0x384d000) are
 * the same pair the LCD uses. Emulator graph-board reading, task
 * work/opencode/focal-evf-01 (probe out3 2-view-0; verified 2026-11-25), not a
 * camera observation. Focal presents a 1024x688 page at row 40 there: the
 * 720x480 page scaled to the EVF panel width, with two 344-row export bands
 * because the GL backing is 1024x512. */
#ifndef XPP_GL_EVF_DOUBLE_BUFFER
#define XPP_GL_EVF_DOUBLE_BUFFER 1
#endif
#ifndef XPP_GL_EVF_DEFER_CLEAR
#define XPP_GL_EVF_DEFER_CLEAR 1
#endif

/* LCD scanout geometry and the stock EGL admission semaphore. */
#define XPP_OSD_PUBLISH_CRUMBS 1
#define XPP_GL_LCD_WIDTH 720u
#define XPP_GL_LCD_HEIGHT 480u
#define XPP_GL_BACKING_WIDTH 1024u
#define XPP_GL_BACKING_HEIGHT 512u
#define XPP_GL_COPY_TILE_ROWS 8u
#define XPP_GL_EGL_SEMAPHORE 0x3bu

#define XPP_GL_EVF_PANEL 1u
#define XPP_GL_EVF_OUTPUT_EXTENT (((1024u - 1u) << 16) | (768u - 1u))
/* Focal's page is laid out at a logical 720x540 (4:3) on the EVF and scaled
 * uniformly by 1024/720 = 1.42222 to exactly 1024x768: same rows, fonts and
 * margins as the LCD, 60 more logical rows of list. */
#define XPP_GL_EVF_LOGICAL_WIDTH 720u
#define XPP_GL_EVF_LOGICAL_HEIGHT 540u
#define XPP_GL_EVF_PAGE_WIDTH 1024u
#define XPP_GL_EVF_PAGE_HEIGHT 768u
#define XPP_GL_EVF_PAGE_ORIGIN_Y 0u
#define XPP_GL_EVF_BAND_HEIGHT (XPP_GL_EVF_PAGE_HEIGHT / 2u)
#define XPP_GL_EVF_BAND_VIEWPORT_Y 0u
#define XPP_GL_EVF_BAND_VIEWPORT_HEIGHT XPP_GL_EVF_BAND_HEIGHT

/* Stock graphics extent and task-mode facts: spare-memory/xpp/README.md. */
#define FM_SPARE_POOL_BASE 0x03e4d000u
#define FM_SPARE_POOL_BYTES 0x00a00000u
#define FM_SPARE_EXTENT_COUNT 1024u
#define FM_SPARE_SEMAPHORE 0x66u

/* aspect-ratio keeps its state in lib/shape-state (the X100F path): ASPECT RATIO and
 * SURROUND VIEW share one section with every other shape mod. */

/* Registered CS0 internal-storage read window. */
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "XT20"

/* X-T20's plane addresses are in the graphics/view pools within the
 * selected body's 1 GiB physical DRAM envelope. */
#define XPP_REPORT_PLANE_RAM_START 0x03000000u
#define XPP_REPORT_PLANE_RAM_END 0x40000000u

/* X-T20 BUG REPORT reads the mounted media summary copied by 0x9652e8.
 * The free count is a two-word byte count, and the allocation unit is bytes. */
#define XPP_REPORT_MEDIA_DEVICE 0x114u
#define XPP_REPORT_MEDIA_FLAGS 0x16b6cu
#define XPP_REPORT_MEDIA_READ_ONLY 0x10u
#define XPP_REPORT_MEDIA_UNAVAILABLE 0x0fu
#define XPP_REPORT_FREE_LOW 0x16b74u
#define XPP_REPORT_FREE_HIGH 0x16b78u
#define XPP_REPORT_CLUSTER_BYTES 0x16b84u

/* PLAYBACK: stock's PLAY picture decode area, from its buffer plan (symbol
 * play_buffer_plan 0x0232E974). The fillers 0x0298B430, 0x0298B4BC and
 * 0x0298B548 store the destination at plan +0x1C; it is 0x07cd9000, or
 * 0x10722000 in the two variants 0x02973BEC can select. The decoder request
 * 0x0237F2A0 hands the decoder a 48,000,000-byte limit for the area (+0x20 of
 * the request, measured in PLAY). Emulator memory watches with the page open
 * read and write nothing in the area, so the page composes its second plane
 * buffer from the area's last 691,200 bytes; the evidence is in the
 * symbol_evidence of play_buffer_plan. */
#define XPP_PLAY_DECODE_AREA_1 0x07cd9000u
#define XPP_PLAY_DECODE_AREA_2 0x10722000u
#define XPP_PLAY_DECODE_AREA_BYTES 48000000u

/* PLAY-mode shared view of the DRAM hole 0x07051000..0x072fb000
 * (shared with REC-only xpp_lv3d_evf_external_planes). Camera DRAM sweeps
 * 2026-11-30 and 2026-12-14 found 0 changed pages across REC, PLAY, RAW
 * conversion, bracketing, and interval timer, but they cannot show the one
 * stock writer: attaching the USB diagnostic service fills
 * 0x5522000..0x8842000 with 0xff before any read (XPP_SERVICE_FILL_KEEP). */
#define XPP_PLAYBACK_NEUTRAL_ADDR 0x07051000u
#define XPP_PLAYBACK_HOST_ARENA_ADDR 0x07151000u
#define XPP_PLAYBACK_HOST_ARENA_LIMIT 0x00199000u
/* The source facts of the picture side (focal-playback/xpp/picture_xt20.c), behind the arena. */
#define XPP_PLAYBACK_PICTURE_SOURCES_ADDR 0x072ea000u
#define XPP_PLAYBACK_PICTURE_SOURCES_BYTES 0xb000u
/* The compositor's working memory (focal-playback/xpp/compose.c), after them. */
#define XPP_PLAYBACK_COMPOSE_WORK_ADDR 0x072f5000u
#define XPP_PLAYBACK_COMPOSE_WORK_BYTES 0x6000u
/* Opening PLAY, stock maps 0x05002000..0x40000000 (..0x117ea000 on the
 * smaller plan) uncached at 0x2999c88 and cached again at 0x299a788, through
 * memory_attributes_set 0xce54bc. The playback arena and the bulk region, which
 * adjoin, keep their cached mapping (focal-playback/xpp/play_memory.c). Both
 * ends are 4 KiB pages; the neutral plane before them is read by the display
 * and stays uncached. */
#define XPP_PLAY_CACHED_START 0x07151000u
#define XPP_PLAY_CACHED_END 0x0738b000u
/* The playback page's client of xpp_clock_request_level: no stock caller uses
 * 0 or 5..7; live-view-looks has 5 and af-ai-tracker 6. */
#define XPP_PLAYBACK_CLOCK_CLIENT 7u

/* The mods' ranges inside the fill that attaching the USB diagnostic service
 * makes, ascending: the cached still arena (xpp_still_cached_arena), then the
 * neutral plane, the playback arena and the bulk region, which adjoin
 * (lib/bulk-zero/xt20-211/service_fill.c). */
#define XPP_SERVICE_FILL_KEEP {{0x05700000u, 0x05900000u}, {0x07051000u, 0x0738b000u}}

/* lib/stock-display/xpp/corners: screen, width, height, drawn x and y, corner x and y, first and last
 * resource of the battery (two resource ranges) and film icon on the LCD STANDARD display (screen 0x2b).
 * No digital tele-converter indicator is located. corners/evidence.md has the original-byte evidence. */
#define XPP_STOCK_DISPLAY_CORNERS(X) \
    X(0x2b, 30, 14, 587, 444, 680, 16, 0xff0000feu, 0xff000102u) \
    X(0x2b, 30, 14, 587, 444, 680, 16, 0xff00008au, 0xff00008au) \
    X(0x2b, 36, 36, 682, 204, 682, 434, 0xff000236u, 0xff000243u)
/* battery-sprite: BATTERYON's direct sprite call: screen, x, y, width, height, corner x and y,
 * first and last resource, and the one resource outside that range. */
#define XPP_STOCK_DISPLAY_CORNER_BATTERY_SPRITE \
    0x2b, 579, 444, 30, 14, 680, 16, 0xff0000feu, 0xff000102u, 0xff00008au

/* MOVIE PLAYBACK. Static disassembly of
 * the 2.11 image plus the stock emulator trace of 2026-12-16.
 * Nothing here is a camera observation.
 *
 * The playback service front door builds one queue-0x1e message
 * {u16 code,u8 source,u8 queue,u32 size,void *payload}:
 *   0x0156af78(code, size, payload) posts it (0x0156af98 mov r0,#0x1e,
 *   0x0156afac bl 0xce2ce4); 0x0156afb8 builds code 0x100 (init selection,
 *   struct at r0, 0xb8 bytes) and 0x0156b058 builds code 0x101 (submit movie,
 *   struct at r0, 0xb8 bytes). The movie task is 0x01575eec. */
#define XPP_MOVIE_QUEUE 0x1eu
#define XPP_MOVIE_SERVICE_POST 0x0156af78u
#define XPP_MOVIE_SERVICE_INIT 0x0156afb8u
#define XPP_MOVIE_SERVICE_SUBMIT 0x0156b058u
#define XPP_MOVIE_TASK 0x01575eecu

/* RAW CONVERSION converter record (playback_raw_record): field offsets read
 * from the record after editor previews and from the producer at 0x16714b8,
 * which copies a preset/Kelvin/as-shot triplet into the active gains and
 * stores the two signed WB shift bytes. Gain triplets are (G, R, B) little
 * endian halfwords. */
#define XPP_PLAYBACK_RAW_RECORD_WB_SHIFT_R_OFFSET 0x428u
#define XPP_PLAYBACK_RAW_RECORD_WB_SHIFT_B_OFFSET 0x429u
#define XPP_PLAYBACK_RAW_RECORD_WB_KELVIN_KEY_OFFSET 0x478u  /* table index, 0 = 2500K */
#define XPP_PLAYBACK_RAW_RECORD_WB_AUTO_OFFSET 0xcd6u
#define XPP_PLAYBACK_RAW_RECORD_WB_PRESET_OFFSET 0x1ad0u
#define XPP_PLAYBACK_RAW_RECORD_WB_KELVIN_OFFSET 0x1b0cu
#define XPP_PLAYBACK_RAW_RECORD_WB_ACTIVE_OFFSET 0x27a0u
#define XPP_PLAYBACK_RAW_RECORD_WB_AS_SHOT_OFFSET 0x27acu
#define XPP_PLAYBACK_RAW_RECORD_WB_GAIN_STRIDE 6u

/* Six worker tasks on queues 0x5a..0x5f (sound, frame/stream, decode, dcn,
 * resize, display). Command codes 0x176d..0x1784 are built by module
 * wrappers in seg7.r3 (0x029b4808 snd 0x176d {u16,u16}; 0x029b4874 snd
 * 0x176e; 0x029b48d0 snd 0x176f {u32}; 0x029b4930 snd 0x1770; 0x029b5934
 * frm 0x1771 {u32,u32,u16}; 0x029b5980 frm 0x1772; 0x029b6bc4 dec 0x1774
 * {u16}; 0x029b79c4 dcn 0x1777; 0x029b8914 rsz 0x177b; 0x029b9fb8 dsp
 * 0x177e {u32,u32,u32}; 0x029b9ff0 dsp 0x1782 {u32,u32,0}; 0x029ba02c ->
 * dsp 0x177f; all take the source byte as r0). */
#define XPP_MOVIE_QUEUE_SOUND 0x5au
#define XPP_MOVIE_QUEUE_FRAME 0x5bu
#define XPP_MOVIE_QUEUE_DECODE 0x5cu
#define XPP_MOVIE_QUEUE_DCN 0x5du
#define XPP_MOVIE_QUEUE_RESIZE 0x5eu
#define XPP_MOVIE_QUEUE_DISPLAY 0x5fu

/* Worker state words (contracts round 3; the movw/movt addresses were
 * re-read in the six dispatchers on 2026-12-16). */
#define XPP_MOVIE_STATE_SOUND 0x0232e94cu   /* +0x18 u8 */
#define XPP_MOVIE_STATE_FRAME 0x02342f60u   /* +0x45 u8 */
#define XPP_MOVIE_STATE_DECODE 0x0232e100u  /* u16 */
#define XPP_MOVIE_STATE_DCN 0x0232dc10u     /* u16 */
#define XPP_MOVIE_STATE_RESIZE 0x0237d7f0u  /* u16 */
#define XPP_MOVIE_STATE_DISPLAY 0x02342f54u /* u16 */
#define XPP_MOVIE_SESSION 0x02361a20u       /* +0x08 state, +0x68 selection code */

/* Stock's movie preview/playback control helpers in seg7.r3 0x02986e00..
 * 0x02987b00 (static; nothing was submitted to workers in the emulator):
 *   0x02986fe0/0x02987030 stop/reset all six workers via snd 0x1770, frm
 *     0x1772, dec 0x1774 (0x37 or 0x8d), dcn 0x1777, rsz 0x177b, dsp 177f;
 *   0x02986fb8 posts snd 0x1770, 0x02986fcc dsp 0x177f, 0x029870a4 snd
 *     0x176e; 0x02987874 snd 0x176d {u16 position/delta, u16 mode};
 *   0x029878a0 frm 0x1771 {u32,u32,u32}; 0x029878c8 dec 0x1773
 *     {u32 src,u16 x,u16 y}; 0x029878f0 dsp 0x177e {u32,u32,u32};
 *   0x02987918 dsp 0x1782 {u32,u32,0};
 *   0x02987718 selection command r0 1..0xc -> state word +0x68 and code
 *     0x30/0x31/0x32/0x35/0x60/0x90/0x37/0x36/0x29/0x2b/0x2a/0x50;
 *   0x029870b8/0x029871a0 close the clip and release the codec
 *     (0x01557368); 0x029874b0 opens the clip and its stream, with
 *     0x029876b4/0x0298741c file open and 0x0298747c state reset. */
#define XPP_MOVIE_H_SOUND_POST 0x02986fb8u
#define XPP_MOVIE_H_DISPLAY_POST 0x02986fccu
#define XPP_MOVIE_H_WORKERS_STOP_A 0x02986fe0u
#define XPP_MOVIE_H_WORKERS_STOP_B 0x02987030u
#define XPP_MOVIE_H_SOUND_STOP 0x029870a4u
#define XPP_MOVIE_H_CLIP_CLOSE 0x029870b8u
#define XPP_MOVIE_H_SELECTION_CMD 0x02987718u
#define XPP_MOVIE_H_SOUND_RATE 0x02987874u
#define XPP_MOVIE_H_FRAME_CMD 0x029878a0u
#define XPP_MOVIE_H_DECODE_CMD 0x029878c8u
#define XPP_MOVIE_H_DISPLAY_AIM 0x029878f0u
#define XPP_MOVIE_H_DISPLAY_CMD2 0x02987918u
#define XPP_MOVIE_H_CLIP_OPEN 0x029874b0u

/* Video codec window: stock's movie preview failed in the emulator (screen
 * 0xda READ ERROR) because the stub at 0xfffcc000 only stores register
 * writes. The firmware writes the codec command 0xfffccc00 (0x800, 0x4000),
 * reads 0xfffcc4fc and polls status 0xfffccc20, which stayed 0; 156 accesses
 * were logged in one PLAY entry, none after 5.9524 s virtual. */
#define XPP_MOVIE_CODEC_BASE 0xfffcc000u
#define XPP_MOVIE_CODEC_COMMAND 0xfffccc00u
#define XPP_MOVIE_CODEC_STATUS 0xfffccc20u
#define XPP_MOVIE_CODEC_RUN 0xfffcc4fcu


/* MOVIE ENGINE facts, static reads of X-T20 2.11, 2026-12-16.
 * 0x02361a20 session fields: +0x18 u16 decode x/y arg; +0x20/+0x24 u32
 * 0x02986c88(handle,0/1) stream positions; +0x41 i8 resolution class;
 * +0x44 u32 fps*100; +0x48 i8 fps code; +0x4c u32 container+0x2b4;
 * +0x54 u32 +0x4c/fps; +0x112 u8 volume byte read by pm_snd. */
#define XPP_MOVIE_SESSION_VOLUME 0x02361b32u
#define XPP_MOVIE_SESSION_ARG 0x02361a38u
#define XPP_MOVIE_SESSION_POS0 0x02361a40u
#define XPP_MOVIE_SESSION_POS1 0x02361a44u
#define XPP_MOVIE_SESSION_FORMAT 0x02361a61u
#define XPP_MOVIE_SESSION_FPS100 0x02361a64u
#define XPP_MOVIE_SESSION_FPS 0x02361a68u
#define XPP_MOVIE_SESSION_TOTAL 0x02361a6cu
#define XPP_MOVIE_SESSION_SECONDS 0x02361a74u

/* Queue-0x1e receive slot and movie UI message fields read by the engine
 * controller (0x0295e1a8 copies +0xdc to session+0x18 and low byte of
 * +0xe4 to session+0x112). */
#define XPP_MOVIE_MSG_SLOT 0x0232d828u
#define XPP_MOVIE_MSG_SEL_FIELD 0x0232d904u
#define XPP_MOVIE_MSG_VOLUME_FIELD 0x0232d90cu

/* Scripted UI tables and the controller state words: dispatcher
 * 0x02937140 indexes 0x02b14f38+id*4; id22 table 0x02b15ad4 -> state
 * 0x0232e134 (+0x2c), id23 table 0x02b15a74 -> state 0x0232e136 (+0x2e). */
#define XPP_MOVIE_UI_DISPATCH 0x02937140u
#define XPP_MOVIE_UI_TABLE_LIST 0x02b14f38u
#define XPP_MOVIE_UI_TABLE_A 0x02b15ad4u
#define XPP_MOVIE_UI_TABLE_B 0x02b15a74u
#define XPP_MOVIE_UI_STATE_A 0x0232e134u
#define XPP_MOVIE_UI_STATE_B 0x0232e136u
#define XPP_MOVIE_STATE_START_DEC 0x02940370u
#define XPP_MOVIE_STATE_STOP_ALL 0x0294006cu
#define XPP_MOVIE_STATE_OPEN_CLIP 0x02940578u

/* Movie clip work record: 0x0296c3e4 copies 0xbc bytes from 0x0232e65c
 * (inside context 0x0232e658); 0x029876b4 passes that buffer to
 * fs_open_async. 0x029874b0 fills the session counters. */
#define XPP_MOVIE_CONTEXT 0x0232e658u
#define XPP_MOVIE_CLIP_RECORD 0x0232e65cu
#define XPP_MOVIE_CLIP_RECORD_BYTES 0xbcu
#define XPP_MOVIE_OPEN_REQUEST 0x02965da4u
#define XPP_MOVIE_OPEN_COPY 0x0296c3e4u
#define XPP_MOVIE_COUNTERS_INIT 0x029874b0u

/* Decode record 0x0232e90c (0x1773 writes src at +0/+4, x at +0x14, y at
 * +0x18) and display record 0x0232eb98 (0x177e/0x1782 write a at +0, b at
 * +0x10, c at +0x14, code at +0x20). Display hand-off 0x029ba8f4 ends in
 * display output calls 0x00c9e1fc / 0x00c9dc38 (disp_frame_callback), not
 * in show_plane 0x029808b0 / vglib_submit_scene 0x00cc7550. */
#define XPP_MOVIE_DECODE_RECORD 0x0232e90cu
#define XPP_MOVIE_DISPLAY_RECORD 0x0232eb98u
#define XPP_MOVIE_DISPLAY_HANDOFF 0x029ba8f4u
#define XPP_MOVIE_DISPLAY_OUTPUT 0x00c9e1fcu
#define XPP_MOVIE_DISPLAY_FRAME_CB 0x00c9dc38u
#define XPP_MOVIE_DISPLAY_ASPECTS 0x02b1d6dcu
#define XPP_MOVIE_RES_CLASSES 0x02b1ada0u
/* RESIZE's memory in PLAY (lib/playback-edit/xpp). The 32 MB file buffer follows the decode area; its start takes RESIZE's
 * thumbnail, preview and their JPEGs (stock's description of a RESIZE to S: up to 0x0ab04800 and 0x6000 bytes more), and
 * the full-size JPEG lies behind them. The work memory is DRAM no page of which changed from REC through PLAY, zoom,
 * menu, RESIZE and back to REC (0x16a00000..0x25400000, graph board), and lies above RAW CONVERSION's buffers
 * (0x10b08520..0x181c4000). */
#define XPP_PLAYBACK_EDIT_FILE_START 0x0aaac000u
#define XPP_PLAYBACK_EDIT_FILE_END 0x0ca7e000u
#define XPP_PLAYBACK_EDIT_REDUCED_END 0x0ab10000u
#define XPP_PLAYBACK_EDIT_COMPRESSED 0x0ab20000u
#define XPP_PLAYBACK_EDIT_COMPRESSED_BYTES 0x1e00000u
/* The capacity stock gives the encoder for a 6000 x 4000 FINE shot. The encoder keeps the file under nine tenths of it, 16.2 MB
 * (0x292b42c), and stock's playback shows no more than 16 MiB of a file. */
#define XPP_PLAYBACK_EDIT_CAPACITY 18000000u
#define XPP_PLAYBACK_EDIT_WORK 0x18800000u
#define XPP_PLAYBACK_EDIT_WORK_BYTES 0x0c000000u

/* Property 708 of the OSD's drive icon, and the icon CL draws. */
#define XPP_OSD_DRIVE_CL 20u
#define XPP_ICON_DRIVE_CL 0xff0001e6u

#endif
