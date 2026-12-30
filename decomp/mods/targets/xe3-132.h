#ifndef FM_XE3_132_TARGET_H
#define FM_XE3_132_TARGET_H

/* The Fn IMAGE SIZE request uses native command 8 and USB class is a byte. */
#define XPP_USB_DEBUG_FN_IMAGE_SIZE_WORD 0xe3a00008
#define XPP_USB_DEBUG_CONTEXT_CLASS_BYTE 1

/* The X-E3 emulator witness counts calls in RAM. */
#define FM_XPP_WITNESS_COUNTER_ONLY 1

/* Stock graphics-pool initialization, shared by both selector payloads. */
#define FM_SPARE_POOL_BASE 0x0444d000u
#define FM_SPARE_POOL_BYTES 0x00a00000u
#define FM_SPARE_EXTENT_COUNT 1024u
#define FM_SPARE_SEMAPHORE 0x66u
#define XPP_UI_MODE_REC FM_SPARE_MODE_REC
#define FM_SPARE_MODE_REC 3u
#define XPP_UI_MODE_PLAY FM_SPARE_MODE_PLAY
#define FM_SPARE_MODE_PLAY 4u
#define XPP_UI_MODE_SETUP_REC FM_SPARE_MODE_SETUP_REC
#define FM_SPARE_MODE_SETUP_REC 5u
#define XPP_UI_MODE_SETUP_PLAY FM_SPARE_MODE_SETUP_PLAY
#define FM_SPARE_MODE_SETUP_PLAY 6u

/* Stock SD requests and timer dispatch on both 1.32 payloads. */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x011b9000u
#define XPP_CARDIO_TASK_ISSUE 1
#define XPP_CARDIO_ASYNC_OPEN 1
#define XPP_CARDIO_DELETE 1
#define XPP_CARDIO_DRIVE_INDEX 0x011bb288u
#define XPP_CARDIO_DRIVE_EXPORTS 0x011ba330u
#define XPP_CARDIO_OPEN_EXPORT 0x74u
#define XPP_MEDIA_FIND_FIRST 0x1375u
#define XPP_MEDIA_FIND_NEXT 0x1376u
#define XPP_MEDIA_FIND_END 6

/* The native I.Q. page stays in REC. */
#define XPP_MENU_REC_MENU_OPEN 1
/* Key/slot pairs at 0x00eae0f4 on both selectors. Property 0x20d has
 * no physical key. Bind before the stock Fn shortcuts can open a picker. */
#define XPP_MENU_FN_KEYS {0x20, 2, 4, 5, 3, 0x2023, 0x2024, 0x23, 0}
#define XPP_MENU_ASSIGN_PERSIST 1
#define XPP_MENU_QUICK_SCREEN_ID 3
#define XPP_MENU_IQ 0x35
/* AF/MF SETTING retains the 17 stock rows from both selector payloads. */
#define XPP_MENU_AFMF 1
#define XPP_MENU_AFMF_INDEX 0x36
#define XPP_MENU_AFMF_EXTRA 16
#define XPP_AFMF_TABLE 0x00f17bccu
#define XPP_AFMF_ROWS 0x00ee2b18u
#define XPP_AFMF_RESOURCES 0x00ecc51cu
#define XPP_AFMF_STOCK_ROWS 17
#define XPP_AFMF_STOCK_ROW_LIST \
    {0x33, 0x00ece174u}, {0x29, 0x00f069c0u}, {0x2b, 0x00f06d54u}, {0x34, 0x00ecb77cu}, \
    {0x2c, 0x00f14c44u}, {0xce, 0x00ee2298u}, {0x0d, 0x00ef6334u}, {0x52, 0x00ecd9ccu}, \
    {0x14, 0x00f0eff8u}, {0xd0, 0x00ecf14cu}, {0x7e, 0x00eccb74u}, {0x7c, 0x00f00a1cu}, \
    {0x18, 0x00f113a4u}, {0xd1, 0x00ee07bcu}, {0xd2, 0x00ed7268u}, {0xd3, 0x00ef37fcu}, \
    {0x53, 0x00f17850u},
/* AF/MF row key 0x7e (0x00eccb74) opens MF ASSIST (table 231). */
#define XPP_AFMF_MF_ASSIST_KEY 0x7eu
/* Focus peaking reads the live input settings. Both device selectors map
 * input_focus_mode to input_settings + 0x54. Only X-E3 has qualified the
 * low-latency peaking pipeline on camera hardware. */
#define XPP_PEAKING_FOCUS_MODE input_focus_mode
#define XPP_PEAKING_MF_ASSIST_OFFSET 0x539u
#define XPP_PEAKING_MF_PEAK_LEVEL_OFFSET 0x53bu
#define XPP_PEAKING_LOW_LATENCY 1
#define XPP_MENU_DYNAMIC 1
#define XPP_MENU_ROW_GREY 1
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_RELABEL 1
#define XPP_MENU_DRAW_LABEL 1
/* RECIPES reserves 12 pages and 287 rows. Hide Films adds 26 rows
 * and Grain Effect adds three, each on its own page. EDIT ASPECT RATIOS
 * adds the catalog (20 rows), custom submenu (3) and keyboard (6). */
#define XPP_MENU_DYNAMIC_PAGES_MAX 17
#define XPP_MENU_DYNAMIC_ROWS_MAX 345
#define XPP_CONTROLS_XE3 1
/* Interleave quick and setup IDs above the entry properties. The largest
 * stock Fn/Q value is 67 on both selectors, leaving 187 assignable keys through 0xfe.
 * The settings codec restores saved assignments by declaration identity. */
#define XPP_MENU_VALUE_POOL 1600
#define XPP_MENU_ENTRY_PROPERTY 0x7101
#define XPP_MENU_ENTRY_QUICK_ID 0x72d0
#define XPP_MENU_ENTRY_SETUP_ID 0x72d1
#define XPP_MENU_STOCK_KEY_MAX 67
#define XPP_MENU_ENTRY_KEY 0xfe
#define XPP_MENU_ENTRY_ITEM 0x74c0
#define XPP_MENU_PAGE_ID 0x7600
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7700
#define XPP_MENU_PLACEHOLDER_ITEM 0x75e0
#define XPP_MENU_PLACEHOLDER_PROPERTY 0x77ff
/* Native + Focalized UI menu pages (matching X-T2's 40-page / 48-row-per-page layout
 * inside the reserved 0x7600..0x76ff page table ID range). */
#define XPP_MENU_PAGES_MAX 40
#define XPP_MENU_PAGE_LAYOUTS_MAX 40
#define XPP_MENU_PAGE_ROWS 48
#define XPP_MENU_PAGE_PLACEHOLDER_ID 0x7640
#define XPP_MENU_STICK_EVENTS 1
#define XPP_MENU_STICK_UP 0x33
#define XPP_MENU_STICK_RIGHT 0x35
#define XPP_MENU_STICK_DOWN 0x37
#define XPP_MENU_STICK_LEFT 0x39
#define XPP_MENU_STICK_PUSH 0x3b
#ifndef __ASSEMBLER__
/* The REC publication moves between selectors. See lib/screen/xpp/live-stretch/README.md. */
extern const char lv_video_scale_return[];
#define XPP_LIVE_VIDEO_SCALE_RETURN ((unsigned int)lv_video_scale_return)
extern const char xe3_iq_open_return[];
#define XPP_MENU_OPEN_LOOKUP_RETURN ((unsigned int)xe3_iq_open_return)
#endif

#define XPP_RECIPES_FULL 1
#define FM_RECIPE_FILE_BYTES 4095
#define XPP_RECIPES_FILES 1
#define XPP_RECIPES_PRESERVE_LITE 1
#define XPP_RECIPES_EDIT_ROW 0x62
#define XPP_SETP_CUSTOM_SELECT 0x28
#define XPP_SETP_GRAIN 0x2c
/* Native live-colour publishers use this register base; the parameter
 * service has a separate live-apply gate. */
#define XPP_LIVE_COLOR_BASE 0xfff47000u
#define XPP_LIVE_APPLY_GATE live_apply_suspended
/* A display-only still aid must not be baked into the movie feed. */
#define XPP_RAW_VIEW_MOVIE_DRIVE 0x2cu
/* DRIVE preview and cancel change live color and the forced film without
 * going through the settings callbacks. Track both in their native services. */
#define XPP_LIVE_TRACK_POLICY 1
#define XPP_MOVIE_MENU_EXTRA 1
#define XPP_SETP_FILM_SIM 0x20e
#define XPP_FILM_XE3_PROFILE_OWNERS 1
#define XPP_FILM_STOCK_EDITOR 1
#define XPP_STOCK_CUSTOM_EDITOR 1
#define XPP_FILM_CARD_SNAPSHOTS 1
#define XPP_FILM_BRACKET_SINGLE_BANK 1
#define XPP_FILM_BRACKET_FIRST 0x213u
#define XPP_FILM_RAW_XE3 1
#define XPP_SETP_RAW_FILM 0x39fu
#define XPP_HIDE_FILMS_XE3 1
#define XPP_SETP_DRANGE 0x21a
#define XPP_SETP_WB 0x1e5
#define XPP_SETP_KELVIN 0x1e6
#define XPP_SETP_NR 0x1e7
#define XPP_NR_XE3_STILL 1
#define XPP_FRAMING_XE3 1
#define XPP_SETP_OSD_FRAME 0x128u
#define XPP_OSD_FRAME_SETTING XPP_SETP_OSD_FRAME
#define XPP_SCREEN_FRAMING_GUIDELINE_KEY 0xe9u
#define XPP_SCREEN_FRAMING_FIRST_ICON 0xff00076du
#define XPP_SCREEN_FRAMING_LAST_ICON 0xff00076fu
#define XPP_SETP_COLOR 0x225
#define XPP_SETP_SHARPNESS 0x226
#define XPP_SETP_HIGHLIGHT 0x227
#define XPP_SETP_SHADOW 0x228
#define XPP_SETP_WB_RED 0x22a
#define XPP_SETP_WB_BLUE 0x237
#define XPP_SETP_QUALITY 0x203
#define XPP_JPEG_MAX_XE3 1
#define XPP_ICON_STOCK_LAST_ID 0xa89
#define XPP_ICON_TABLE2 0x0051d170
#define XPP_SETP_ISO 0x26c
#define XPP_SETP_ISO_FN 0x27b
#define XPP_SETP_EXIF_ISO 0x3ae
#define XPP_SETP_AUTO3_BASE 0x286
#define XPP_SETP_AUTO3_MAX 0x293
#define XPP_SETP_AUTO3_SHUTTER 0x2a0
/* SNAP FOCUS: stock lens readback and completion compare dispatch_current_task()
 * with 0x45. The lens reply keeps the X-T20 layout. */
#define XPP_LENS_TASK 0x45u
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
#define XPP_SNAP_REC_IDLE_FIRST 5u
#define XPP_SNAP_REC_AF_LOCKED 8u
#define XPP_SNAP_INSTANT_AF_EVENT 0x2011u
#define XPP_LENS_EXECUTION_BO 0x845du
#define XPP_OSD_SNAPSHOT_ORIENTATION 0x8f20u
/* Result instructions in osd_element_shown, replayed by the visibility hooks. */
#define XPP_OSD_ELEMENT_FORCED_RESULT 0x3c
#define XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT 0x4c4
#define XPP_OSD_ELEMENT_SETTING_RESULT 0x4cc
#define XPP_SNAP_VISIBILITY_OUTPUT_OFFSET 0xa6u
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x1e
#define XPP_TONE_CURVE_ROW_SHADOW 0x1f
#define XPP_TONE_CURVE_MAX 4
#define XPP_TONE_CURVE_QUICK 1
#define XPP_TONE_CURVE_QUICK_ICON 0xff0007a5u
#define XPP_Q_CHOICE_HIGHLIGHT 8u
#define XPP_Q_CHOICE_SHADOW 9u
#define XPP_Q_CHOICE_NONE 35u
#define XPP_Q_ITEM_NONE 0x67u
#define XPP_TONE_ROW_DRANGE 0x1a
#define XPP_D_RANGE_PRIORITY_TONE_KEY_MAX 6
#define XPP_TONE_STEPS_SETTINGS_SECTION "tone-steps"

/* The verified primary JPEG plane spans the first three 16 MiB supersections. */
#define XPP_STILL_BANK0_LO 0u
#define XPP_STILL_BANK0_HI 0u
#define XPP_STILL_BANK1_HI 0x83000000u
#define XPP_STILL_SHARED_RESIZE 1
#define XPP_CAPTURE_KIND_OFFSET 0x354u
/* The normal still kind the shared preview resize has always tested (the X-T20's 0x21); not measured here. */
#define XPP_CAPTURE_KIND_NORMAL 0x21u
#define XPP_STILL_RESIZE_PRIMARY_GROUP 0x20u
#define XPP_STILL_RESIZE_L_3_2_ONLY 1
#define XPP_STILL_RESIZE_TICKETS 3u
/* Stock eContMode is 1 for continuous drive. Bracket modes have distinct values. */
#define XPP_STILL_DRIVE_CONTINUOUS() (input_settings[4] == 1u)
#define XPP_STILL_AE_BRACKET() (input_settings[4] == 4u)
/* The alternating full-size AE BKT plane ends at 0x85b90c00. */
#define XPP_STILL_BRACKET_SECOND_SOURCE 0x82dca000u
#define XPP_RECIPE_EXIF 1
#define XPP_DATE_STAMP_NATIVE_PAGE 1
#define XPP_DATE_STAMP_AFTER_KEY 0x21u
#define XPP_GRAIN_ROW_KEY 0xccu
#define XPP_CLARITY_AFTER_KEY 0x21u
#define XPP_TONE_EFFECTS_AFTER_KEY 0x21u
#define XPP_TONE_OSD_F_NUMBER 0x1dau
#define XPP_TONE_FILM_ADDRESS 0x011d0842u
#define XPP_TONE_NATIVE_MONO 1
#define XPP_MONO_FILM_AFTER_KEY 0x19u
/* The shared XPP scratch slices and the 32-pixel cell grid at 6000 × 4000. */
#define XPP_EFFECT_ARENA_BYTES 0x52b00u
/* The still run's memory (lib/still-passes/xpp/placed-arena): those slices, then the tables of every pass that builds
 * some, all on at once. The build adds up what the linked passes declare and refuses more. */
#define XPP_STILL_ARENA_BYTES 0x74000u
#define X70_CLARITY_MAX_COLUMNS 188u
#define X70_CLARITY_MAX_ROWS 125u
#define X70_CLARITY_MAX_WIDTH 6000u
#define X70_CLARITY_MAX_HEIGHT 4000u
#define XPP_CLARITY_FRAME_WIDTH 6000u

/* The camera UI task that runs REC key handling. */
#define FM_CAMERA_UI_TASK 1

/* Device 2 post-store instructions. */
#define FM_CAMERA_MODE_SET_STORE 0xe7c24003
#define FM_CAMERA_MODE_COMMIT_NEXT 0xe7c46003
#define FM_CAMERA_MODE_INITIALIZE_NEXT 0xe3073fad
#define FM_CAMERA_MODE_SET_WORD 0xe8bd8818
#define FM_CAMERA_MODE_COMMIT_WORD 0xe3a06000
#define FM_CAMERA_MODE_INITIALIZE_WORD 0xe3a04000
#define FM_CAMERA_MODE_RECOVERY_WORD 0xe3a00004
#define FM_CAMERA_TRANSITION_RESET_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_0_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_1_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_2_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_3_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_ACTION_4_WORD 0xe8bd8830
#define FM_CAMERA_TRANSITION_PREPARE_WORD 0xe30e3be8
#define FM_CAMERA_TRANSITION_PREPARE_ALT_WORD 0xe30e4be8
#define FM_CAMERA_TRANSITION_ACTION_14_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_16_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_17_WORD 0xe8bd8800
#define FM_CAMERA_TRANSITION_ACTION_18_BRANCH_WORD 0xea000007
#define FM_CAMERA_TRANSITION_ACTION_18_CALL_WORD 0xeb03673a
#define FM_CAMERA_TRANSITION_ACTION_19_CALL_WORD 0xeb03672b
#define FM_CAMERA_TRANSITION_DISPATCH_WORD 0xe1a00005


/* Focalized UI on the shared XPP Focal menus (focalized-ui xpp_targets, as xt20-211 / xt2-441):
 * X-E3 1.32 counterparts located from UI_MENU_TBLID_* (0xe63dc4), UI_SETP_* (0xe38b00),
 * UILIB_SUB_SCR (0x26d2270), GVFF resource table (0x33a234), and masked ARM32 twins. */
#include "../include/xpp_focal_facts.h"

/* X-E3 1.32 stock-menu engine and verified key codes (key table at 0xf1cc8c, aligned to 0xf1cfd4). */
#define FM_XT20_STOCK_MENU 1
#define XPP_MENU_LAYOUT 1
#define XPP_MENU_IQ_PAGES 1
#define XPP_FOCAL_MY_MENU_ADD_TABLE 346u
#define XPP_MY_MENU_KEY 59
#define XPP_FOCAL_MENU_MAX_ROWS 248u
#define XPP_MENU_SETUP_POPUP 0x552
#define XPP_MENU_SETUP_ROOT_POPUP 0x53a
#define XPP_SETP_PIXEL 0x1feu
#define XPP_KEY_EXE_M 1u
#define XPP_KEY_UP 2u
#define XPP_KEY_DOWN 3u
#define XPP_KEY_LEFT 4u
#define XPP_KEY_RIGHT 5u
#define XPP_KEY_POWER 6u
#define XPP_KEY_S1 7u
#define XPP_KEY_DISP_B 9u
#define XPP_KEY_K_PLAY 10u
#define XPP_KEY_FN1 32u
#define XPP_KEY_CMD_PUSH 0x23u
#define XPP_KEY_CMD_LEFT 0x24u
#define XPP_KEY_CMD_RIGHT 0x25u
#define XPP_KEY_K_Q 42u
#define XPP_KEY_CMD2_L 0x3cu
#define XPP_KEY_CMD2_R 0x3du
#define XPP_KEY_CMD2_PUSH 0x201fu
#define XPP_KEY_AE_LOCK 0x2023u
#define XPP_KEY_AF_LOCK 0x2024u
#define XPP_KEY_DELETE 0x203bu
/* menu_entries.c icon/footer facts (callers verified vs X-T20 twins; msg IDs verified vs loaded catalog). */
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
#define XPP_ASSIGN_PAGE_FIRST_ICON 0xff000023u
#define XPP_ASSIGN_ZERO_ICON 0xff000002u
#define XPP_ASSIGN_SLASH_ICON 0xff000018u
/* Native 80x48 Q editor badges for DYNAMIC RANGE (idx 4) and COLOR (idx 8) in quick_menu_item_resources 0x00eceb44. */
#define XPP_ASSIGN_D_RANGE_ICON 0xff0007a3u
#define XPP_ASSIGN_COLOR_ICON 0xff0007a7u
#define XPP_FOOTER_TEXT_CALLER 0x24e1be8u
#define XPP_FOOTER_TEXT_TYPE 9
#define XPP_FOOTER_EXIT_TEXT 0x94eu
#define XPP_FOOTER_BACK_TEXT 0x467u
/* fn_overview_assignment_objects: 0x54-byte objects per Fn button (three states, then a stock fallback draw). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 4u
#define FM_XPP_NATIVE_FOCAL_MENU 1
#define XPP_IMAGE_SIZE_STOCK_SIZES 3u
#define XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY 0x20u
#define XPP_RECIPES_RECEIVE_BY_SOUND 0
#define XPP_KEY_CMD_PUSH_REAR_DIAL 0x23u
#define XPP_KEY_DRV_PANO 0x502eu
#define XPP_KEY_DRV_MOV 0x5036u
#define XPP_FOCAL_LIVE_PICKER_EXIT_KEYS {XPP_KEY_DRV_PANO, XPP_KEY_DRV_MOV}
#define XPP_FOCAL_Q_HOLD_MS 508u
/* REC tab selector and tabs: I.Q. 53 .. MOVIE 57, SET UP 58, MY MENU 59. */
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
#define XPP_FOCAL_EDITOR_INTERVAL_TABLE 240u
#define XPP_FOCAL_EDITOR_TIME_TABLE 448u
#define XPP_FOCAL_EDITOR_TIME_SELECT_TABLE 344u
#define XPP_FOCAL_EDITOR_DATETIME_TABLE 343u
#define XPP_FOCAL_EDITOR_ISO_TABLE 246u
#define XPP_FOCAL_EDITOR_ISO_AUTO_TABLE 328u
#define XPP_FOCAL_PROP_DATE_FORMAT 79u
#define XPP_FOCAL_PROP_TIME_SELECT 85u
#define XPP_FOCAL_PROP_TIME_SIGN 87u
#define XPP_FOCAL_PROP_TIME_HOUR 88u
#define XPP_FOCAL_PROP_TIME_MINUTE 89u
#define XPP_FOCAL_PROP_LCD_BRIGHTNESS 65u
#define XPP_FOCAL_PROP_EVF_BRIGHTNESS 66u
#define XPP_FOCAL_PROP_LCD_COLOR 70u
#define XPP_FOCAL_PROP_EVF_COLOR 71u
#define XPP_FOCAL_INTERVAL_PROPERTIES 492u, 493u, 494u, 495u
#define XPP_FOCAL_DATE_ORDER_KEYS { 0, 2, 1 }
/* No X-E3 list's preview behavior is measured yet: every list applies on OK. */
#define XPP_FOCAL_LIST_APPLY_ON_OK 0u
#define XPP_FOCAL_LIST_PREVIEW_CANCEL 1u
#define XPP_FOCAL_LIST_PREVIEW_KEEP 2u
#define XPP_FOCAL_LIST_PREVIEW_FACTS
#define XPP_FOCAL_MF_ASSIST_TABLE 231u
#define XPP_FOCAL_MF_STANDARD_TABLE 311u
#define XPP_FOCAL_FN_ISO_AUTO_TABLE 116u
/* IMAGE QUALITY Fn icons, paired with X-T20 0x435..0x439 by GVFF content. */
#define XPP_FOCAL_QUALITY_FN_ICONS { 0xff0005c7u, 0xff0005c8u, 0xff0005c9u, 0xff0005cau, 0xff0005cbu }
#define XPP_FOCAL_ROW_ICON_INDEX_LIMIT 0x1000u
#define XPP_FOCAL_MENU_ACTIVATE_EVENT 0x10
#define XPP_FOCAL_FN_APPLY_FLAGS 0xf000u
#define XPP_FOCAL_WB_SHIFT_MIN (-9)
#define XPP_FOCAL_WB_SHIFT_MAX 9
#define XPP_FOCAL_Q_ASSIGN_BADGE_WORD 4u
#define XPP_FOCAL_Q_COLUMNS 4u
#define XPP_FOCAL_CHECKLIST_ON_KEY 0u
#define XPP_FOCAL_CHECKLIST_OFF_KEY 1u
/* Verified against X-E3 I.Q. table 0x00ed273c (18 rows). */
#define XPP_FOCAL_SHOOTING_SECTIONS \
    {"IMAGE QUALITY", 0u, 0, {0x3e, 0x40, 0xcb, 0x5f, 0x60, 0x5e, 0xcd, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"IMAGE PROCESSING", 0u, 1, \
        {0x19, 0xcc, 0x1a, 0x20, 0x1e, 0x1f, 0x03, 0x1d, 0x21, 0x61, 0x62, FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"AF/MF SETTING", 1u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"SHOOTING SETTING", 2u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"FLASH SETTING", 3u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}}, \
    {"MOVIE SETTING", 4u, 1, {FM_XPP_FOCAL_SECTION_KEYS_END}},
#define XPP_FOCAL_TEXT_BYTES 256u
/* Verified against X-E3 keyboard tables (494/495, 497/582..584, 498/585..587) and loaded catalog. */
#define XPP_FOCAL_TEXT_FIELDS \
    {494, 1067, 4, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x901, 0, "0000.JPG"}, \
    {495, 1066, 3, 4, FM_XPP_FOCAL_TEXT_NAME | FM_XPP_FOCAL_TEXT_EXACT, 0x902, '_', "0000.JPG"}, \
    {497, 602, 50, 0x32, 0, 0xae7, 0, 0}, \
    {582, 602, 50, 0x32, 0, 0xae7, 0, 0}, \
    {583, 602, 50, 0x32, 0, 0xae7, 0, 0}, \
    {584, 602, 50, 0x32, 0, 0xae7, 0, 0}, \
    {498, 603, 50, 0x32, 0, 0xae9, 0, 0}, \
    {585, 603, 50, 0x32, 0, 0xae9, 0, 0}, \
    {586, 603, 50, 0x32, 0, 0xae9, 0, 0}, \
    {587, 603, 50, 0x32, 0, 0xae9, 0, 0},
#define XPP_FOCAL_PROP_DISPLAY_REC 892u
#define XPP_FOCAL_DISPLAY_REC_LCD 0u
#define XPP_FOCAL_DISPLAY_REC_EVF 1u
#define XPP_FOCAL_DISPLAY_REC_EYE 2u
/* Verified against loaded X-E3 message catalog (*0x029928e0). */
#define XPP_FOCAL_BANNER_LCD_CAPTION 0x366u
#define XPP_FOCAL_BANNER_EVF_CAPTION 0x367u
#define XPP_FOCAL_BANNER_EYE_CAPTION 0x369u
#define XPP_FOCAL_BANNER_LCD_METRICS { 90.0f, 298.0f, 540.0f, 32.0f, 28u }
#define XPP_FOCAL_BANNER_EVF_METRICS { 90.0f, 335.0f, 540.0f, 36.0f, 31u }
#define XPP_FOCAL_BANNER_MS 3350u
#define XPP_FOCAL_SETUP_TAB_KEY 58u
#define XPP_FOCAL_MENU_TABS \
    { 53u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 54u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 55u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 56u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
    { 57u, FOCAL_ACCENT_RED, 0, FOCAL_ASSET_TAB_CAMERA_1 }, \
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
#define XPP_FOCAL_MENU_DRIVE_TABLE 2u
#define XPP_FOCAL_MENU_RESET_TABLE 348u
#define XPP_FOCAL_MENU_CUSTOM_PICKER_TABLE 219u
#define XPP_FOCAL_MENU_DISPLAY_CUSTOM_TABLE 366u
#define XPP_CONFIRM_DIALOGS \
    XPP_CONFIRM_DIALOG(0x7cbu, 0x9a5u, 0x342u, 0x344u, 0x34bu, 0x34cu) \
    XPP_CONFIRM_DIALOG(0x82bu, 0x345u, 0x349u, 0x34au, 0x34bu, 0x34cu) \
    XPP_CONFIRM_DIALOG(0x82cu, 0x346u, 0x347u, 0x348u, 0x34bu, 0x34cu)
#define XPP_CONFIRM_DIALOG(caption, title, first, second, accept, cancel) \
    { (caption), (title), (first), (second), (accept), (cancel) },
/* C_REC_MENU states from Pixel Mapping twin 0x14cd6f8 (stores 0x1f and 0x20 into 0x1c97f7a). */
#define XPP_FOCAL_NATIVE_DIALOG_FIRST 0x1eu
#define XPP_FOCAL_NATIVE_DIALOG_LAST 0x20u
#define XPP_FOCAL_MENU_MY_TITLE 0x5c0u
/* my_menu_stock_count twin 0x1425648 compares with 0x67. */
#define XPP_FOCAL_MENU_MY_EMPTY_KEY 0x67u
#define XPP_FOCAL_MENU_ROWS_PER_PAGE 8u
#define XPP_FOCAL_MENU_TAB_CAPACITY 7u
#define XPP_FOCAL_MENU_FIXED_TABS 6u
#define XPP_FOCAL_MENU_MY_TAB 6u
#define XPP_FOCAL_SECTION_PROPERTY 8u
#define XPP_FOCAL_AXIS_MIN_ROWS 3u
#define XPP_FOCAL_VALUE_MAX_WIDTH 200u
#define XPP_FOCAL_Q_TABLE 3u
#define XPP_FOCAL_Q_TILES 16u
#define XPP_FOCAL_Q_SECTION_PROPERTY XPP_FOCAL_SECTION_PROPERTY
#define XPP_FOCAL_Q_TITLE_WORD 0u
#define XPP_FOCAL_Q_CAPTION_WORD 2u
#define XPP_FOCAL_Q_ART_WORD 3u
#define XPP_FOCAL_Q_MAX_VALUES 64u
#define XPP_FOCAL_Q_STATE_OFFSET 32u
#define XPP_FOCAL_Q_PROP_NONE 489u
#define XPP_FOCAL_Q_PROP_CUSTOM_SETTING 40u
#define XPP_FOCAL_Q_PIXEL_L_LAST 4u
#define XPP_FOCAL_Q_PIXEL_M_LAST 8u
#define XPP_FOCAL_Q_PROP_ISO 620u
#define XPP_FOCAL_Q_PROP_ISO_AUTO 650u
#define XPP_FOCAL_Q_ISO_AUTO_FIRST 0x20u
#define XPP_FOCAL_Q_ISO_AUTO_LAST 0x22u
#define XPP_FOCAL_Q_ISO_TABLE 0x37u
#define XPP_FOCAL_Q_ISO_FIELD 6u
#define XPP_FOCAL_Q_GVFF_MAGIC 0x46465647u
#define XPP_FOCAL_Q_VALUE_GAP 8u
#define XPP_FOCAL_Q_MOD_ICON_TAG 0xff00f000u
#define XPP_FOCAL_Q_MOD_ICON_MASK 0xfffff000u
#define XPP_FOCAL_Q_PROP_QUALITY 515u
#define XPP_FOCAL_Q_PROP_FOCUS 580u
#define XPP_FOCAL_Q_PROP_FOCUS_MOVIE 586u
#define XPP_FOCAL_Q_PROP_FOCUS_AREA 832u
#define XPP_FOCAL_Q_PROP_FACE_DETECT 887u
/* MOVIE byte 0x2c verified near movie_drive; face-mode offset 0xa6 = 0x9a + 0x0c input_settings shift. */
#define XPP_FOCAL_Q_RECORD_MODE_MOVIE 0x2cu
#define XPP_FOCAL_Q_MANUAL_FOCUS_MODE 0u
#define XPP_FOCAL_Q_RAW_QUALITY_KEY 4u
#define XPP_FOCAL_Q_FACE_METERING_KEY 0u
#define XPP_FOCAL_Q_FACE_MODE_EXCLUDED 2u
#define XPP_FOCAL_Q_FACE_FOCUS_AREA_LIMIT 2u
#define XPP_FOCAL_Q_FACE_MODE_OFFSET 0xa6u
#define XPP_FOCAL_Q_ICON_FACE_PHOTOMETRY 0xff0002c4u
#define XPP_FOCAL_Q_ICON_MF 0xff0002c5u
#define XPP_FOCAL_Q_ICON_RAW_SIZE 0xff0002c6u
#define XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE 528u
#define XPP_FOCAL_FN_KELVIN_TABLE 120u
#define XPP_FOCAL_STOCK_SCREENS \
    206, XPP_WB_TABLE_ID, 218, 223, 248, 249, 342, 346, 371, 432, 486, \
    449, 450, XPP_FOCAL_MENU_CSAVE_KELVIN_TABLE, XPP_FOCAL_FN_KELVIN_TABLE, \
    540, 541, 542, 543, 544, 545
/* FUNCTION (Fn) SETTING: body diagram GVFF 0xff000122 (416x384, 32 paths);
 * 8 green callout marker boxes measured from GVFF 0xff000119..0xff000120 (table 372 has 8 rows). */
#define XPP_FN_BUTTON_TABLE 372u
#define XPP_FN_CHOOSER_TABLE 487u
#define XPP_FN_DIAGRAM_ARTWORK 0xff000122u
#define XPP_FN_DIAGRAM_FIRST_PATH 4u
#define XPP_FN_DIAGRAM_LEFT 61
#define XPP_FN_DIAGRAM_TOP 60
#define XPP_FN_DIAGRAM_WIDTH 416
#define XPP_FN_DIAGRAM_HEIGHT 384
#define XPP_FN_ROWS_TOP 72
#define XPP_FN_MARKER_RED 0x78u
#define XPP_FN_MARKER_GREEN 0xdcu
#define XPP_FN_MARKER_BLUE 0x00u
#define XPP_FN_MARKERS \
    {303, 66, 14, 15}, {154, 253, 20, 48}, {139, 268, 48, 20}, {141, 268, 48, 20}, \
    {154, 255, 20, 48}, {233, 197, 12, 10}, {309, 217, 13, 17}, {253, 203, 25, 8}
#define XPP_SETP_PHOTOMETRY 802u
#define XPP_WB_SHIFT_MAP_ART 0xff000092u
#define XPP_WB_TUNING_R 554u
#define XPP_WB_TUNING_B 567u
#define XPP_WB_TABLE_ID 209u
#define XPP_WB_CUSTOM_FIRST 1u
#define XPP_WB_KELVIN 4u
/* Verified from X-E3 backup_set_field (0xbbec10) jump table against live_picker_bank0 (0x011c3bcc). */
#define XPP_LIVE_WB_OFFSET 0x117u
#define XPP_LIVE_WB_KELVIN_OFFSET 0x118u
#define XPP_LIVE_WB_PROPERTY 485u
#define XPP_LIVE_REBUILD_AUX_PROPERTY 884u
#define XPP_LIVE_WB_KELVIN_PROPERTY XPP_SETP_KELVIN
#define XPP_LIVE_FILM_OFFSET 0x13bu
#define XPP_LIVE_FILM_FILTER_1_OFFSET 0x13cu
#define XPP_LIVE_FILM_FILTER_2_OFFSET 0x13du
/* GL host: LCD OSD 720x480, EVF 1024x768, EGL semaphore 0x3b (0xcd4d8c). */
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
#define FM_INTERNAL_BACKUP_PREFIX "XE3"

/* focalized-ui/xpp/mode_switch.c. Located by tools/bringup/locators/xpp_mode_switch.py:
 * stock's tab-list handler (update device 1: 0x014bb314, device 2: 0x014c1644; X-T20 0x0141f698)
 * checks parameter 0x60 and both categories, requests operation 3, stores destination 8 through
 * 0x00c0647c and the entry flags 0, 0, 0, 1 at ui_info 0x0123ebe8 + 0xba4e. The return tail
 * (0x014c93c0, 0x014cf6f0) requests 4 and stores 6: this body numbers both menus one higher than
 * the X-T20. */
#define XPP_FOCAL_DIRECT_MODE_SWITCH 1
#define XPP_MODE_SWITCH_RECORD_PARAMETER 0x60u
#define XPP_MODE_SWITCH_SHOT_CATEGORIES {0x20d0000u, 0x2030000u}
#define XPP_MODE_SWITCH_SHOOTING_MENU 6u
#define XPP_MODE_SWITCH_SETUP_MENU 8u

#endif
