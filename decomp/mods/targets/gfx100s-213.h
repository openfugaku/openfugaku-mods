#ifndef GFX100S_213_TARGET_H
#define GFX100S_213_TARGET_H

/* The firmware id this header is the target header of (gfx100s-213.json "firmware"). */
#define FM_FIRMWARE_ID "gfx100s-213"

/* GFX100S DRAM has no 0x40000000 uncached alias; LCD overlay is 1024x768;
 * media find request codes and 64 MiB internal NOR flash backup parameters. */
#define XPP_UNCACHED_ALIAS_MASK 0x0u
#define XPP_OVERLAY_LCD_WIDTH 1024u
#define XPP_OVERLAY_LCD_HEIGHT 768u
#define XPP_MEDIA_FIND_FIRST 0x1376u
#define XPP_MEDIA_FIND_NEXT 0x1377u
#define XPP_MEDIA_FIND_END 0x6u
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "GFX"

/* lib/menu: pages on the I.Q. list are real page tables (required for child pages under
 * fujimod_page_item such as internal-data-backup's FM_internal_backup_page; stock's I.Q.,
 * SHOOTING SETTING, and SET-UP tabs all open kind-8 sub-pages identically on GFX100S 2.13).
 * Capacity and disjoint internal IDs match xt3-511.h (GFX100S stock tables end at 1237,
 * properties at 0x88f, and Fn/Q keys below 0x80). */
#define XPP_MENU_IQ_PAGE_TABLES 1
/* Stock REC-menu kind-8 sub-page index (0x017dbed4, id 383: idx 0x80, kind 8, prop 9, rpp 8,
 * w[0]=title, w[2]=label, screen 0x152 0x03c910dc; identical layout to SETUP_SAVE_TBL 0x93,
 * plus whitelisted in REC half-press S1 exit 0x020182b4 and REC menu close 0x0214d0d4). */
#define XPP_REC_PAGE_INDEX 0x80u
#define XPP_MENU_CAPACITY_CHECK 1
#define XPP_MENU_PAGES_MAX 10
#define XPP_MENU_VALUE_POOL 152
#define XPP_MENU_PAGE_ROWS 16
#define XPP_MENU_ENTRY_PROPERTY 0x7101
#define XPP_MENU_ENTRY_QUICK_ID 0x7220
#define XPP_MENU_ENTRY_SETUP_ID 0x7221
#define XPP_MENU_ENTRY_KEY 0xfe
#define XPP_MENU_ENTRY_ITEM 0x7f10
#define XPP_MENU_PAGE_ID 0x7600

/* custom-settings-bkt (xpp/menu.c):
 * GFX100S uses a physical DRIVE button rather than a drive dial:
 *  - DRIVE > BKT (UIMENUCOM_DRV_BKT_TBL, bkt_select_table 0x01500be8, property 0x609
 *    UI_SETP_DRV_MENU_BKT, kind 13): keys 0 AE BKT, 1 FILM SIMULATION BKT (drive 6),
 *    2 DYNAMIC RANGE BKT, 3 FOCUS BKT. Word 1 is the 36x36 DRIVE icon (inherited from the
 *    FILM SIMULATION BKT like row); word 3 is the caption message. Key 4 is CUSTOM SETTINGS BKT.
 *  - SHOOTING SETTING (UIMENUCOM_RECMENU_REC_TBL, bkt1_setting_table 0x015537b8, kind 0) holds
 *    stock's AE BKT SETTING (0x3d), FILM SIMULATION BKT (0x125) and FOCUS BKT (0x126) rows with
 *    captions in word 1. CUSTOM SETTINGS BKT is inserted directly after FILM SIMULATION BKT. */
#define XPP_MENU_BKT 1
#define XPP_SETP_BKT_SELECT 0x609u
#define XPP_BKT_FILM_CHOICE 1u
#define XPP_BKT_CUSTOM_SETTINGS_CHOICE 4u
#define XPP_BKT_FILM_ROW_KEY 0x125u
#define XPP_BKT_SELECT_TEXT_WORD 3
#define XPP_BKT_SELECT_BADGE_WORD (-1)
#define XPP_BKT_PAGE_LABEL_WORD 1
#define XPP_BKT_SELECT_ROWS(X) \
    X(0) X(XPP_BKT_FILM_CHOICE) X(2) X(3)
#define XPP_BKT_PAGE_ROWS(X) \
    X(0x4du, recmenu_selftimer_table) \
    X(0x4eu, recmenu_selftimer_config_table) \
    X(0x4fu, recmenu_selftimer_led_blink_table) \
    X(0xb7u, recmenu_interval_table) \
    X(0xb8u, recmenu_interval_stab_table) \
    X(0x3du, bkt_ae_table) \
    X(XPP_BKT_FILM_ROW_KEY, bkt_film_table) \
    X(0x126u, bkt_focus_table) \
    X(0x21u, recmenu_photometry_table) \
    X(0xd0u, recmenu_shutter_type_table) \
    X(0xd1u, recmenu_anti_flicker_table) \
    X(0x01u, recmenu_iso_table) \
    X(0x61u, setup_blurring_table) \
    X(0x1d5u, recmenu_crop_mode_table) \
    X(0x7au, recmenu_wlan_table)

/* lib/development/xp4/film-bracket capabilities on GFX100S 2.13:
 *  - 6 stock custom banks (C1..C6), up to 5 extra profiles (6 frames total, hardware-proven ceiling).
 *  - All 14 IQ fields + per-frame WB + WB Shift R/B (16 settings total), converted via
 *    setp_conv_tables column 0 -> column 2 (including signed CLARITY, MONO_WC, MONO_MG).
 *  - Dynamic 1..6 frame count, active C-bank deduplication, safe 1-frame fallback (RAW ONLY /
 *    C1+only-C1), automatic single-.RAF in RAW+JPEG, and opt-in grouped DCF filenames (OFF by default). */
#define XPP_BKT_CUSTOM_SLOTS 6u
#define XPP_BKT_MAX_LATER 5u
#define XPP_BKT_FILM_DRIVE 6u
#define XPP_BKT_REQUEST_DRIVE 0x08c8u
#define XPP_BKT_FILM_PROPERTY 0x0451u
#define XPP_BKT_REQUEST_FILM 0x08e0u
#define XPP_BKT_FILM_LAST 0x18u
#define XPP_BKT_FILM_CONVERT 1
#define XPP_BKT_FIELDS(X) \
    X(0x0476u, 0x08dfu) /* COLOR */ \
    X(0x0478u, 0x08deu) /* SHARPNESS */ \
    X(0x03e5u, 0x08e8u) /* HIGH_ISO_NR */ \
    X(0x047cu, 0x092fu) /* HIGHLIGHT */ \
    X(0x047eu, 0x0930u) /* SHADOW */ \
    X(0x00fau, 0x0c88u) /* GRAIN_EFFECT */ \
    X(0x00fbu, 0x5e5du) /* GRAIN_SIZE */ \
    X(0x00fdu, 0x0ce7u) /* COLOR_CHROME */ \
    X(0x00feu, 0x5e5cu) /* COLOR_CHROME_BLUE */ \
    X(0x00ffu, 0x0cf8u) /* SMOOTH_SKIN */ \
    X(0x03e7u, 0x5e6au) /* CLARITY (signed -5..+5) */ \
    X(0x0465u, 0x0cdfu) /* MONO_WC (signed -18..+18) */ \
    X(0x0467u, 0x5e69u) /* MONO_MG (signed -18..+18) */

#define XPP_BKT_HAS_WB 1
#define XPP_BKT_PROP_WB_MODE 0x03d7u
#define XPP_BKT_PROP_WB_KELVIN 0x03d9u
#define XPP_BKT_PROP_WB_SHIFT_R_CONV 0x0482u
#define XPP_BKT_PROP_WB_SHIFT_B_CONV 0x04a0u
#define XPP_BKT_REQ_WB_MODE 0x08dbu
#define XPP_BKT_REQ_WB_SHIFT_R 0x08dcu
#define XPP_BKT_REQ_WB_SHIFT_B 0x08ddu
#define XPP_BKT_REQ_WB_KELVIN 0x0932u
#define XPP_BKT_REQ_AWB_GAINS 0x1b3eu
#define XPP_BKT_REQ_WB_ISO_GAIN 0x1b64u
#define XPP_BKT_REQ_WB_UNDERWATER 0x3358u
#define XPP_BKT_REQ_WB_R 0x3fe0u
#define XPP_BKT_REQ_WB_G 0x3fe2u
#define XPP_BKT_REQ_WB_B 0x3fe4u
#define XPP_BKT_REQ_WB_CODE 0x401cu
#define XPP_BKT_REQ_APPLY_WB_SHIFT 0x416cu
/* Verified against 0x01197f90 (R) and 0x011982f4 (B) for WB modes 0..13. */
#define XPP_BKT_WB_SHIFT_R_PROPS \
    0x483u, 0x484u, 0x485u, 0x48au, 0x48bu, 0x48cu, 0x48du, \
    0x48eu, 0x48fu, 0x490u, 0x486u, 0x487u, 0x488u, 0x489u
#define XPP_BKT_WB_SHIFT_B_PROPS \
    0x4a1u, 0x4a2u, 0x4a3u, 0x4a8u, 0x4a9u, 0x4aau, 0x4abu, \
    0x4acu, 0x4adu, 0x4aeu, 0x4a4u, 0x4a5u, 0x4a6u, 0x4a7u

#define XPP_BKT_HAS_DYNAMIC_FRAMES 1
#define XPP_BKT_PROP_RAW_MODE 0x00cbu
#define XPP_BKT_REQ_RAW_MODE 0x0906u
#define XPP_BKT_REQ_CNUM 0x3380u
#define XPP_BKT_REQ_RNUM 0x53f4u

#define XPP_BKT_HAS_SINGLE_RAF 1
/* 0x022fa598 calls reccf_media_write(req, kind, param_1 + 7, &err) where param_1 + 7 is
 * ctx = bk_param + 0x1c; reccf_media_skip_notify takes bk_param = ctx - 0x1c. */
#define XPP_BKT_MEDIA_CTX_TO_PARAM_OFF 0x1cu

#define XPP_BKT_HAS_GROUPED_NAMES 1
/* 0x0229951c calls reccf_dcf_alloc_name(drive, dst, 0, req + 0x94a) where dst is a
 * 0x270-byte DCF path/metadata buffer (+0x50: 8-byte folder name, +0x6c: u16 folder, +0x6e: u16 file). */
#define XPP_BKT_REQ_DCF_ARG_OFF 0x094au
#define XPP_BKT_DCF_DST_FOLDER_NAME_OFF 0x50u
#define XPP_BKT_DCF_DST_FOLDER_NUM_OFF 0x6cu
#define XPP_BKT_DCF_DST_FILE_NUM_OFF 0x6eu

#endif
