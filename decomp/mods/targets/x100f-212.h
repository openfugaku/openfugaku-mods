/* x100f-212 (X100F 2.12) target header for X-Processor Pro mod builds, force-included into every
 * unit (decomp/mods/targets/x100f-212.json "header"). It sets the switches and stock addresses of
 * the shared libraries where the X100F differs from the X-T20 defaults those sources carry. Static
 * evidence unless a line says otherwise.
 *
 *
 * The stock row lists below are generated from the X100F menu tables; regenerate rather than edit.
 */
#ifndef XPP_TARGET_X100F_212_H
#define XPP_TARGET_X100F_212_H

/* CS0 from x100f-212 flash.generated.json. The stock flash_read_wait
 * wrapper at 0xc4d930 calls 0xc4d560. Its exclusive-end check at 0xc4d5ac
 * accepts 0xf4000000. The backup prefix plus _NNN must fit an 8.3 name. */
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "X10F"

/* lib/films/live-preview: the X-Processor Pro color unit live view and stills read. */
#define XPP_LIVE_COLOR_BASE 0xfff47000u

/* Setting codes (menu table headers; X-T20 value in the comment). */
#define XPP_SETP_QUALITY 0x1cc      /* 0x1ca */
/* Existing Highlight Meter backend's PHOTOMETRY selection and INFO match. */
#define XPP_SETP_PHOTOMETRY 0x2d3u
#define XPP_HIGHLIGHT_INFO_MULTI_ICON 0xff000370u
#define XPP_SETP_NR 0x1b0           /* 0x1ae */
/* lib/development/xpp/noise-floor: the NR unit block nr_unit_block (0x19e7c28) as nr_unit_write (0xc447ac) receives it in
 * REC, read on the camera (-4, 0, +4, and
 * -6 over stored -4): the X-T20's layout, 0xc8966432 at +0x2c, +0x44 and +0x5c and the strength in the 15 other
 * words of +0x30..+0x70, at 24, 96 and 144: 0.6 of the X-T20's 40, 160 and 240. -5 and -6 follow the X-T20's
 * rule at that scale: -4 less one step below neutral (18), and zero. */
/* Quick Start's interval shooting gate in the stock delay calculator. */
#define XPP_SETP_INTERVAL_STATUS 0x1bdu
#define XPP_NR_LIKE_STRENGTH 24u
#define XPP_NR_MINUS5_STRENGTH 6u
#define XPP_NR_MINUS6_STRENGTH 0u
#define XPP_SETP_FILM_SIM 0x1d6     /* 0x1d4 */
#define XPP_SETP_FUNC_SET 0x1ce     /* 0x1cc, FUNC1_SET..FUNC8_SET 0x1ce..0x1d5 */
#define XPP_SETP_QMENU 0x163        /* 0x161, QMENU slots 0x163..0x172 */
#define XPP_SETP_DRANGE 0x1e2       /* 0x1e0 */
#define XPP_SETP_HIGHLIGHT 0x1ef    /* 0x1ed */
#define XPP_SETP_STILLCOLOR 0x1ed   /* COLOR (recmenu_stillcolor_table header 0x1ed0032) */
#define XPP_SETP_SHADOW 0x1f0       /* 0x1ee */
#define XPP_SETP_OSD_FRAME 0xf4      /* 0xf1: guide_grid 0x23a68b4 passes 0xf4 to osd_setp_get64 where X-T20 0x245ede4 passes 0xf1 */

/* ---- lib/menu target facts (the generated xpp_menu_layout.h interface, hand-authored here) ---- */
/* This body has no menu_layout block: the stock tables, rows and header layout are the X100F's
 * hand-located facts. Defining the generated headers' guards keeps lib/menu/xpp-layout out of
 * the card build (lib/menu/lib.json's xpp target_libs). */
#define XPP_MENU_LAYOUT_H
#ifndef __ASSEMBLER__
struct menu_row;
struct menu_resource;
struct menu_table {
    unsigned short index;
    unsigned short property;
    unsigned int rows_per_page;
    unsigned int zero;
    unsigned int parent;
    const struct menu_row *rows;
    const struct menu_resource *resources;
    unsigned int id;
};
#define XPP_MENU_TABLE(index_, property_, rows_per_page_, parent_, rows_, resources_, id_, kind_, flags_)     ((struct menu_table){ index_, property_, rows_per_page_, 0, parent_, rows_, resources_, id_ })
#define XPP_MENU_ROWS_OFFSET __builtin_offsetof(struct menu_table, rows)
#define XPP_MENU_RESOURCES_OFFSET __builtin_offsetof(struct menu_table, resources)
#if __SIZEOF_POINTER__ == 4
_Static_assert(sizeof(struct menu_table) == 0x1c, "stock menu table header size");
#endif
#endif
#define XPP_MENU_ROW_END 0x7ffffffeu
#define XPP_TEXT_TAG 0xfe000000u
#define XPP_TEXT_TAG_MASK 0xff000000u
#define XPP_DECLARED_TEXT_BIAS 0x0u
#define XPP_OBJECT_MESSAGE 0x10u
#define XPP_OBJECT_TEXT 0xdu
#define XPP_OBJECT_ICON 0x8u
#define XPP_MENU_BOUND_ENTRIES 90
#define XPP_MENU_BOUND_VALUES 26
#ifndef __ASSEMBLER__
extern char ui_info[];
struct xpp_menu_head { unsigned int index; };
extern char custom_set_call_table[], custom_set_save_table[];
extern char quick_brightness_table[], quick_custom_set_call_table[], quick_flash_mode_table[];
extern char quickmenu_af_table[], quickmenu_chroma_table[], quickmenu_drange_table[],
    quickmenu_electric_shutter_table[], quickmenu_facedetect_table[], quickmenu_flash_compensation_table[],
    quickmenu_fsim_table[], quickmenu_grain_table[], quickmenu_highlight_table[], quickmenu_manner_table[],
    quickmenu_mf_assist_table[], quickmenu_mic_level_table[], quickmenu_moviepixel_table[],
    quickmenu_none_table[], quickmenu_nr_table[], quickmenu_photometry_table[], quickmenu_pixel_table[],
    quickmenu_quality_table[], quickmenu_selftimer_table[], quickmenu_shadow_table[], quickmenu_sharpness_table[],
    quickmenu_stillcolor_table[], quickmenu_wb_table[];
extern char recmenu_color_space_table[], recmenu_drange_table[], recmenu_fsim_table[], recmenu_grain_table[],
    recmenu_highlight_table[], recmenu_nr_table[], recmenu_pixel_table[], recmenu_pixelmapping_table[],
    recmenu_quality_table[], recmenu_rawcomp_table[], recmenu_shadow_table[], recmenu_sharpness_table[],
    recmenu_stillcolor_table[], recmenu_wb_table[];
extern char setup_base_table[], setup_button_table[], setup_connect_setting_table[], setup_copyright_table[],
    setup_frame_no_mem_table[], setup_power_table[], setup_r_noise_dec_table[], setup_save_filename_chg_table[],
    setup_save_table[], setup_show_table[], setup_son_red_eye_save_table[], setup_sound_table[];
#endif
#define XPP_UI_INFO_FN_INDEX ((volatile unsigned char *)(ui_info + 0x82b4))
#define XPP_UI_INFO_QUICK_SLOT ((volatile unsigned char *)(ui_info + 0xbc57))
#define XPP_FN_ENTRY_ICON (0xffu << 24 | XPP_ICON_IMAGE_SIZE)
#define XPP_QUICK_ENTRY_ICON (0xffu << 24 | XPP_ICON_IMAGE_SIZE_QUICK)
#define XPP_STOCK_FUNC_ROWS XPP_FUNC_STOCK_ROWS
#define XPP_STOCK_FUNC_ROW_LIST XPP_FUNC_STOCK_ROW_LIST
#define XPP_STOCK_QUICK_ROWS XPP_QUICK_STOCK_ROWS
#define XPP_STOCK_QUICK_ROW_LIST XPP_QUICK_STOCK_ROW_LIST
#define XPP_STOCK_SELECTABLE_ROWS XPP_SELECTABLE_STOCK_ROWS
#define XPP_STOCK_SELECTABLE_ROW_LIST XPP_SELECTABLE_STOCK_ROW_LIST
#define XPP_STOCK_SETUP_SAVE_ROWS XPP_SETUP_SAVE_STOCK_ROWS
#define XPP_STOCK_SETUP_SAVE_ROW_LIST XPP_SETUP_SAVE_STOCK_ROW_LIST
#define XPP_STOCK_IMAGE_ROWS XPP_IMAGE_STOCK_ROWS
#define XPP_STOCK_IMAGE_ROW_LIST XPP_IMAGE_STOCK_ROW_LIST
#define XPP_STOCK_SETUP_ROOT_ROWS XPP_SETUP_ROOT_STOCK_ROWS
#define XPP_STOCK_SETUP_ROOT_ROW_LIST XPP_SETUP_ROOT_STOCK_ROW_LIST
#define XPP_CHOOSER_INDEX XPP_MENU_FN_CHOOSER
#define XPP_CHOOSER_ROWS_PER_PAGE 0xbu
#define XPP_CHOOSER_KIND 0u
#define XPP_CHOOSER_FLAGS 0u
#define XPP_CHOOSER_ID XPP_MENU_FN_PIXEL_KEY
#define XPP_CHOOSER_HEAD { XPP_CHOOSER_INDEX }
#define XPP_QUICK_HEAD { XPP_QUICK_INDEX }
#define XPP_SETUP_OPTION_HEAD { XPP_SETUP_OPTION_INDEX }
#define XPP_IMAGE_OPTION_HEAD { XPP_IMAGE_OPTION_INDEX }
#define XPP_PAGE_HEAD { XPP_PAGE_INDEX }
#define XPP_PIXEL_CHOOSER_KEY XPP_MENU_FN_PIXEL_KEY
#define XPP_BUTTONS_LIST_HEAD { XPP_SETUP_BUTTONS_POPUP }
#define XPP_MOVIE_LIST_HEAD { XPP_MENU_IQ }
#define XPP_QUICK_INDEX XPP_MENU_QUICK_POPUP
#define XPP_QUICK_ROWS_PER_PAGE 5u
#define XPP_QUICK_KIND 0u
#define XPP_QUICK_FLAGS 0u
#define XPP_SETUP_OPTION_INDEX XPP_MENU_SETUP_POPUP
#define XPP_SETUP_OPTION_ROWS_PER_PAGE 8u
#define XPP_SETUP_OPTION_KIND 0u
#define XPP_SETUP_OPTION_FLAGS 0u
#define XPP_IMAGE_OPTION_INDEX XPP_MENU_IQ
#define XPP_IMAGE_OPTION_ROWS_PER_PAGE 8u
#define XPP_IMAGE_OPTION_KIND 0u
#define XPP_IMAGE_OPTION_FLAGS 0u
#define XPP_LIST_ROWS_PER_PAGE 8u
#define XPP_PAGE_INDEX XPP_MENU_SETUP_POPUP
#define XPP_PAGE_ROWS_PER_PAGE 8u
#define XPP_PAGE_KIND 0u
#define XPP_PAGE_FLAGS 0u
#define XPP_PAGE_KEY (XPP_MENU_SETUP_POPUP & 0xff)
#define XPP_MENUCOM_PROPERTY 6u
#define XPP_FN_PROPERTY XPP_SETP_FUNC_SET
#define XPP_FN_PROPERTIES 8u
#define XPP_Q_PROPERTY XPP_SETP_QMENU
#define XPP_Q_PROPERTIES 16u
#define XPP_OSD_FRAME_SETTING XPP_SETP_OSD_FRAME
/* The list footer's hint (body draw at 0x23b38c8): a text draw whose caller returns to 0x23b38f0,
 * resource 0x919 EXIT as a type-9 text object. An engine I.Q. page draws resource 0x447 BACK there
 * instead (pressing BACK goes up one level). */
#define XPP_FOOTER_TEXT_CALLER 0x23b38f0u
#define XPP_FOOTER_TEXT_TYPE 9
#define XPP_FOOTER_EXIT_TEXT 0x919u
#define XPP_FOOTER_BACK_TEXT 0x447u
/* fn_overview_assignment_objects: 0x54-byte objects per Fn button (three states, then a stock fallback draw). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 4u

/* Menu indices and table IDs (lib/menu), read from the X100F tables: FUNCTION_PXL_TBL
 * 0xe67e88 (header 0x1c7030a, ID 0xa), the Q popups (0x203; word 1 is the row count on 24 of
 * 28 stock Q popups, always 5 on the X-T20), SAVE DATA SET-UP popups (0x44a) and the I.Q. page (0x32). */
#define XPP_MENU_FN_PIXEL_KEY 0xa       /* 8 */
#define XPP_MENU_FN_CHOOSER 0x30a       /* 0x208 */
#define XPP_MENU_QUICK_POPUP 0x203      /* 0x102 */
#define XPP_MENU_QUICK_COUNT(rows) (rows)
#define XPP_MENU_SETUP_POPUP 0x44a      /* 0x34b */
/* A popup of a row on the SET-UP section list itself (MENU THEME, QUICK START): class 4 (the sub-list popup screen)
 * with SETUP_TBL's own key 0x37. The class-4 screen draws the list behind the popup from menu_table_by_key(low
 * byte) and the popup's choices from that list's cursor row's child. With 0x44a (SAVE DATA SET-UP, 4 rows) the
 * section list's cursor row (5 QUICK START, 8 MENU THEME) named no row there, so the popup drew empty (camera card
 * M, 11-10; emulator setupfix). The class-4 list reads row labels from resource word 2 (SETUP_TBL's are in word 1),
 * so lib/menu also copies each section row's label into word 2 of its resource copy. */
#define XPP_MENU_SETUP_ROOT_POPUP 0x437
#define XPP_MENU_IQ 0x32                /* 0x2e */

/* lib/menu switches (off unless a target header turns them on). */
#define XPP_MENU_ROW_GREY 1             /* XPP_MENU_ROW_RULE gray: stock rows shown disabled (d-range-priority) */
/* The shared menu projection on the manual release declares 118 items. Nine are pages
 * and 22 are owned by dynamic pages. With RECIPES this takes 88 slots. Keep the two
 * optional slots outside the stock and placeholder ranges. The old table pair at
 * 0x7f02 reached the page tables and row 80 reached the placeholder at 0x7f60.
 * Stock table IDs <= 0x25c, indices <= 0x782, properties <= 0x42b (units 5/6/7). */
#define XPP_MENU_ENTRIES_MAX XPP_MENU_BOUND_ENTRIES
#define XPP_MENU_ENTRY_PROPERTY 0x7101
#define XPP_MENU_ENTRY_QUICK_ID 0x7220
#define XPP_MENU_ENTRY_SETUP_ID 0x7221
#define XPP_MENU_ENTRY_ITEM 0x7400
/* Preserve existing Fn/Q values counting down from 0x7e. Stock's highest value
 * is 0x3b (FUNC row list below). Only assignable rows consume these keys. */
#define XPP_MENU_STOCK_KEY_MAX 0x3b
#define XPP_MENU_VALUE_POOL 300        /* x100f-t (camera test T): the emulator counts 125 entries' + 174 dynamic item rows'
                                         * = 299 (x100f-entries 212, x100f-filmcam 22, x100f-tonefx 50, x100f-randomfx,
                                         * focus-peaking, raw-crop-file), + 1 spare (290 was TOO_MANY). Reserved once at
                                         * prepare; dynamic rows 397 of 398, pages 25 of 26. x100f-monomove: MONOCHROMATIC COLOR moved from the I.Q. list (1 entry, 1 value) to a FILM EFFECTS dynamic row (+1 row, 1 value): 124 entries' + 175 dynamic = 299, entries -1. lib/menu value pool: choices of every entry together (x100f-diet: camera test Q +
                                         * Epic 2 + NEGATIVE declares 141; 83 spare for the ports to come). Each slot
                                         * is 169 B (three records, a row, a label); the old fixed tables held
                                         * 16 per entry (800 here, 135 KB). Too small: xpp_menu_status TOO_MANY.
                                         * x100f-entries: 114 entries' + 98 dynamic item rows' = 212; x100f-tonefx:
                                         * + 1 (MONOCHROMATIC COLOR's row) + 49 (VIGNETTE 6, HIGHLIGHT ROLLOFF 5, the
                                         * SPLIT TONING row's label 1, its five rows 37) = 262, + 2 spare. */
#ifdef XPP_MENU_IQ_PAGES
#define XPP_MENU_PAGES_MAX 14           /* pages per card (default 4): camera test R's 11 + GRAIN EFFECT (x100f-grain) = 12,
                                         * + MIST FILTER (TYPE, GRADE) + 1 spare; IDs 0x7f66..0x7f73 */
#define XPP_MENU_PAGE_PLACEHOLDER_ID 0x7ee0  /* the pages' placeholder children 0x7ee0..0x7eed (x100f-grain): 0x7f66 + 2 x 14
                                         * no longer fits below 0x7f7f; 0x7e4c..0x7eff is past the dynamic value tables
                                         * (0x7d00 + 332) and no stock table ID, index or property reaches 0x7e00 (stock
                                         * IDs <= 0x25c, indices <= 0x782, properties <= 0x42b) */
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7ef0  /* the lists' placeholder children 0x7ef1..0x7ef6 (x100f-mist2): with 50 entries the
                                         * entries' tables take 0x7f02..0x7f65, which overlapped the old 0x7f61..0x7f66 (the
                                         * lookup answered entry 47..49's tables for the lists' placeholder children). Above the
                                         * pages' placeholder children 0x7ee0..0x7eed, below 0x7f00; no stock ID reaches 0x7e00 */
#define XPP_MENU_PAGE_ROWS 24           /* rows a page holds, placeholders included (HIDE FILMS: 15) */
#define XPP_MENU_PAGE_LAYOUTS_MAX 16    /* page layouts menu-order's layout.c names (x100f-nest: the X70 tree's 15
                                         * folders); a layout whose page is not on the card takes no page slot */
#define XPP_MENU_PAGE_ID 0x7f67         /* x100f-afmf: 0x7f67..0x7f74 (14 pages), one up so the AF/MF tab's placeholder
                                         * child takes 0x7f66 (the lists' were XPP_MENU_PLACEHOLDER_ID + list 1..6; now XPP_MENU_LIST_PLACEHOLDER_ID).
                                         * Before: x100f-menunest: 8 pages 0x7f66..0x7f6d and their placeholder children
                                         * 0x7f6e..0x7f75 (x100f-epic2k: 12 pages, up to 0x7f7d), above the lists' placeholder children 0x7f61..0x7f65, so
                                         * XPP_MENU_ENTRIES_MAX may grow to 50 (Epic 2: 50). Stock: no table ID, index,
                                         * property or row key in 0x7f00..0x7f7f (static scan of units 5/6/7, epic12d
                                         * idscan2.py); the only words 0x7f66..0x7f75 in units 5/6 are a unit-6
                                         * ascending numeric table (0x191cee8); asserted in lib/menu. */
#else
#define XPP_MENU_PAGE_ID 0x7f50         /* lib/menu item pages' table IDs 0x7f50..0x7f53 (default 0x7f40), moved up
                                         * for 36 entries; below PLACEHOLDER_ID 0x7f60 (asserted). Static scan of
                                         * X100F 2.12 units 5/6/7: no stock menu table ID, index, property or row
                                         * key in 0x7f40..0x7f5f (459 tables, IDs <= 0x25c, indices <= 0x782,
                                         * properties <= 0x42b); no literal word or movw of 0x7f50..0x7f53 used as
                                         * an ID (halfword hits are BL offsets / rotated immediates / addresses) */
#endif
#define XPP_MENU_NESTED_FLAT 1          /* a page on the FUJIMOD flat page is flat too (lib/shape-state's SHAPE & ASPECT);
                                         * read only without XPP_MENU_IQ_PAGES (the flat fallback) */
#define XPP_MENU_RELABEL 1              /* xpp_menu_relabel: catalog labels after boot (recipes-lite) */
#define XPP_MENU_DYNAMIC_PAGES_MAX 26     /* x100f-t: 19 (below) + 3 that DISPOSABLE no longer takes (its pages are
                                           * declared) + SPLIT TONING 1 + MONOCHROMATIC COLOR 2 (x100f-tonefx: the
                                           * WC / MG page, the -9..+9 page) = 25, + 1 spare; tables 0x7c00..0x7c19. Before:
                                           * recipes 7 + aspect-ratio's EDIT ASPECT RATIOS 3 (editor, custom ratio, picker)
                                           * + hide-films' HIDE FILMS 2 (the films, a film's SHOW/HIDE) + film-grain's GRAIN
                                           * EFFECT 1 + menu-order's FILM EFFECTS 6 (x100f-entries: the page, HALATION, MIST
                                           * FILTER, LIGHT LEAKS, FILM BORDERS, DATE STAMP) = 19 */
#define XPP_MENU_DYNAMIC_ROWS_MAX 398     /* x100f-t: 353 (below) + RANDOM EFFECTS 1 (x100f-randomfx) + 8 that DISPOSABLE
                                           * no longer takes + 33 (x100f-tonefx, below) = 395, + 3 spare (keys to
                                           * 0x798d, properties to 0x7b8d, value tables to 0x7e8d). Before: recipes: 28 + 26 + 72 + 31 + 25 + 7 (PIN TO) + 48 (a value's choices) = 237,
                                           * + 2 x 6 card-film groups = 249; aspect-ratio: 20 (editor) + 3 (a custom
                                           * ratio) + 33 (ratio picker) = 56; hide-films: XPP_HIDE_FILMS_ROWS (22) + 2;
                                           * film-grain 3; FILM EFFECTS 6 + 2 + 2 + 4 + 3 + 4 = 21; 353 in all, + 3 spare.
                                           * x100f-tonefx: FILM EFFECTS + 3 (VIGNETTE, HIGHLIGHT ROLLOFF, SPLIT TONING) + 5
                                           * (SPLIT TONING's page), MONOCHROMATIC COLOR 2 + 19, a recipe's page + 4 (its
                                           * tone rows) = 33.
                                           * Row keys 0x7800..0x7963, properties 0x7a00..0x7b63, value tables
                                           * 0x7d00..0x7e63: below the pages' placeholder children 0x7ee0 (asserted in
                                           * lib/menu), above every stock ID (table IDs <= 0x25c, indices <= 0x782,
                                           * properties <= 0x42b, item keys < 0x800; asserted) */
/* x100f-entries: rows served as lib/menu dynamic item rows (xpp_menu_dynamic .item: the item's own value popup and apply,
 * no XPP_MENU_ENTRIES_MAX entry, no Fn/Q row, as on the X70, which registers none of them for Fn/Q). camera test S declared 50
 * entries of 50; FILM EFFECTS frees 15 rows for 1 opener row, GRAIN EFFECT 3 for 1: 34 entries. */
#define XPP_MENU_ORDER_DYNAMIC_EFFECTS 1  /* menu-order: FILM EFFECTS and its sub-pages as dynamic pages */
#define XPP_MENU_ROW_HIDE 1             /* XPP_MENU_ROW_RULE hide: stock rows removed from SET-UP lists */
#define XPP_MENU_SHORT_TITLES 1         /* 15-character row titles where the X70 title is longer (the engine cuts at
                                         * 15): D RANGE PRIOR., FRAMING GUIDE, DATED CARD NAME */
#define XPP_MENU_REC_MENU_OPEN 1        /* the REC menu runs in ui mode REC (3), not SETUP_REC: a list page is
                                         * REC + menu_open + an engine table open (emulator 2026-11-09). Without
                                         * it .activate rows (TONE CURVE) and x70_menu_redraw never ran on I.Q. */
#define XPP_MENU_OPEN_LOOKUP_RETURN 0x1366430u   /* stock's menu open 0x1366298 (case 1): the return address of its
                                         * menu_table_by_key call (bl at 0x136642c), made after it set menu_open (0x1366424)
                                         * and before it stores the table in the node: lib/menu answers no engine page there */
#define XPP_MENU_KEY_DEFER_MS 3000      /* lib/menu post.c: injected keys (dynamic EXIT, recipes' OK and LEFT) wait at most
                                         * this long for the camera's keys to be up, then are dropped */
/* tone-curve/xpp: the X70's full TONE CURVE screen over live view instead of the two-row popup (camera test G:
 * the popup lost its keys on the camera). Drawn at screen_draw_finish (0x2308eb8). */
#define XPP_TONE_CURVE_SCREEN 1
/* tone-curve/xpp: the screen's range, the X100F's stock -2..+4 (owner's choice, 2026-11-26, as the X100VI's
 * TONE CURVE reaches +4; with tone-steps every 0.5 up to +4). The earlier -2..+2 (camera test I) let the
 * first open after an SD boot reach +4 and later opens only +2 (camera, 2026-11-26). -4..+4 needs tone-steps'
 * new values. */
#define XPP_TONE_CURVE_MIN (-2)
#define XPP_TONE_CURVE_MAX 4
/* tone-curve/xpp: DISP/BACK on the screen returns to the menu. The REC idle state (app machine 70, state 4) acts
 * on the action rec_key_action (0x1381a1c) returns for a finished key click: 56 SETPARAM_ACCEPT (what a DISP/BACK click gives), 57 MENU_COMMON_START (what a MENU/OK click gives: the menu).
 * The screen passes its closing DISP/BACK on and answers 57 to that caller (rec_idle_action_return 0x13ed1f4) once,
 * so stock opens the menu as after MENU/OK (camera test I: BACK went to live view). */
/* ON: DISP/BACK's press and release go to stock as MENU/OK (lib/menu's filter rewrite, X70_MENU_KEY_TO_STOCK),
 * so the `ui` task opens the menu, and the REC idle state's click query is answered 57 so its machine follows.
 * camera test J (answer 57 only) opened no menu: the menu is opened by the `ui` task's MENU/OK event, not by the REC
 * state alone (emulator: no `ui` machine ran after the answered 57). */
#define XPP_TONE_CURVE_BACK_TO_MENU 1
/* tone-curve/xpp: after each change the screen applies (setp_apply_row), publish the input settings to reccont as
 * stock's own popup does on every cursor move (rec_setparam 0x1462440, message 0x20d): reccont then rebuilds live
 * view's highlight/shadow stage. setp_apply_row alone left live view on the old curve until the next menu close
 * (emulator, x100f-tcshot). Skipped while stock refuses it (rec_setparam_blocked) or a shot is on (S1 held, S2
 * chain, bank-1 flag; capture.md R1: no live-view parameter change from S1 to CAMERA_READY). */
#define XPP_TONE_CURVE_PUBLISH 1
/* lib/menu-stock-choices: the I.Q. list column reads its value through osd_setp_get64 (return site
 * 0x23435a0), not menu_row_info's key, so an extra key (jpeg-max's ULTRAFINE) showed the like key's text
 * (`F`, camera test G). The library hooks osd_setp_get64 and answers that one caller. */
#define XPP_MENU_STOCK_LIST_VALUE_GET64 1

#define XPP_MENU_LABEL_TEXT 1           /* lib/menu: an item's label_text names its row (hide-films' added films) */
#define XPP_MENU_ROW_VISIBLE 1          /* lib/menu: a page row's visible() and xpp_menu_pages_refresh (hide-films' card films) */
#define XPP_MENU_FN_DISPATCH 1         /* lib/menu: an Fn-only row acts in stock's function dispatch (fn_function_dispatch)
                                         * after fn_button_press answers available */
#define XPP_MENU_FN_ACTION 1           /* lib/menu: Fn-only rows that act at the press (raw-view's RAW VIEW, the X70's
                                         * X70_QFN_ASSIGN_FN role), placed after a stock Fn row (fn_after_key) */

/* hide-films: rows from film-sims' I.Q. picker, one per film (9 stock + one per allowed added film);
 * the hidden set in FUJIMOD/SETTINGS.JSN ("x100f_films", hide-films/xpp/hide_films_sims.c). */
#define XPP_HIDE_FILMS_FROM_FILM_SIMS 1
/* hide-films: HIDE FILMS as lib/menu dynamic pages (the films, then a film's SHOW / HIDE), not one menu item per film,
 * so its rows take no XPP_MENU_ENTRIES_MAX entries (x100f-r: camera test R declared 65 entries of 50). */
#define XPP_HIDE_FILMS_DYNAMIC 1
#define XPP_HIDE_FILMS_ROWS (9 + ((XPP_FILM_SIMS_ALLOW) & 1) + ((XPP_FILM_SIMS_ALLOW) >> 1 & 1) + \
    ((XPP_FILM_SIMS_ALLOW) >> 2 & 1) + ((XPP_FILM_SIMS_ALLOW) >> 3 & 1) + ((XPP_FILM_SIMS_ALLOW) >> 4 & 1) + \
    ((XPP_FILM_SIMS_ALLOW) >> 5 & 1) + ((XPP_FILM_SIMS_ALLOW) >> 6 & 1) + \
    XPP_FILM_CARDS)   /* all seven allow bits (0x7f: 16 rows), then the card-film rows (lib/menu shows only the
                       * loaded ones: 16 + 6 = 22 of XPP_MENU_PAGE_ROWS 24) */
/* d-range-priority: the mode and the DR/HL/SH snapshot are the "d_range_priority" section of
 * FUJIMOD/SETTINGS.JSN. Its DR/HL/SH writes are stock values through stock setp_apply_row, kept by
 * stock as usual. A saved HIGHLIGHT / SHADOW key is the stock row key 0..6 (+4 .. -2, setp 0x1ef /
 * 0x1f0: conv tables 0xe57c28 / 0xe51540); the section's validation accepts up to this. */
#define XPP_D_RANGE_PRIORITY_TONE_KEY_MAX 6

/* Epic 2 still passes (lib/still-passes/xpp). lib/clarity's capacity for this body's 6000 x 4000 plane:
 * 188 x 125 cells of 32 pixels (X70 default 4896 x 3264, 153 x 102). */
#define X70_CLARITY_MAX_COLUMNS 188u
#define X70_CLARITY_MAX_ROWS 125u
#define X70_CLARITY_MAX_WIDTH 6000u
#define X70_CLARITY_MAX_HEIGHT 4000u
#define XPP_CLARITY_FRAME_WIDTH 6000u   /* clarity/xpp: the frame its blur zoom is relative to */
/* lib/still-passes/xpp: the effect arena's cell planes, L 3:2 at 24-pixel cells (250 x 167). */
#define XPP_HALATION_CELLS 41750u
#define XPP_HALATION_COLUMNS 384u
/* lib/still-passes/xpp: continuous drive skips every pass but the date stamp (the X70's choice, cont_mode == 1).
 * input_settings 0x112f560 (target symbol, RAM, the live UI/REC input state; not the flash-backed banks)
 * + 4 is the firmware's eContMode byte: its setter 0xbf03f0 traces "$INPUT eContMode %s->%s" (0xe3f67c) and
 * stores it with strb r4,[r3,#4] at 0xbf0488; the enum decoder 0xb58cc0 names 0 OFF, 1 ON (CONTINUOUS,
 * CH 8 fps and CL 5/4/3 fps alike; the rate is the separate byte +0x4c8), 4 AE, 5 FILM SIM, 6 DR, 8 ISO,
 * 9 WB bracket (2, 3, 7, 10 unused here: availability record 0xe4a338 offers {0, 1, 4, 5, 6, 8, 9}).
 * DRIVE's setp_apply_row case 0x14c271c calls the setter and converts back through table 0xe55100; the
 * DRIVE button handler 0x1478600 branches on the same byte. Brackets keep their passes, as on the X70. */
#define XPP_STILL_DRIVE_CONTINUOUS() (input_settings[4] == 1u)
/* lib/still-passes/xpp: 1:1 M (2832 x 2832) and 1:1 S (2000 x 2000) get the passes too. The X100F IMAGE SIZE table
 * 0x18afd38 (49 x {u8 size, variant, aspect, pad, u16 w, h}; searched by 0x15b994c, copied into the shot
 * config by 0x15b9aa0) lists L 6000 x 4000 / 6000 x 3376 / 4000 x 4000, M 4240 x 2832 / 4240 x 2384 /
 * 2832 x 2832, S 3008 x 2000 / 3008 x 1688 / 2000 x 2000. The width floor stays 3008: other planes the
 * firmware knows lie between 2000 and 3008 (2048 x 1536 and 2048 x 1152 in the plane table 0x19bfc08, a
 * vertical panorama's 2160 if it reaches the encoder rotated), so a narrower window qualifies only as an
 * exact square of a primary request (kind 1; thumbnail requests are kind 0 at 160 x 120, the RAF preview is
 * 1920 x 1280, shot config 0x15b9c34). */
#define XPP_STILL_SQUARE_SIZES 2832u, 2000u
/* The PLAYBACK key's split code (lib/menu key filters). Key-name table 0xea3940 ({index | code << 16,
 * name}): KEY_OK 1, KEY_DISPBACK 9, KEY_UP 2, KEY_PLAY 0xa011f -> 10, KEY_Q 42; the key-row table 0xea5218 ({row, code,
 * flag}) maps the rear-ladder PLAY row 9 to 10 the same way (OK row 20 -> 1, BACK 21 -> 9, Q 23 -> 42). X70: 11. */
#define XPP_KEY_K_PLAY 10u
/* The other keys with a role in lib/input, the same table (key id -> code): S2 id 3 -> 8
 * (KEY_S2, the X70's 8 too), DISP/BACK id 0x15 -> 9, the rear command dial ids 0x20/0x21 -> 0x24/0x25 (KEY_CMDL_LEFT /
 * RIGHT; the X70's 43/44). */
#define XPP_KEY_S2 8u
#define XPP_KEY_DISP_B 9u
#define XPP_KEY_CMD_LEFT 0x24u
#define XPP_KEY_CMD_RIGHT 0x25u

/* lib/menu XPP_MENU_LAYOUT: menu-order's card layout (the X70 card's FujiMod rows in its order, with
 * disabled placeholder rows for features not on the card; the X100F port notes). It also opens
 * SCREEN SET-UP and BUTTON/DIAL SETTING to placeholder rows. Read from the X100F tables (sec5):
 * SCREEN SET-UP setup_show_table 0xe64adc = {index 0x447, property 6, 8 a page, parent SETUP_TBL 0xe8e0e8,
 * rows 0xe8af58, resources 0xe9c410, ID 0xfb}, 15 rows; BUTTON/DIAL SETTING setup_button_table 0xe6ea60 =
 * {0x448, 6, 8, 0xe8e0e8, rows 0xe68e80, resources 0xe9b8c0, ID 0xfc}, 8 rows; 48-byte resource records,
 * the row label in word 2 (word 0 the page title). No stock word other than each table's +0x10/+0x14
 * holds those row or resource addresses (literal and movw/movt scans of sec5, sec6 and unit 7). */
#define XPP_MENU_LAYOUT 1
#define XPP_SETUP_SCREEN_ROWS 0xe8af58u
#define XPP_SETUP_SCREEN_RESOURCES 0xe9c410u
#define XPP_SETUP_BUTTONS_ROWS 0xe68e80u
#define XPP_SETUP_BUTTONS_RESOURCES 0xe9b8c0u
#define XPP_SETUP_SCREEN_STOCK_ROWS 15
#define XPP_SETUP_SCREEN_STOCK_ROW_LIST \
    {0xdf, 0xe9a0d0u}, {0xe0, 0xe917ccu}, {0xe1, 0xe67330u}, {0xe2, 0xe91aecu}, {0xe3, 0xe70900u}, \
    {0xe4, 0xe5f520u}, {0xe5, 0xe8bf54u}, {0xe6, 0xe8c19cu}, {0xe7, 0xe9caccu}, {0xe8, 0xe8637cu}, \
    {0xe9, 0xe702acu}, {0xea, 0xe9a3b4u}, {0xec, 0xe6a6f0u}, {0xed, 0xe6cc28u}, {0xee, 0xe8c51cu},
/* The lists' own menu indices, which their stock rows' option popups use (0xe81920 SHUTTER AF, 0xe70aec SHUTTER AE,
 * 0xe6ea44 AE/AF-LOCK MODE, 0xe95c0c, 0xe91628: index 0x448, parent setup_button_table): lib/menu gives an item row
 * of these lists the same popup index, so the popup draws its own list behind it (x100f-controls). */
#define XPP_SETUP_SCREEN_POPUP 0x447
#define XPP_SETUP_BUTTONS_POPUP 0x448
#define XPP_SETUP_BUTTONS_STOCK_ROWS 8
#define XPP_SETUP_BUTTONS_STOCK_ROW_LIST \
    {0xef, 0xe91628u}, {0xf0, 0xe67a84u}, {0xf1, 0xe653f0u}, {0xf4, 0xe81920u}, {0xf5, 0xe70aecu}, \
    {0xf9, 0xe6ea44u}, {0x57, 0xe6d228u}, {0xfb, 0xe95c0cu},

/* lib/menu XPP_MENU_AFMF: the REC menu's AF/MF tab as a lib/menu list (x100f-afmf; lib/menu README "The AF/MF tab").
 * Read from sec5: menu_table_registry 0xea2b04 id 0x33 -> 0xea1330 = {index 0x33, property 6, 8 a page, parent
 * 0xe9ffac (the tab root, as the I.Q. list 0xe70c20's), rows 0xe6f4d4, resources 0xe5cf3c, ID 0x33}, 15 rows ended by
 * {0x7ffffffe, 0}; 48-byte records, word 0 the tab title 0x5a1, word 1 the row label. Its option popups carry index
 * 0x33 (FOCUS AREA 0xe5f5f0 = {0x33, 0x211, ..}); MF ASSIST 0xe6e338 (0x43f) and RELEASE/FOCUS PRIORITY 0xe90fbc
 * (0x440) open class-4 sub-lists. Rows (emulator, re/afmf): FOCUS AREA, AF MODE, AF POINT DISPLAY, NUMBER OF FOCUS
 * POINTS, PRE-AF, AF ILLUMINATOR, FACE/EYE DETECTION SETTING, AF+MF, MF ASSIST, FOCUS CHECK, INTERLOCK SPOT AE & FOCUS
 * AREA, INSTANT AF SETTING, DEPTH-OF-FIELD SCALE, RELEASE/FOCUS PRIORITY, CORRECTED AF FRAME. No stock word but the table's +0x10/+0x14 holds the row or resource address (word and
 * movw/movt scans of sec5 and sec6). Below the tab level stock UP/DOWN (0x13eff58 / 0x13f04a8) change tab only from
 * index keys 0x32/0x37/0x38/0x39 (UP) and 0x36/0x37/0x39 (DOWN), so on a 0x33 page the cursor step wraps; the AF/MF
 * list itself changes tab at its top as stock (emulator: UP on FOCUS & SCENE -> I.Q. list). */
#define XPP_MENU_AFMF 1
#define XPP_MENU_AFMF_INDEX 0x33
#define XPP_MENU_AFMF_EXTRA 6           /* FOCUS & SCENE, AF RANGE, AF MISS (rows or placeholders) + 3 spare */
#define XPP_AFMF_TABLE 0xea1330u
#define XPP_AFMF_ROWS 0xe6f4d4u
#define XPP_AFMF_RESOURCES 0xe5cf3cu
#define XPP_AFMF_STOCK_ROWS 15
#define XPP_AFMF_STOCK_ROW_LIST \
    {0x32, 0xe5f5f0u}, {0x28, 0xe90ee0u}, {0x2b, 0xe9e5f0u}, {0xca, 0xe9408cu}, {0x0d, 0xe808e0u}, \
    {0x50, 0xe9a0ecu}, {0x13, 0xe973f4u}, {0xcc, 0xe605c0u}, {0x7c, 0xe6e338u}, {0x7a, 0xe8bf70u}, \
    {0x17, 0xe87108u}, {0xcd, 0xe8e6ecu}, {0xce, 0xe67ad8u}, {0xcf, 0xe90fbcu}, {0x55, 0xe6ec08u},

/* Icon table (lib/xpp-icons): the last stock icon and its one-record table. */
#define XPP_ICON_STOCK_LAST_ID 0xabd    /* 0xadc */
#define XPP_ICON_TABLE2 0x558430        /* 0x552408; record (20, 24, 1, icon_last_gvff 0x5581cc) */
#define XPP_ICON_IMAGE_SIZE 0x616       /* 0x637: SETUP_FUNC_SET_TBL resource 0, word 1 */
#define XPP_ICON_IMAGE_SIZE_QUICK 0x5fb /* 0x61b: QUICK_MENU_ITEM resource 0, word 4 */

/* film-sims-x100f: this target's generated film menu tables (generate.py --menu-target x100f-212). */
#define XPP_FILM_MENU_SOURCE "film_menu.x100f-212.generated.c"
/* film-sims' film allow-list, bit i = generate.py FILMS[i] = stored film 18 + i:
 * bit 0 ETERNA (18, key 20), bit 1 Classic Neg. (19, key 21), bit 2 Bleach Bypass (20, key 24),
 * bit 3 Nostalgic Neg. (21, key 25), bit 4 REALA ACE (22, key 26), bit 5 Neutral (23, key 27),
 * bit 6 LEICA X (24, key 28; Classic Chrome base). Epic 1 was all six, 0x3f; with LEICA X, 0x7f . camera test H was 0x3 (ETERNA + Classic Neg.;
 * a 0x3 build is byte-identical to camera test H's region), camera test G 0x2 (commit f423311). */
/* film-sims-x100f persist.c: the added films' codes (18..24) never reach the flash journals; the real
 * codes are kept in FUJIMOD/SETTINGS.JSN ("x100f_film_codes") and put back in bank 0 at boot. Entry
 * hooks on settings_record_save 0xcc5310 and custom_journal_save 0xcc78ac (the two record builders)
 * replace them by PROVIA in the canonical copy 0x11af494 for the stock call (X100F settings notes
 * settings.md 1.2, 2.2-2.4; persist.c). Bank 0 is the live image (0x1122e2c). */
#define XPP_FILM_SIMS_PERSIST 1
/* The I.Q. list column's text ids (record word 1 of each row; sec5 0xe9e9b8 / 0xe5d534 + 0x30 * key): COLOR 9 rows, HIGHLIGHT 7 rows.
 * Each id is its own message, shown by no other setting (SHADOW 0x5ea.., SHARPNESS 0x60c..). */
#define XPP_TEXT_COLOR_FIRST 0x5fa
#define XPP_TEXT_COLOR_COUNT 9
#define XPP_TEXT_HIGHLIGHT_FIRST 0x5dc
#define XPP_TEXT_HIGHLIGHT_COUNT 7
#define XPP_FILM_SIMS_CANONICAL 0x11af494u
#define XPP_FILM_SIMS_BANK0 0x1122e2cu
/* film-sims-x100f persist.c: the MakerNote FilmMode of the added films. exif_write_makernote 0xc21190
 * copies the halfword at src + 0xfc (the metadata block's +0x8bc, files notes 2.1); the hook sets it for the
 * capture's call only (not for the playback rewrite functions 0xc2b098..0xc2b800, whose calls pass a stored photo's
 * model; callers: 0xc2165c, 0xc2b098, 0xc2b6a8 and the unit-7 copy at 0x28b5720). */
#define XPP_FILM_SIMS_EXIF 1
#define XPP_FILM_SIMS_REC_ICON 1      /* film-sims-x100f/rec_icon.c: the added films' REC film indicator (rec_film_status_draw) */
#define XPP_FILM_SIMS_EXIF_FILM_MODE 0xfc
#define XPP_FILM_SIMS_EXIF_PLAYBACK_FROM 0xc2b098u
#define XPP_FILM_SIMS_EXIF_PLAYBACK_TO 0xc2b800u
#ifndef XPP_FILM_SIMS_ALLOW
#define XPP_FILM_SIMS_ALLOW 0x7fu
#endif
/* CARD FILMS (card-films, film-sims-x100f cards.c): up to XPP_FILM_CARDS user films from the card's FUJIMOD/FILMS/NNN*.JSN
 * (bundled into FUJIMOD/RECIPES.JSN by make-recipes-bundle.command; read by lib/settings like the recipes). Card film k
 * is stored film value 25 + k, menu key 29 + k (conversion row {25 + k, 22 + k, 25 + k, 0x40 + k}: c3 0x40 + k is this
 * body's own recipe code, no Fujifilm remote code), after LEICA X in every list; rows of slots no film loaded are left
 * out of the lists (hide-films). Like 18..24 the codes never reach NAND (persist.c LAST), and SETTINGS.JSN keeps them by
 * file name ("x100f_card_films"). 0 builds the tables of camera test P exactly. Needs every allow bit (keys 22..28 exist). */
#ifndef XPP_FILM_CARDS
#if ((XPP_FILM_SIMS_ALLOW) & 0x7fu) == 0x7fu
#define XPP_FILM_CARDS 6
#else
#define XPP_FILM_CARDS 0                /* the reproduction builds of camera tests G/H (0x2, 0x3) */
#endif
#endif
#define XPP_FILM_CARD_FIRST_STORED 25
#define XPP_FILM_CARD_FIRST_KEY 29
#define XPP_FILM_CARD_FIRST_REMOTE 0x40
#if XPP_FILM_CARDS > 0 && ((XPP_FILM_SIMS_ALLOW) & 0x7fu) != 0x7fu
#error "card films need every added film (XPP_FILM_SIMS_ALLOW 0x7f): their keys follow key 28"
#endif
/* lib/still-passes/xpp/queries.c names these films to the passes. LEICA X (film-sims stored 24, allow bit 6)
 * develops COLOR CHROME EFFECT and FX BLUE STRONG on every main still, whatever the menu says (the film carries that
 * look; color-chrome/look.h). */
#if ((XPP_FILM_SIMS_ALLOW) >> 6) & 1
#define XPP_FILM_LEICA_X_STORED 24
#endif
/* REALA ACE (film-sims stored 22, allow bit 4) develops with the X100VI's own REALA ACE table set
 * (law.json bank REALA ACE, active even at OFF / OFF), as the X100VI does. The still pass takes the main film
 * of each shot. Its calibration (lib/films/xt20/calibrated_films.json) assumes it. */
#if ((XPP_FILM_SIMS_ALLOW) >> 4) & 1
#define XPP_FILM_REALA_ACE_STORED 22
#endif

/* lib/films/xt20: the profile byte stock's film builders test for their alternative branch
 * (`ldrb [profile, #0x140]; cmp #1`) in film_highlight_family_get, film_luma_band_build,
 * film_matrix_row_read, film_curve_select and film_chroma_row_select; X-T20 +0x144. */
#define XPP_FILM_PROFILE_SPECIAL 0x140
/* lib/films/xt20: a film's own HIGHLIGHT TONE steps (LEICA X carries Highlight -1) through a hook on
 * highlight_shadow_curve_build 0x14db914 that rescales its merge-path output (processing.c); it calls
 * tone_shape_mode_get 0xce95c0, tone_shape_class_get 0xce9778, film_highlight_family_get and
 * highlight_shadow_curve_merge with the build's own profile (all pure). */
#define XPP_FILM_TONE_SHAPE 1

/* tone-channel-probe: the film byte in settings bank 0. Setting 0x1d6's accessor case
 * (0xbe5450, the switch in 0xbe2500) reads bank + 0x1728 * n + 0x122 on its mode-7 path
 * (0xbe54a0 `ldrb r0, [r3, #0x122]`); the X-T20's 0x1d4 case reads +0x124 there (0xbe7b38). */
#define XPP_TONE_PROBE_BANK_FILM 0x122

/* date-folders/xpp: newest_directory_name (the mounted newest folder's 8.3 name, X-T20
 * 0x341c598) has no code reference on either body and is not located on the X100F, so the
 * carry-on of today's mounted folder is left out (x100f-capture-mods, Epic 1). */
#define XPP_DATE_FOLDERS_NO_RESUME 1
/* date-folders/xpp: dcf_still_name_cached 0x954d68 (static, files notes) overwrites the built name's
 * folder and file digits with the catalog task's cached pair when 0x95143c is false (the catalog job
 * queue head 0x9acb38 != tail 0x9acb3c) and the frame number setting (byte 0x11af4e2, read by
 * 0xcc6fe0) is 1 = CONTINUOUS. The mod postpones a folder switch while that holds. */
#define XPP_DATE_FOLDERS_CATALOG_QUEUE_HEAD 0x9acb38
#define XPP_DATE_FOLDERS_CATALOG_QUEUE_TAIL 0x9acb3c
#define XPP_DATE_FOLDERS_FRAME_MODE 0x11af4e2

/* lib/stock-display/xpp/framing: the rear info-off view is ambiguous on the X100F (family 0x100 has five
 * info-off views where the X-T20 has three; X-T20 osdoff_view pairs best with 0x2596ee8, and
 * the located 0x2596da0 pairs better with another X-T20 view; MOD-SYMBOLS round 7 item 6),
 * so no hook goes there (x100f-capture-mods, Epic 1). The EVF info-off views, the info view
 * and the menu view stay hooked. */
#define XPP_FRAMING_NO_OSDOFF_VIEW 1

/* aspect-ratio keeps ASPECT RATIO and SURROUND VIEW in lib/shape-state, as the X70 does, so one
 * copy of lib/shape-state (one "screen" section) serves it and framing-guideline on
 * one card (x100f-framing). Its Fn/Q choosers stay XPP_MENU_ENTRYs, also rows of the I.Q. list
 * (menu-order's SHAPE & ASPECT slot). The X-T20 port keeps its own state (chooser.c, settings.c). */
#define XPP_SHAPE_ASPECT_ENTRIES 1

/* XPP_SETTINGS_BUNDLE (x100f-212.json): a third document, FUJIMOD\RECIPES.JSN (the recipes bundle, recipes/xpp), read and
 * written by the same timer, idle gate and lib/cardio calls as SETTINGS.JSN; one whole-text owner. */

/* XPP_SETTINGS_BUNDLE_HEAP (x100f-212.json): RECIPES.JSN's 64 KB text and 64 KB write buffer are stock heap blocks (malloc 0xdcf7cc,
 * taken and given back on the `ui` task at the timer's request, never during a shot), held from the read
 * until the card leaves (the text, moved into a block of its own size once loaded or saved) and while a
 * save writes (the buffer). A refusal makes the read or save wait and ask again (x100f-diet2). */

/* recipes/xpp: answer which recipe is in use (lib/recipe-in-use), for RECIPE IN EXIF, whose UserComment
 * lib/picture-metadata/xpp/user-comment fills at exif_ifd_write 0xc20f94's entry. */
#define XPP_RECIPE_EXIF 1

/* recipes/xpp: the full RECIPES body (catalog.c, fields.c, menu.c) instead of recipes-lite.
 * Setting codes from the I.Q. menu table headers (word 0 >> 16) and stock's apply/get cases
 * (setp_apply_row 0x14be8ec, setp_effective_get 0x14c47b0); X-T20 value in the comment. */
#define XPP_RECIPES_FULL 1
#define FM_RECIPE_FILE_BYTES 4095
#define XPP_SETP_WB 0x1ae           /* 0x1ac: recmenu_wb_table 0xe90400; stores the row's c2 at input_settings+0x3e */
#define XPP_SETP_KELVIN 0x1af       /* the WB K row's child 0xe9bdd4 (header 0x01af0351), 31 rows, c3 = K */
#define XPP_SETP_WB_RED 0x1f2       /* the current WB mode's R shift (apply 0x14bfef0 -> 0xc19e7c(shift, WB byte)) */
#define XPP_SETP_WB_BLUE 0x1ff      /* ... B shift (0x14bff54); B = R + 13 as on the X-T20 (0x1f1 / 0x1fe) */
#define XPP_SETP_COLOR 0x1ed        /* recmenu_stillcolor_table 0xe9a248 */
#define XPP_SETP_SHARPNESS 0x1ee    /* recmenu_sharpness_table 0xe8e450 */
#define XPP_SETP_GRAIN 0x2a         /* recmenu_grain_table 0xe7e734 */
/* AUTO ISO preset 3 (PSAM): UI_SETP_ISOAUTO3_SET_BASE_PSAM / _MAX_PSAM / _LOWSPD_SHUT_PSAM, named by
 * the firmware's setting-name switch (12-byte case blocks from 0xb63f08, key order); stock's default
 * apply and get cases; conversion rows 0xe53ee0 (base 12800..200), 0xe52510 (max 12800..400),
 * 0xe50df0 (slowest shutter, c3 = 100000 / denominator: 1/500 .. 1/4). */
#define XPP_SETP_ISO 0x224          /* UI_SETP_ISO (0x220): keys 32..34 = AUTO1..3; 0x225/0x226 the dial-A ISO choice ids */
#define XPP_SETP_AUTO3_BASE 0x23e
#define XPP_SETP_AUTO3_MAX 0x24b
#define XPP_SETP_AUTO3_SHUTTER 0x258

/* lib/cardio: NO folder listing on this body (CONTRACTS.md violation 8). Stock's find-first/find-next
 * requests share ONE public directory cursor (*0x9c190c, no lock; 0x969ddc clears it on every
 * find-first, even for a missing folder) with the card task's image-index scan (0x150254c.. via
 * card_find_first/next 0x14f6158/0x14f61a8), so any mod listing could hand that scan foreign or
 * missing entries. No mod on an X100F card lists (recipes reads the RECIPES.JSN bundle):
 * FM_Cardio_list() answers -1 and the listing code is not built. The stepped listing below stays
 * documented for a later lane that gates it on the card task's scan being idle. */
#define XPP_CARDIO_NO_LIST 1
/* lib/cardio: the media library's folder scan requests. The X100F renumbers the storage module's
 * requests 3 below the X-T20's: find-first (60-byte payload, builder 0x9634e8) is 0x136d, find-next
 * (8 bytes, builder 0x9649e0) 0x136e; X-T20 0x1370/0x1371 are a different request here (0x964a40
 * posts 0x1370 with an 8-byte payload). Payload layouts and the queue byte 0x9c18b8 match; the media
 * task's dispatch table 0x9882a8 maps 0x136d/0x136e to handlers 0x9660b4/0x966260, word-identical to the
 * X-T20's 0x1370/0x1371 handlers 0x966088/0x966234 but for the storage context address. */
/* #define XPP_CARDIO_FIND_FIRST 0x136d   (not built: XPP_CARDIO_NO_LIST) */
/* #define XPP_CARDIO_FIND_NEXT 0x136e */
/* ... issued the way stock's only find client (the card task's wrapper 0x14f6158/0x14f61a8) does:
 * every request from task context, the media-task callback only records the status (lib/cardio). */
/* #define XPP_CARDIO_LIST_STEPPED 1      (not built: XPP_CARDIO_NO_LIST) */
/* lib/cardio/xpp: FM_Cardio_delete through stock storage_request_delete_path 0xcc9260 (the
 * stub DPOF uses to remove AUTPRINT.MRK; export 36 -> builder 0x964560, request 0x1371). */
#define XPP_CARDIO_DELETE 1
/* lib/cardio: the X70's job watchdog (40 s without a callback fails the job with -20 and frees the
 * queue; abandoned and late callbacks keep their bank, as on the X70), on the stock clock
 * dispatch_elapsed_milliseconds 0xccb650 (exact, X-T20 0xce3208). */
#define XPP_CARDIO_WATCHDOG 1
/* lib/cardio: a per-request timeout under the 40 s job watchdog (CONTRACTS.md violation 1).
 * storage_send_request_packet 0x968534 drops 0xccb12c's status (pget_mpf 0x4f570 / psnd_dtq 0x4fa64
 * wait 0, -50 lost), so a request posted while stock fills a 48-entry pool never calls back. A
 * request with no callback for 5 s while the media task is idle (0x9c18c4 == 0, nothing held back
 * at 0x9c0648) is taken as lost: a read's open or transfer is restarted once on a new bank (same
 * file, same buffer); a read's close only loses the close (the data is in); anything else fails
 * the job TIMED_OUT. A lost request's completion token (the handle, 0x966c50) stays with stock:
 * the stock-busy gate ignores those words, and at 4 such tokens no new job starts, so the mods
 * never take more of stock's 16. */
#define XPP_CARDIO_REQUEST_TIMEOUT_MS 5000u
/* lib/lifetime: stock's software-timer dispatcher 0xcbc074 runs every timer callback on its own stack:
 * `ldr r3, =0x01119000; mov sp, r3; stmfd sp!, {r0}`, so each callback starts with sp = 0x1118ffc, 4 mod 8,
 * against the AAPCS's 8. GCC -O2 places locals on that assumption and zero-fills them with NEON stores
 * that carry an alignment qualifier (`vst1.8 {d16-d17}, [rN :64]`: x70_json_parse's verify, x70_json_resolve's
 * resolve, a section decode, x70_settings_tick). On the camera such a store takes an Alignment fault whatever
 * SCTLR.A says, and the `timer` thread stops: key scan, dials and the card lamp die while live view runs
 * (camera test K, 2026-11-10: frozen at the RECIPES.JSN / SETTINGS.JSN boot load; unicorn ignores the qualifier).
 * lib/lifetime moves the literal (software_timer_dispatch_stack_top 0xcbc210) 4 bytes down, so callbacks
 * start 8-aligned at 0x1118ff8; the word at 0x1118ffc goes unused. Stock's own callbacks are unaffected
 * (AAPCS code is correct on an 8-aligned stack), and hooks reached from them get an aligned stack too. */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x01119000u
#define XPP_CARDIO_MAX_LEAKS 4
/* lib/cardio: mod memory is cached here and the 0x40000000 alias is read-only, so read destinations
 * and write sources are cleaned+invalidated by line around each transfer (fm_cardio.h "Buffers"). */
#define XPP_CARDIO_DMA_SAFE 1
/* lib/cardio: start a job only while stock does no card I/O (cardio/xpp/stock_gate.c; static, X100F 2.12
 * storage module = unit 3 at 0x950400, recipes-bundle lane 2026-11-09):
 * - 0x9c058c: 16 completion-token words, set by 0x966c50 (only caller: the open core 0x9639b8, before
 *   the packet is sent), cleared by 0x966d7c (failed open 0x966f38; close handler 0x958f78 via
 *   0x966f70; 0x967048 / 0x9670ec): the X70's completion_token_slots;
 * - 0x9c18c4: the media task is in a request (loop 0x9685dc: set at 0x968630, cleared at 0x96869c
 *   after the handler and its callback); 0x9c18c8: the tick its last request finished (0x968694).
 *   Stock's own idle test (0xc7a294 in 0xc79f28, getters 0xcc9e7c / 0xcc9eb0, exports 72/71):
 *   not busy and dispatch_elapsed_milliseconds(last) >= 2000;
 * - 0x9c0648: requests the mediamsg task (entry 0x968164, context 0x9c05e8) holds back;
 * - StorageContext +0x18c: format pending (set 0x80 after request 0x1378; cleared by 0x965e10). */
#define XPP_CARDIO_STOCK_GATE 1
#define XPP_CARDIO_STOCK_TOKENS 0x9c058cu
#define XPP_CARDIO_MEDIA_BUSY 0x9c18c4u
#define XPP_CARDIO_MEDIA_LAST 0x9c18c8u
#define XPP_CARDIO_MEDIA_HELD 0x9c0648u
#define XPP_CARDIO_MEDIA_QUIET_MS 2000
/* lib/cardio: the safe-I/O recipe's stock windows (X100F storage notes section 7, item 7;
 * static): no job while a shot is being taken or saved, nor for 2 s after its last sign, and none
 * while the card task's boot image-index scan runs.
 * - ui_capture_state 0x11a9466 (byte, ui_info + 0xbace): nonzero while a capture is in progress (the
 *   lib/settings idle gate's byte);
 * - 0x1058940 / 0x1058942: stock's DCF folder / file counters (u16 each), advanced by the open stub
 *   0xcc901c after the save's write-class open (0xcc70ac / 0xcc7000): a change means a photo was saved;
 * - 0x1c154b0: the card task's phase byte (set by its state actions 0x14f7258..0x14f8354); its storage
 *   wrappers run in phases 8..11 (0x14f5900: `sub r3, #8; cmp r3, #3; bhi`). A phase that does not
 *   change for 30 s is taken as resting (its resting value was not observed). */
#define XPP_CARDIO_SHOT_QUIET_MS 2000u
#define XPP_CARDIO_CAPTURE_STATE 0x11a9466u
/* ui m70 (REC) state, u16: ui_current_operation_status 0x1b56060 + 2 * 70; 4 idle, 9 S1, 13 S2 chain (capture.md 0.2 R7;
 * probed on stock). XPP_CARDIO_BANK1_FLAG: 1 from S2+7 ms (dram_bank1_powerup_map 0xc68a88) to the last pending still's save (dram_bank1_unmap_powerdown
 * 0xc689d4; S2+306 ms on stock, seconds through lib/still-passes/xpp's passes in the epic2k emulator). */
#define XPP_CARDIO_UI_STATE 0x1b560ecu
/* lib/cardio + lib/settings: no card job or document work while REC (re)initializes (m70 still 0 in REC) nor for
 * 2 s after m70 runs, and none for 8 s after coming back to REC from SET-UP or PLAY; 30 s of m70 0 counts as ready
 * (FM_Cardio_recSettling; themefast 2026-11-12: the freeze on leaving SET-UP after a MENU THEME change). */
#define XPP_CARDIO_REC_INIT_GATE 1
#define XPP_CARDIO_REC_INIT_QUIET_MS 2000u
#define XPP_CARDIO_REC_RETURN_QUIET_MS 8000u
#define XPP_CARDIO_REC_INIT_LIMIT_MS 30000u
#define XPP_CARDIO_BANK1_FLAG 0xfb4104u
/* ui_capture_state is stock's "bRecSetStatus" (ui_set_capture_state 0xbfdb44; names 0xb6b6b0): 0 NONE, 1 S1,
 * 2 S2, 3 AREA_AF, 4 AREA_MF, 5 CONT, 6 ISO, 7 WB, 8 FLASH, 9 ZOOM, 10..13 zoom variants, 14 SELF_TIMER, 15 AE,
 * 16 AF. It is the REC idle machine's state, not "a capture is running": value 1 is written with machine 70's
 * state 9 "S1 held" (S1_ACCEPT, 0x13ed1e8) and only an S1OFF reply clears it. It stays 1 after a menu exit or an
 * OK press with S1 long released (emulator, stock without ffboot), which kept every settings save waiting for
 * the next photo. lib/cardio counts the value 1 only while the S1 switch is down: stock gpio_input_get 0xc4a424
 * (id = bank << 16 | pin; reg 5 bit; 0xc49dd8 is only the id range check: bank < 16, pin <= 15) on S1 = GPIO 0.0
 * (row 1, key 7; active low: the level is 1 when released). The switch down also counts as a shot by itself
 * (cardio/xpp/shot.c; x100f-cardio-s1): stock sets the byte and m70 9 only some ms after the press. */
#define XPP_CARDIO_S1_PIN 0u
#define XPP_CARDIO_DCF_COUNTERS 0x1058940u
#define XPP_CARDIO_SCAN_PHASE 0x1c154b0u
#define XPP_CARDIO_SCAN_STEADY_MS 30000u
/* lib/cardio: no request issued or released while stock has a file open other than for reading (cardio/xpp/stock_gate.c;
 * x100f-cardio-s1 2026-11-12, after the raw-crop lane: on a slow card a held close went out while the photo was still
 * being written, m70 and the bank-1 flag already clear). The storage module's handle -> slot mappings (16 x {u32 slot,
 * u32 handle} at 0x9c050c; inserted by 0x966758 at the open, handle = the open's completion token, slot 1-based from
 * 0x966680; removed, both words 0, by 0x9667d0 at the close). The FAT layer's open-file slots (rt-8f0, static; storage
 * notes section 4): slot n (n - 1 <= *XPP_FS_SLOT_LAST) keeps its 0xbc-byte descriptor at *XPP_FS_SLOTS + (n - 1) * 0xe00
 * (word 0 -1 = unused; fs_load_slot_descriptor 0x96d844 / fs_store_slot_descriptor 0x96d8c4), +0x84 the open mode
 * ('r' 'w' 'a'). */
#define XPP_CARDIO_STILL_OPEN 1
#define XPP_FS_HANDLE_MAP 0x9c050cu
#define XPP_FS_SLOTS 0x9c18d4u
#define XPP_FS_SLOT_LAST 0x9c1900u
/* lib/cardio: open files WITHOUT blocking the calling thread (cardio/xpp/issue.c; static, X100F 2.12,
 * cardhang lane 2026-11-09). Stock's open stub storage_open_file_async 0xcc901c is a BLOCKING call:
 * it loads the drive's export into r3 (`ldr r3,[r3,#0x74]; blx r3`), export 0x9640e4 passes r3 on to
 * the open builder 0x9637f4 as its 4th argument, and the builder takes a nonzero 4th argument as
 * "wait": mutex 0x9c18c1 (0x963740, infinite), post, then wait on 0x9c18b9 (0x9637b4, infinite)
 * until the media task has opened the file (stock stores the stub's return as the handle: 0x14f5f68,
 * 0x1535db4, 0x28b4f44). lib/settings runs on a software timer, i.e. on stock's single `timer` thread,
 * which also clocks the card task (0x14f4d64 / 0x14f50f8 post 0x1430 / 0x1433 to mailbox 0x31), the
 * card lamp blink and the SD init timeout (0xc5ca20). The mod's open therefore stalled every stock
 * software timer until the media layer answered, and deadlocked when that answer itself needed one.
 * open_async calls the same export with the 4th argument 0: the builder allocates the handle
 * (0x966c50), posts request 0x137f and returns; handler 0x958da4 calls back (status, handle =
 * payload+0x34) on the media task, which is where lib/cardio already takes the handle from.
 * Drive lookup exactly as the stub: letter index table 0x111b0d8 (-1 = no drive), export tables
 * 0x111a26c[index], open export at +0x74. Every other stock call lib/cardio makes is already async:
 * read export 0x964198 / write 0x9641f8 / close 0x964258 / seek 0x964384 pass 0 as the builders'
 * wait argument ([fp+4]); delete 0x964560 and find (storage_send_request_packet) never wait. */
#define XPP_CARDIO_ASYNC_OPEN 1
/* lib/cardio: every chained request (read after open, close after read, write after open, ...) is
 * issued from task context, never from a media-task callback. The callbacks only record (status,
 * value); FM_Cardio_busy / FM_Cardio_ready run the recorded bodies on the caller's task.
 * Stock never sends to the media queue from the media task: its card task's read callback 0x14f59c4
 * only posts message 0x142b to the card task (mailbox 0x31, 0xccb12c), which issues the next
 * request from its own task. A send (0xccb12c) takes a block from the destination's fixed pool
 * (0x4f570 in task context; -50 handled), so a media-task send to its own queue while stock has the
 * pool full (photo save, boot scan) waits on itself or loses the request with the file still open. */
#define XPP_CARDIO_TASK_ISSUE 1
/* lib/cardio/xpp + its exec-gate: a checked write's open is re-checked at its EXECUTION (execution.c
 * FM_CardioXpp_openExecuting; static, 2026-11-12, VM corpus). The open export queues the request (0x137f, payload
 * 0x50: callback, path[0x30], +0x34 handle, +0x38 mode byte, +0x3c token, ...); mediamsg (0x968164) forwards it
 * with its own callback storage_mediamsg_open_done 0x967c30 in the payload, the caller's kept in 0x9c065c until the
 * open returns, and rewrites the header's destination byte (+3) to the media queue id (byte 0x9c18c0, 0x967d48).
 * The media task (0x9685dc) receives through 0x968584 -> dispatch_receive_message 0xccb37c, whose
 * `bl app_copy_bytes` at +0x94 (0xccb410, word 0xeb000bea) copies the payload out of the pool block, and calls the
 * open handler 0x958da4 on that copy next. A mode byte outside 0..3 skips the handler's write-class folder step
 * (modes 1..3) and fails in 0x966e00's switch (0x13, status 8 from 0x9650f8, no diagnostic report) before fs_open,
 * releasing the slot, mapping and token. */
#define XPP_CARDIO_EXEC_GATE 1
#define XPP_CARDIO_EXEC_COPY_AT 0x94u
#define XPP_CARDIO_OPEN_REQUEST 0x137fu
#define XPP_CARDIO_OPEN_MODE 0x38u
#define XPP_CARDIO_MEDIA_QUEUE 0x9c18c0u
#define XPP_CARDIO_MEDIAMSG_OPEN_DONE 0x967c30u
#define XPP_CARDIO_MEDIAMSG_CALLBACK 0x9c065cu
#define XPP_CARDIO_DRIVE_INDEX 0x111b0d8u
#define XPP_CARDIO_DRIVE_EXPORTS 0x111a26cu
#define XPP_CARDIO_OPEN_EXPORT 0x74
/* lib/settings: after its 4 quick rereads (about 9 s), a SETTINGS.JSN / RECIPES.JSN read that failed with
 * anything but "missing" (6, which loads as "{}") used to be final until a card change: the document stayed
 * invalid and every later save failed with -22 (format_document), so nothing was ever written. Here a
 * failed read is retried every 64 ticks (about 19 s at 300 ms) and saves wait for it. */
#define XPP_SETTINGS_REREAD_SLOW 64
/* XPP_SETTINGS_SLICE (x100f-212.json): bounded document work per settings tick (the document's one parse, at most 32
 * sections decoded from that parse within XPP_SETTINGS_SLICE_BYTES, one step of RECIPES.JSN's decode), the rest
 * XPP_SETTINGS_SLICE_MS later from a one-shot timer started only while units are left (settings.c; recipes/xpp
 * catalog.c). The apply runs in stock's software-timer dispatcher (CONTRACTS.md violation 7): a 10-15 ms tick there
 * (prio 3, core 1) starved calc1 and lost saclac's exposure handshake (ERR_SYSTEM_HALT 0x901b); a unit is well under
 * 1 ms. */
/* lib/settings x70_json.h: jsmn tokens with parent links (4 more bytes each); a 7.7 KB SETTINGS.JSN
 * parsed in 238 k instructions without them, most of it scanning back for the enclosing container. */
#define XPP_JSON_PARENT_LINKS 1
/* lib/menu/xpp-assignments: the Fn buttons' and Q slots' mod-row assignments (lib/menu/xpp keeps them as RAM
 * bits) are the "xpp_assignments" section of FUJIMOD/SETTINGS.JSN, by entry title. */
#define XPP_MENU_ASSIGN_PERSIST 1

/* raw-crop-file/xpp: the FAT layer's open-file slots (XPP_FS_SLOTS / XPP_FS_SLOT_LAST) and the handle -> slot
 * mappings (XPP_FS_HANDLE_MAP), defined with lib/cardio's XPP_CARDIO_STILL_OPEN above. A slot's descriptor: +0x20
 * the directory cursor (+0x24 device, +0x44 the 32-byte FAT entry: name[11], attribute +0x4f, byte 0x0C at +0x50), +0x84 the open mode ('r' 'w' 'a').
 * The close handler 0x966f70 commits that entry through 0x969018 (set size/time) when the close carries a size or a
 * timestamp, else through 0x968e40, which zeroes byte 0x0C first; both call fs_commit_directory_entry 0x96dd30 once.
 * XPP_FS_VOLUMES: fs_controller_state.volumes, 0xa4 bytes a device (scan_count +0x40, sector_bytes +0x1c,
 * sectors_per_cluster +0x48, volume_kind +0x4b: 3 = exFAT). Device = StorageContext +0x114 (lib/cardio's card). */
#define XPP_FS_VOLUMES 0x9c18d0u
/* raw-crop-file/xpp: the stock digital teleconverter window (FOCAL LENGTH 50mm / 70mm) of the shot being named. The
 * still context (still_save_name_build's r0; 0x15c0ce0 / 0x15c3cb4, the X70's record_prepare_capture_plane_dimensions,
 * fill it) keeps the zoom code at +0x8da (u16; 0xce20b4, the X70's conversion_select_pair_limit: 0 OFF, 0xe0 x1.4,
 * 0x178 x2.0) and takes cfgdata byte 0x254 (8) x code off the 6000-pixel width, height 2/3: 4208 x 2805 at 50mm
 * (emulator, FOCAL LENGTH 50mm: +0x3ac/+0x3b0 = 0x1070 / 0xaf5, +0x8da = 0xe0), 2992 at 70mm. The RAF's name is at
 * context + 0x2c2c + 2 * 0x14c + 0x8c, the buffer the hooked append writes into. */
#define XPP_RAW_CROP_NAME_IN_CONTEXT 0x2f50u
#define XPP_RAW_CROP_ZOOM_CODE 0x8dau
#define XPP_RAW_CROP_ZOOM_UNIT 8u
#define XPP_RAW_CROP_ZOOM_CODE_1 0xe0u
#define XPP_RAW_CROP_ZOOM_CODE_2 0x178u

/* Entry words of hooked functions whose prologue differs from the X-T20's. */
#define XPP_ENTRY_BANK_SNAPSHOT 0xe92d4818          /* push {r3, r4, fp, lr}; X-T20 push {fp, lr} */
#define XPP_ENTRY_UI_DISPLAY_OFF_POLICY 0xe92d4818  /* push {r3, r4, fp, lr}; X-T20 push {r4, r5, fp, lr} */
#define XPP_ENTRY_OSDOFF_VIEW_EVF 0xe92d4800        /* push {fp, lr}; X-T20 push {r3, r4, fp, lr} */

#define XPP_FUNC_STOCK_ROWS 33
#define XPP_FUNC_STOCK_ROW_LIST \
    {0xa, 0}, {0xb, 0}, {0xc, 0}, {0x8, 0}, {0x31, 0}, {0x9, 0}, \
    {0x27, 0}, {0x1a, 0}, {0x17, 0}, {0x2b, 0}, {0x15, 0}, {0x1b, 0}, \
    {0x19, 0}, {0xd, 0}, {0x2f, 0}, {0x0, 0}, {0x2a, 0}, {0x7, 0}, \
    {0x22, 0}, {0x2c, 0}, {0x2d, 0}, {0x2e, 0}, {0x36, 0}, {0x4, 0}, \
    {0x30, 0}, {0x1e, 0}, {0xf, 0}, {0x10, 0}, {0x11, 0}, {0x13, 0}, \
    {0x3a, 0}, {0x38, 0}, {0x3b, 0} \
    /* end */
#define XPP_QUICK_STOCK_ROWS 28
#define XPP_QUICK_STOCK_ROW_LIST \
    {0x5, 0}, {0x6, 0}, {0x7, 0}, {0x1f, 0}, {0x2, 0}, {0x3, 0}, \
    {0x8, 0}, {0x9, 0}, {0xa, 0}, {0xb, 0}, {0x4, 0}, {0x0, 0}, \
    {0xd, 0}, {0x10, 0}, {0x13, 0}, {0xc, 0}, {0x1a, 0}, {0x1d, 0}, \
    {0x1c, 0}, {0x1e, 0}, {0xe, 0}, {0x14, 0}, {0xf, 0}, {0x16, 0}, \
    {0x17, 0}, {0x18, 0}, {0x19, 0}, {0x22, 0} \
    /* end */
#define XPP_SELECTABLE_STOCK_ROWS 28
#define XPP_SELECTABLE_STOCK_ROW_LIST \
    {0x5e, (unsigned int)quick_custom_set_call_table}, {0x19, (unsigned int)quickmenu_drange_table}, {0x1f, (unsigned int)quickmenu_wb_table}, {0x20, (unsigned int)quickmenu_nr_table}, {0x3d, (unsigned int)quickmenu_pixel_table}, {0x3f, (unsigned int)quickmenu_quality_table}, \
    {0x18, (unsigned int)quickmenu_fsim_table}, {0xc8, (unsigned int)quickmenu_grain_table}, {0x1d, (unsigned int)quickmenu_highlight_table}, {0x1e, (unsigned int)quickmenu_shadow_table}, {0x3, (unsigned int)quickmenu_stillcolor_table}, {0x1c, (unsigned int)quickmenu_sharpness_table}, \
    {0x2d, (unsigned int)quickmenu_selftimer_table}, {0x13, (unsigned int)quickmenu_facedetect_table}, {0x16, (unsigned int)quickmenu_photometry_table}, {0x28, (unsigned int)quickmenu_af_table}, {0x65, 0xe8488cu}, {0x63, 0xe9246cu}, \
    {0x149, (unsigned int)quick_flash_mode_table}, {0x14a, (unsigned int)quickmenu_flash_compensation_table}, {0x5, (unsigned int)quickmenu_moviepixel_table}, {0x88, (unsigned int)quickmenu_mic_level_table}, {0x8a, (unsigned int)quickmenu_manner_table}, {0x7c, (unsigned int)quickmenu_mf_assist_table}, \
    {0xe1, (unsigned int)quick_brightness_table}, {0xe2, (unsigned int)quickmenu_chroma_table}, {0x8b, (unsigned int)quickmenu_electric_shutter_table}, {0x64, (unsigned int)quickmenu_none_table} \
    /* end */
#define XPP_SETUP_SAVE_STOCK_ROWS 4
#define XPP_SETUP_SAVE_STOCK_ROW_LIST \
    {0xd8, (unsigned int)setup_frame_no_mem_table}, {0xd9, (unsigned int)setup_son_red_eye_save_table}, {0xda, (unsigned int)setup_save_filename_chg_table}, {0xdb, (unsigned int)setup_copyright_table} \
    /* end */
#define XPP_IMAGE_STOCK_ROWS 17
#define XPP_IMAGE_STOCK_ROW_LIST \
    {0x3d, (unsigned int)recmenu_pixel_table}, {0x3f, (unsigned int)recmenu_quality_table}, {0xc7, (unsigned int)recmenu_rawcomp_table}, {0x18, (unsigned int)recmenu_fsim_table}, {0xc8, (unsigned int)recmenu_grain_table}, {0x19, (unsigned int)recmenu_drange_table}, \
    {0x1f, (unsigned int)recmenu_wb_table}, {0x1d, (unsigned int)recmenu_highlight_table}, {0x1e, (unsigned int)recmenu_shadow_table}, {0x3, (unsigned int)recmenu_stillcolor_table}, {0x1c, (unsigned int)recmenu_sharpness_table}, {0x20, (unsigned int)recmenu_nr_table}, \
    {0x5c, (unsigned int)setup_r_noise_dec_table}, {0x5b, (unsigned int)recmenu_color_space_table}, {0xc9, (unsigned int)recmenu_pixelmapping_table}, {0x5e, (unsigned int)custom_set_call_table}, {0x5f, (unsigned int)custom_set_save_table} \
    /* end */
#define XPP_SETUP_ROOT_STOCK_ROWS 7
#define XPP_SETUP_ROOT_STOCK_ROW_LIST \
    {0x9d, (unsigned int)setup_base_table}, {0x6e, (unsigned int)setup_sound_table}, {0x6f, (unsigned int)setup_show_table}, {0x56, (unsigned int)setup_button_table}, {0x70, (unsigned int)setup_power_table}, {0x43, (unsigned int)setup_save_table}, \
    {0xe, (unsigned int)setup_connect_setting_table} \
    /* end */
/* focus-peaking: return from the per-frame descriptor call; lv_display_prepare
 * symbol evidence in x100f-212.json records the original caller and descriptor. */
#define XPP_PEAKING_CALLER_RETURN 0x017ab3f0u
/* Preserve the existing banded peaking path and live input layout. */
#define XPP_PEAKING_FOCUS_MODE (input_settings[0x48u])
#define XPP_PEAKING_MF_ASSIST_OFFSET 0x4f5u
#define XPP_PEAKING_MF_PEAK_LEVEL_OFFSET 0x4f7u
/* lib/menu row icons: the list's row-label draws (the LABEL span below), not the invisible copy
 * over the tab rail (0x2355cb4, alpha 0). */
#define XPP_MENU_ROW_LABEL_CALLER_LO 0x2353bd0
#define XPP_MENU_ROW_LABEL_CALLER_HI 0x2354100
/* MENU THEME roles: X100F native object trace, 2026-11-10; theme_xpp.c documents shapes. */
#define XPP_MENU_THEME_POPUP_ART 0xff000050u
#define XPP_MENU_THEME_SPANS \
    {0x2353700, 0x2353900, TITLE},        /* title 0x2353730, page number 0x2353768..0x23538e4 */ \
    {0x23539dc, 0x23539dd, BACKGROUND},   /* the list's 640x480 artwork ff000092 */ \
    {0x2353ba4, 0x2353ba5, POPUP_PANEL},  /* a row popup's artwork ff000050 */ \
    {0x2353bd0, 0x2354100, LABEL},        /* row labels, rows 0..7 (normal and on the band) */ \
    {0x2354400, 0x2355700, VALUE},        /* row values (text and value icons) */ \
    {0x2355700, 0x2355a00, ARROW},        /* the band's right arrow ff0000a4 */ \
    {0x23bac80, 0x23bac81, BAND},         /* the list band, 534x42 */ \
    {0x23b8700, 0x23b8d00, BAND},         /* a popup's band, 364x42: one call site per popup row (0x23b8774 row 0, 0x23b8820 row 1 .. 0x23b8a70 row 5) */ \
    {0x23b38f0, 0x23b3901, FOOTER},       /* BACK icon and EXIT */ \
    {0x23b6a00, 0x23b7400, POPUP_TEXT},   /* a popup's title and choices */ \
    {0x23b9b00, 0x23ba280, POPUP_TEXT},   /* a popup's choice icons (IMAGE QUALITY) */ \
    {0x23ba280, 0x23ba380, ARROW},        /* a popup band's right arrow */
#define XPP_MENU_THEME_CALLERS_VERIFIED 1

/* lib/stock-display/xpp/corners: screen, width, height, drawn x and y, corner x and y, first and last
 * resource of the battery, film icon and digital focal length on the LCD STANDARD display (screen 0x23);
 * the measured X100F placements. */
#define XPP_STOCK_DISPLAY_CORNERS(X) \
    X(0x23, 30, 14, 587, 444, 680, 16, 0xff000000u, 0xff000fffu) \
    X(0x23, 36, 36, 682, 168, 682, 434, 0xff000000u, 0xff000fffu) \
    X(0x23, 36, 36, 178, 7, 644, 434, 0xff0001f2u, 0xff0001f7u)

#endif
