/* xh1-215 (X-H1 2.15) target header for X-Processor Pro mod builds, force-included into every
 * unit (decomp/mods/targets/xh1-215.json "header"). It sets the switches of the shared libraries
 * where the X-H1 differs from the X-T20 defaults those sources carry. Static evidence unless a
 * line says otherwise.
 */
#ifndef XPP_TARGET_XH1_215_H
#define XPP_TARGET_XH1_215_H

#include "../include/xpp_focal_facts.h"

#define XPP_MENU_REC_MENU_OPEN 1
#define XPP_MENU_RELABEL 1

/* MY MENU: lib/menu/xpp/my_menu.c with the X-H1 2.15 numbering, read from the X-H1 image's menu
 * table array 0x10d497c (UI_MENU_TBLID_* names; X-T2 4.41 values in brackets):
 *   RECMENU_MYMENU_TBL 0x10d36d4, id 72 [53], 16 slot rows keyed 0x141..0x150 [0x111..0x120];
 *   SETUP_MYMENU_SETTHING_TBL 0xf72680, id 456 [328], property 0x1e1 = UI_SETP_MYMENU_SET;
 *   its rows ADD ITEMS (id 596 [448]), RANK ITEMS (MOVE_TBL, id 597 [449]) and REMOVE ITEMS
 *   (DELETE_TBL, id 598 [450]); RANK and REMOVE use property 0x1e4 = UI_SETP_MYMENU;
 *   ADD ITEMS group tables ids 723..728 with 19/17/10/6/28/7 rows [18/16/9/6/9/7];
 *   SET UP's SHOW list SETUP_MYMENU_SETTHING_SETUP_SHOW_TBL id 891 [681] (20 rows).
 * facts.json menu_setting_names: UI_SETP_MYMENU_REGISTER 482, UI_SETP_MYMENU 484,
 * UI_SETP_MYMENU_SELECT1..16 485..500.
 * ITEM_NONE: setp_effective_get maps a stored selector byte through conv_lookup_impl, the index of
 * the row of setp_conv_tables[property] whose first word is the byte. The stock default block
 * 0x10c7219 is 00 + sixteen 0x51, the last of the 116 rows of the SELECT table 0xf1d9c0
 * (setp_conv_tables 0x10d15b8 + 4 * 485; SELECT2.. share it): row 0x73. The same reading gives
 * the X-T20's observed 0x52 (0x49 at 0xf852c6, last of 83 rows) and the X-T2's 0x56 (0x47 at
 * 0xf980d2, last of 87 rows). */
#define XPP_MY_MENU_KEY 72u
#define XPP_MY_MENU_SELECT_FIRST 485u
#define XPP_MY_MENU_SLOT_FIRST 0x141u
#define XPP_MY_MENU_ITEM_NONE 0x73u
#define XPP_MY_MENU_CAPACITY 16u
#define XPP_MY_MENU_ADD_SETUP_SHOW_ID 891u
#define XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS 19u
#define XPP_MY_MENU_ADD_FOCUS_STOCK_ROWS 17u
#define XPP_MY_MENU_ADD_REC_STOCK_ROWS 10u
#define XPP_MY_MENU_ADD_FLASH_STOCK_ROWS 6u
#define XPP_MY_MENU_ADD_MOVIE_STOCK_ROWS 28u
#define XPP_MY_MENU_ADD_SETUP_STOCK_ROWS 7u
#define XPP_MY_MENU_RANK_KEY 597u
#define XPP_MY_MENU_REMOVE_KEY 598u
#define XPP_MY_MENU_POSITION_PROPERTY 482u
#define XPP_MY_MENU_EDIT_PROPERTY 484u
/* Engine bounds, as on the X-T20 (xt20-211.h). */
#define XPP_MY_MENU_ADD_MAX_ROWS 225u
#define XPP_MY_MENU_RAIL_MAX_ROWS 16u
#define XPP_MY_MENU_PARENT_MAX_ROWS 64u
#define XPP_FOCAL_MENU_MAX_ROWS 225u
/* Stock REC menu UI modes, as xpp_menu_context.h uses on every XPP body; the X-H1's ui_mode values
 * (facts.json ui_modes). */
#define XPP_UI_MODE_REC 3u
#define XPP_UI_MODE_PLAY 4u
#define XPP_UI_MODE_SETUP_REC 5u
#define XPP_UI_MODE_SETUP_PLAY 6u

/* lib/lifetime: the stock software-timer dispatcher 0xd1fdf4 (the X-T2 4.41 0xcdf968's exact masked
 * twin) starts every timer callback at this literal minus 4 (mov r0, sp; ldr r3, [pc, #0x188] at 0xd1fe00,
 * the literal 0xd1ff90's only PC-relative load; mov sp, r3; stmdb sp!, {r0}), so callbacks run at sp 4 mod 8.
 * The quick fujimod audit saw lib/settings' timer callback entered at sp 0x12ddffc on core 1. */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x012de000u

/* Stock key events, by debug-key name: the X-H1 2.15 debug-key table 0x10dd8e4 (113 rows of 32 bytes, as the
 * FujiMod control-ids scanner reads it). FUNCTION is Fn1 (0x20) and AE-LOCK/AF-LOCK are 0x2023/0x2024, as on
 * the X-T2; DELETE is 0x203c (X-T2 0x203b). */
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
#define XPP_KEY_DELETE 0x203cu

/* X-T20 stock-menu engine (lib/menu/xpp FM_XT20_STOCK_MENU): the X-H1 2.15 counterparts of the
 * X-T20's xt20-211.h facts, read from the image 2026-12-20. */
/* XPP_FN_ASSIGN_TITLE_TYPE: the X-T20 Fn title objects (type 9 at (90,15)) sit in a run whose texts
 * start 0x645, 0x646, 0x647, 0x8b2, 0x8b3; the X-H1 run at 0x2a46478 is 0x668, 0x669, 0x66a, 0x8d4,
 * 0x8d5 with the same layout words. The renderer draws one of them per frame through
 * osd_line_object_draw (0x265affc); its literal pool holds page sprite object 0x2a45ee4 (0x26b94cc). */
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
/* Page sprites: X-H1 objects 0x2a44e7c/0x2a45ee4.. draw 0xff000023..0xff000033 at (530,15), 60x30,
 * word-for-word the X-T20's 0x26aa6a4 list. */
#define XPP_ASSIGN_PAGE_FIRST_ICON 0xff000023u
/* Digit/slash glyphs: the stock 14x30 glyph strip at (20+14n,20) starts at 0xff000001 on the X-T20
 * (0x26a3cfc) and at 0xff000002 on the X-H1 (0x2a3e384 + 0x54 * 3; X-H1 0xff000001 is a 100x60
 * image), so the X-T20 zero 0x01 and slash 0x17 are X-H1 0x02 and 0x18 (slash object 0x2a3ebb8 + 0x54). */
#define XPP_ASSIGN_ZERO_ICON 0xff000002u
#define XPP_ASSIGN_SLASH_ICON 0xff000018u
/* Footer: X-T20 footer draw 0x246c708 draws object 0x2721a5c (EXIT text 0x94e, type 9 at (520,450))
 * then BACK icon 0xff0000f7. Its X-H1 twin 0x279e690 draws 0x2b359b0 (text 0x970, the same layout) then
 * icon 0xff000100; its first bl 0x265affc is at 0x279e6b4. */
#define XPP_FOOTER_TEXT_CALLER 0x279e6b8u
#define XPP_FOOTER_TEXT_TYPE 9
#define XPP_FOOTER_EXIT_TEXT 0x970u
/* BACK (X-T20 0x467): the footer-hint lists align (0x94c->0x96e, 0x952->0x974). X-T20 0x271692c
 * (0x94c) is preceded by 0x467 and 0x27154d4 by 0x479; the X-H1 twins 0x2b273ac and 0x2b267dc are
 * preceded by 0x47a and 0x48b, with the same following objects. */
#define XPP_FOOTER_BACK_TEXT 0x47au
/* Fn overview: X-H1 scene code 0x27bb83c.. (twin of X-T20 0x247c630..) looks each button's assignment up
 * (bl 0x26b0af8), stores it at +4 of the objects from 0x2b4054c (+0, +0x54, +0xa8) and draws them with
 * bl 0x265affc. The 24 type-0x15 message objects sit at (554, 68 + 48 * button), three per button with
 * no fallback object between groups (the X-T20 0x272fcc4 has four). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 3u
/* FRAMING GUIDELINE value icons: setup_osd_frame_resources 0xf31568 records give 0xff000848..0xff00084a
 * with captions 0x87e..0x880, the X-T20's 0x5d5..0x5d7 / 0x85c..0x85e (0xea5c80). */
#define XPP_SCREEN_FRAMING_FIRST_ICON 0xff000848u
#define XPP_SCREEN_FRAMING_LAST_ICON 0xff00084au

/* Internal storage: the CS0 serial-NOR window of facts.json flash (0xf0000000, 64 MiB); a backup of
 * that size was read from an X-H1. */
#define FM_INTERNAL_STORAGE_BASE 0xf0000000u
#define FM_INTERNAL_STORAGE_BYTES 0x04000000u
#define FM_INTERNAL_BACKUP_PREFIX "XH1"

/* lib/cardio directory listing: the X-H1's find-first/find-next request codes. Its builders 0x9645dc
 * and 0x964680 match X-T20 2.11 0x9634bc/0x964978 (same payload layout) except the code. An unknown
 * code is never answered. */
#define XPP_MEDIA_FIND_FIRST 0x1381u
#define XPP_MEDIA_FIND_NEXT 0x1382u

#endif
