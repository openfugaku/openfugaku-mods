/* xpro2-511 (X-Pro2 5.11) target header for X-Processor Pro mod builds, force-included into
 * every unit (decomp/mods/targets/xpro2-511.json "header"). It sets the shared libraries'
 * switches and stock addresses for this body. Static evidence unless a line says otherwise.
 */
#ifndef XPP_TARGET_XPRO2_511_H
#define XPP_TARGET_XPRO2_511_H

/* lib/menu/xpp: this body runs its REC menu (the I.Q. list, the Q screen and a row's option
 * popup) in ui mode REC (3), not SETUP_REC, like the reviewed siblings xt20-211 and x100f-212;
 * facts.json ui_modes {rec 3, play 4, setup_rec 5, setup_play 6} matches, and the open byte is
 * target symbol menu_open (menu_node + 0x83c, symbol_evidence). Borrowed per-screen behaviour
 * from the siblings; the composed-card rehearsal reads the mode word at target symbol ui_mode
 * per screen to confirm. */
#define XPP_MENU_REC_MENU_OPEN 1
/* UI_MENU_KIND_QUICK in this body's kind-name chain. */
#define XPP_MENU_QUICK_SCREEN_ID 3

/* The stock UI sender copies 0x44 bytes after the two header words. */
#define XPP_UI_MESSAGE_PAYLOAD_SIZE 0x44

/* lib/menu XPP_MENU_LAYOUT: the card's generated page layouts, placeholders and relabel
 * APIs, as on x100f-212 (whose header sets this switch too). The generated
 * xpp_menu_layout.h comes from this body's menu_layout facts. */
#define XPP_MENU_LAYOUT 1

/* The SD host register bank (fujimod/catalog/soc/xpp/soc.json xpp_sd: base
 * 0xfff92000 + register_offset 0x200 = 0xfff92200, "SD channel 0 of X-T20 2.11";
 * the November bench's dumper drove this bank on the camera at exactly this
 * address, SD = 0xfff92200). The bank is SDHCI v1.0-ish: +0x04 block size,
 * +0x06 block count, +0x08 argument, +0x0c transfer mode, +0x0e command,
 * +0x20 data FIFO, +0x24 present, +0x2e timeout, +0x30 interrupt status,
 * +0x34 interrupt enable. */
#define XPP_SDIP_BASE 0xfff92200u

#ifdef XPP_XPRO2_DUAL_MOD
/* lib/lifetime lowers the stock timer stack literal by one word. The
 * dispatcher pushes the old SP, so callbacks otherwise start at 4 mod 8. */
#define XPP_TIMER_DISPATCH_STACK_TOP 0x0100f000u

/* X-Pro2 5.11 stock custom-setting and WB properties. The selected-slot
 * offset is read by custom_save, custom_edit_load, and custom_is_dirty in the
 * registered 5.11 image. This body's SD card boot blocks the stock settings
 * save (card word sd_settings_save_off), so the C1-C7 pairs live in the
 * wb_shift_slots section of FUJIMOD/SETTINGS.JSN on the SD card
 * (XPP_CUSTOM_WB_SD_SETTINGS) and the slot-tail bytes stay unused. */
#define XPP_UI_SETP_WB 0x1bfu
#define XPP_UI_SETP_WB_TUNING_R 0x202u
/* UI_SETP_STATUS_MOVIE_REC in the X-Pro2 5.11 property enum. */
#define XPP_UI_SETP_MOVIE_REC 0x40du
#define XPP_UI_SHOOTING_SETTINGS_REQUEST 0x020c0000u
#define XPP_CUSTOM_SLOT_SELECTED 0xed7bu
#define XPP_CUSTOM_WB_SLOT_MAGIC 0x95u
#define XPP_CUSTOM_WB_SAVE_CURRENT_PROMPT 1
#define XPP_CUSTOM_WB_SD_SETTINGS 1

/* lib/settings saves SETTINGS.JSN through the staged replacement (SETTINGS.TMP
 * with a checked trailer, then the document, then the temporary file deleted),
 * which needs the stock delete request: storage_request_delete_path and
 * storage_media_ready in the target symbols. Strict emulator rehearsals cover
 * an idle REC save and recovery from a complete staged file; the camera has not run a save yet. */
#define XPP_SETTINGS_SAFE_SAVE 1
#define XPP_CARDIO_DELETE 1

/* film_matrix_row_read uses profile bytes +0x9a..+0x9c for matrix scale step,
 * enabled flag and own scale, matching the X-T2 layout. Static 5.11 A32. */
#define XPP_FILM_PROFILE_SCALE_STEP 0x9a

/* UI_SETP_FILM_SIM in the 5.11 property enum and the native film picker headers. */
#define XPP_SETP_FILM_SIM 0x1e6u
/* The tile icon is word 0 of each native QUICKMENU_FSIM_TBL resource record. */
#define XPP_FILM_QUICK_TILE_WORD 0

/* Only the Classic Neg. recipe is in scope. This leaves the ETERNA-only
 * highlight-family hook out until its X-Pro2 stock entry is located. */
#define XPP_FILM_SIMS_ALLOW 2u
#define XPP_FILM_SIMS_CLASSIC_NEG_ONLY 1

#endif

/* The SET UP tab runs in ui mode SETUP_REC (5) with the menu up; lib/menu posts keys
 * there too (xt20-211 and x100f-212 both run this way; facts.json ui_modes agrees the
 * modes exist here; the rehearsal confirms per screen). */
#define XPP_MENU_POST_IN_SETUP 1

#ifdef XPP_XPRO2_DUAL_MOD
/* lib/menu/xpp capacity and reserved identities for the integrated card. The pool
 * numbers are mod allocations, not stock facts: this body's stock menu ids run in
 * 0xd00000.. (decomp/mods/lib/menu/xpp-layout's generated XPP_STOCK_SECTION rows) and
 * its stock row keys and properties stay under 0x1000, so the 0x7000..0x77ff window is
 * free of stock ids here. The dual-mod image uses the larger split placement. */
#define XPP_MENU_DYNAMIC_PAGES_MAX 20
#define XPP_MENU_DYNAMIC_ROWS_MAX 336
#define XPP_MENU_PAGES_MAX 27
/* The X-Pro2 declares eight entries with up to 48 values each. Allow another
 * label per page and dynamic row (27 + 336). Dynamic choices share the rest
 * of the pool and are checked by the engine before enrollment. */
#define XPP_MENU_VALUE_POOL 768
#define XPP_MENU_PAGE_LAYOUTS_MAX 27
#define XPP_MENU_PAGE_ROWS 48
#else
/* lib/menu/xpp capacity and reserved identities. The pool numbers are mod
 * allocations, not stock facts: this body's stock menu ids run in 0xd00000..
 * (decomp/mods/lib/menu/xpp-layout's generated XPP_STOCK_SECTION rows) and
 * its stock row keys and properties stay under 0x1000, so the 0x7000..0x77ff
 * window is free of stock ids here. The sizes are PROBE SCALE (option-C
 * window plan):
 * the canary declares 1 entry/1 value and the first consumer stays under 8
 * entries with pages of at most 16 rows. Derivation: the pool covers the
 * full declaration bound (48 values total, menu_layout.declaration_bounds);
 * PAGES/LAYOUTS 8 = the entry bound; PAGE_ROWS 16 covers a probe page
 * plus placeholder margin; dynamic pages 4 x 64 rows cover small dynamic
 * choosers. Per-card precedents: x100f-212.h sizes its pool to its camera
 * tests (300/14/24), xt2-441.h uses 512/8. Raising any value here changes
 * the linked data window and needs the region rehearsal re-run. */
#define XPP_MENU_DYNAMIC_PAGES_MAX 4
#define XPP_MENU_DYNAMIC_ROWS_MAX 64

/* Persistence floor at the same probe scale (measured derivation, design
 * section 4): the canary and first consumer parse SETTINGS.JSN documents of
 * well under 512 json tokens and claim far fewer than 384 lifetime entries.
 * Raising either grows the linked data window and needs the rehearsal re-run. */
#define X70_JSON_TOKENS 512
#define X70_LIFETIME_CAPACITY 128
#define XPP_MENU_PAGES_MAX 8
#define XPP_MENU_VALUE_POOL 48
#define XPP_MENU_PAGE_LAYOUTS_MAX 8
#define XPP_MENU_PAGE_ROWS 16
#endif
#define XPP_MENU_DYNAMIC_VALUE_ID 0x7c80
#define XPP_MENU_ENTRY_PROPERTY 0x70e1
#define XPP_MENU_ENTRY_QUICK_ID 0x7220
#define XPP_MENU_ENTRY_SETUP_ID 0x7221
#define XPP_MENU_ENTRY_KEY 0xfe
#define XPP_MENU_ENTRY_ITEM 0x7400
#define XPP_MENU_PAGE_ID 0x7600
#define XPP_MENU_PAGE_PLACEHOLDER_ID 0x7640
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7700
#define XPP_MENU_PLACEHOLDER_ITEM 0x7500
#define XPP_MENU_PLACEHOLDER_PROPERTY 0x77ff

/* Native 8-row Fn/Q editor page badges. BORROWED from xt20-211 and unused: only the
 * FM_XT20_STOCK_MENU engine reads them (draw_extended_assignment_page), which this body
 * does not define. Locate this body's own object type and icon ids before it does. */
#define XPP_ASSIGN_D_RANGE_ICON 0xff00061fu
#define XPP_ASSIGN_COLOR_ICON 0xff000623u
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
#define XPP_ASSIGN_PAGE_FIRST_ICON 0xff000023u
#define XPP_ASSIGN_SLASH_ICON 0xff000017u
#define XPP_ASSIGN_ZERO_ICON 0xff000001u

/* Footer and open-lookup guards. BORROWED from xt20-211, same rule: XPP_MENU_OPEN_-
 * LOOKUP_RETURN and XPP_FOOTER_TEXT_CALLER are compared against return addresses and
 * callers from this body's own draw stack, so an X-T20 value keeps those paths inert. */
#define XPP_MENU_OPEN_LOOKUP_RETURN 0x138ed54u
#define XPP_FOOTER_TEXT_CALLER 0x246c730u
#define XPP_FOOTER_TEXT_TYPE 9
#define XPP_FOOTER_EXIT_TEXT 0x94eu
#define XPP_FOOTER_BACK_TEXT 0x467u
/* fn_overview_assignment_objects: 0x54-byte objects per Fn button (three states, then a stock fallback draw). */
#define XPP_FN_OVERVIEW_BUTTON_OBJECTS 4u

/* Physical Fn events in FUNC property order. BORROWED from xt20-211 (native index
 * lookup 0xb533e4 there); this body's key codes for its Fn buttons come with the
 * input profile. */
#define XPP_MENU_FN_KEYS {0x20, 2, 4, 5, 3, 0x2023, 0x2024, 0x2025}

/* SET-UP root popups use its lookup key with the stock SET-UP popup kind. BORROWED
 * from xt20-211 (0x333); this body's own root popup key is follow-up work. */
#define XPP_MENU_SETUP_ROOT_POPUP 0x333
#define XPP_SETUP_ROOT_OPTION_HEAD { XPP_MENU_SETUP_ROOT_POPUP }

/* Shared row-rule and relabel APIs for the stock I.Q. list, as on xt20-211. */
#define XPP_MENU_ROW_GREY 1
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_RELABEL 1

/* Screen/shooting page feature rows. BORROWED from xt20-211: the row key and property
 * are compared against this body's own rows (an X-T20 key keeps the feature inert) and
 * the icon ids only draw inside that guard. */
#define XPP_SCREEN_FRAMING_GUIDELINE_KEY 0xe6u
#define XPP_SETP_OSD_FRAME 0xf1u
#define XPP_SCREEN_FRAMING_FIRST_ICON 0xff0005d5u
#define XPP_SCREEN_FRAMING_LAST_ICON 0xff0005d7u
#define XPP_SHOOTING_MOUNT_ADAPTOR_KEY 0x0bu

#endif
