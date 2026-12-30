#ifndef XT3_511_TARGET_H
#define XT3_511_TARGET_H

/* lib/cardio (directory list): the media task's find-first and find-next request codes. The X-T3's
 * builders 0xd33a80 (driver vtable +0xc4) and 0xd33b24 (vtable +0xc8) load 0x1363 and 0x1364
 * where the X-T20's builders load 0x1370 and 0x1371. */
#define XPP_MEDIA_FIND_FIRST 0x1363
#define XPP_MEDIA_FIND_NEXT 0x1364
/* Both handlers (0xd34f10 -> 0xd38468, 0xd350fc -> 0xd38764) write 0x78 bytes of details; the
 * end of a directory reaches the callback as status 6 through 0xd34090 (I/O errors map to 5, a
 * lost scan cursor to 9), the same status the X70 uses. */
#define XPP_MEDIA_FIND_END 6
/* bug-report: the bulk region has room for its copy of the screen (691,266 bytes). */
#define FM_REPORT_SCREEN_BULK 1
/* lib/cardio-delete: storage_request_delete_path 0x1132810 reaches the drive export +0xa8, builder
 * 0xd337e4, which posts media request 0x1367 with a 0x38-byte {callback, path} payload (the X-T20's
 * 0x1374, lowered by 0xd as the find codes are). lib/settings keeps named documents (MYMENU.JSN)
 * recoverable through it. */
#define XPP_CARDIO_DELETE 1
#define XPP_CARDIO_DELETE_REQUEST 0x1367u
#define XPP_CARDIO_DELETE_PAYLOAD_BYTES 0x38u

/* xt3-511 (X-T3 5.11) target header for X-Processor 4 mod builds, force-included into every
 * unit (decomp/mods/targets/xt3-511.json "header"). It sets the target switches and capacities
 * of the shared A7 libraries (lib/caches, lib/still-passes/xpp, lib/clarity) where X-T3 5.11 differs
 * from the X100F defaults. Static evidence unless a line says otherwise.
 */
/* X-T3 DRAM is 1 GiB at 0x00000000..0x40000000 with no 0x40000000 uncached alias. */
#define XPP_UNCACHED_ALIAS_MASK 0u

/* lib/still-passes/xpp: X-T3 still JPEG request descriptor (request + 0xa0) at 0x01db9cdc and
 * emulator-xp4-board/src/jpeg.rs: [0] pitch (pixels), [1] x, [2] y, [3] width, [4] height,
 * [6] (+0x18, request + 0xb8) source address, [7] (+0x1c, request + 0xbc) memory type (0 = flat).
 * IMAGE SIZE L 3:2 is 6240 x 4160, S 3:2/16:9 is 3120 wide, 1:1 M/S are 2944/2080 square.
 * metadata_begin_compression at 0x0394e81c (overlay bank 2) is 44.8 MiB from located-0.
 */
#define XPP_STILL_SOURCE_INDEX 6u
#define XPP_STILL_MEM_TYPE_INDEX 7u
#define XPP_STILL_LONG_CALL_BEGIN 1
/* The begin slot 0x0395145c lies in overlay bank 2 (0x394b000..0x3953000). */
#define XPP_STILL_BEGIN_SLOT_PHASE FM_PHASE_OVERLAYS
#define XPP_STILL_MIN_WIDTH 3120u
#define XPP_STILL_MAX_WIDTH 6240u
#define XPP_STILL_MAX_HEIGHT 4160u
#define XPP_STILL_MAX_PITCH 12480u
#define XPP_STILL_SQUARE_SIZES 2944u, 2080u
/* aspect-ratio crops only the JPEG encoder window: the still passes lay out on FM_StillSavedWindowAsked. */
#define XPP_STILL_SOURCE_CROP 1
#define XPP_STILL_BANK0_LO 0x04000000u
#define XPP_STILL_BANK0_HI 0x40000000u
/* Bank 1: the graph-board still (strict XP4 board, drive S, L 3:2) hands the chain a 6240 x 4160 plane,
 * pitch 6240, at 0xc0000000. The kernel's live table maps 0xc0000000..0xc4000000 one to one as read/write
 * sections during the begin call (L1 0xc0056c16 .. 0xc3056c16), so xpp_still_mapped_rw accepts it. The
 * window ends at the serial flash aperture 0xf0000000. Emulator evidence, not a camera read. */
#define XPP_STILL_BANK1_LO 0xc0000000u
#define XPP_STILL_BANK1_HI 0xf0000000u

/* Continuous drive: input_settings (0x01840bdc) + 4 = eContMode (0 OFF, 1 ON). */
#define XPP_STILL_DRIVE_CONTINUOUS() (input_settings[4] == 1u)

/* lib/clarity capacity for X-T3 L 3:2 (6240 x 4160 at 32-pixel cells = 195 x 130). */
#define X70_CLARITY_MAX_WIDTH 6240u
#define X70_CLARITY_MAX_HEIGHT 4160u
#define X70_CLARITY_MAX_COLUMNS 195u
#define X70_CLARITY_MAX_ROWS 130u

/* GRAIN EFFECT and ISO. Property ids differ from the X-T20 and X100F. 0x00f35564 (property id to UI_SETP_*
 * name) returns UI_SETP_GRAIN for 0x31, UI_SETP_ISO for 0x38e and UI_SETP_EXIF_ISO for 0x520; menu-tree.generated.json
 * I.Q./5 GRAIN EFFECT is property 0x31 (49) with row key 243, and recmenu_image_rows holds {0xf3, recmenu_grain_table}
 * at 0x0137d8c0. setp_conv_tables[0x31] (0x01338fd4) rows are key 0 STRONG c3 3, key 1 WEAK c3 2, key 2 OFF c3 1;
 * [0x38e] (0x01339c24) holds the ISO list, [0x520] (0x01335af4) 22 rows of ISO 80..51200 (consumer 0x01028a7c
 * stores conv_lookup(0x520, ...) in the Exif record). Whether setp_get(0x520, 0) returns the ISO number at shot time
 * is a static reading; the camera has not confirmed it. */
#define XPP_SETP_GRAIN 0x31
#define XPP_GRAIN_ROW_KEY 0xf3
/* The profile of the dial positions other than C1..C7 (0..6): the reader at 0x01030744 answers 7, and setp_set
 * 0x00f21098 and setp_get 0x00f210b8 pass it on. */
#define XPP_LIVE_PROFILE 7
#define XPP_SETP_ISO 0x38e
#define XPP_SETP_EXIF_ISO 0x520
/* metadata_begin_compression (0x0394e81c) stores the JPEG capacity C at request + 0xc8 (str 0x0394e8fc) and the
 * acceptance bound B = 0.9 C at request + 0xcc (str 0x0394e924); the X100F's are at +0xbc and +0xc0. */
#define XPP_JPEG_CAPACITY_OFFSET 0xc8
#define XPP_JPEG_BOUND_OFFSET 0xcc

/* IMAGE QUALITY (lib/menu-stock-choices/quality, lib/encoder): UI_SETP_QUALITY, its stock keys {FINE, NORMAL,
 * FINE+RAW, NORMAL+RAW, RAW} in the four lists' rows, and the first key an extra choice may use (0x01d5c6b8 asks
 * for the aggregate availability with key 5). */
#define XPP_SETP_QUALITY 0x2da
#define XPP_QUALITY_KEYS 0, 1, 2, 3, 4
#define XPP_QUALITY_EXTRA_KEY 6
/* The JPEG output group's records and slots (lib/encoder/xp4/ultrafine). */
#define XPP_JPEG_OUTPUT_SEMAPHORE 0x80
#define XPP_JPEG_OUTPUT_DRAM_END 0xc0000000u
#define XPP_JPEG_OUTPUT_MAIN_MODE 10
#define XPP_JPEG_SHOT_SIZE_OFFSET 0x7de
#define XPP_JPEG_SHOT_FORMAT_OFFSET 0x385
#define XPP_JPEG_SHOT_ASPECT_OFFSET 0x37e
#define XPP_JPEG_SHOT_SPECIAL_OFFSET 0x3b68
#define XPP_JPEG_SHOT_SPECIAL_KIND_OFFSET 0x3d6

/* lib/menu: XPP_MENU_ROW_RULE hide and grey rules on SET-UP lists (fhd-from-4k grays
 * stock 4K MOVIE OUTPUT key 0x0a while active). */
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_ROW_GREY 1
/* lib/menu: per-list row caps sized to the X-T3 card (leaves headroom in located-0-data for the
 * flash-loader resident tail without shrinking XPP_MENU_ENTRIES). */
#define XPP_MOVIE_MENU_EXTRA 4
#define XPP_SETUP_SAVE_EXTRA 12
#define XPP_SETUP_ROOT_EXTRA 12
#define XPP_CUSTOM_SAVE_EXTRA 24

/* lib/menu: pages on the I.Q. list are page tables (lib/menu/xpp README "Pages on the I.Q. list"). Focalized UI draws
 * every X-T3 menu from the tables (focalized-ui/xt3_root.c consumes MENU/OK, so stock's REC menu does not open under
 * it; lib/focal/xpp-menu-model drills into a row's child table and chooses a mod value through xpp_menu_property.h);
 * stock's REC menu never pushes these pages. Static reading of the Focal model; not camera-tested. */
#define XPP_MENU_IQ_PAGE_TABLES 1
/* lib/film-effects: the I.Q. list's SHADOW TONE row (recmenu_image_rows[11] at 0x0137d8f0 is {0x2d, 0x01393c58},
 * the child recmenu_shadow_table). FILM EFFECTS follows it, as on the X70. */
#define XPP_SHADOW_TONE_ROW 0x2d
/* lib/menu-stock-choices/image-size-xt3: the I.Q. list's IMAGE SIZE row (recmenu_image_rows[0] at 0x0137d898 is {0x57, 0x013924f8}, the
 * child recmenu_pixel_table). ASPECT RATIO and SURROUND VIEW follow it, as on the X70. */
#define XPP_IMAGE_SIZE_ROW 0x57
/* lib/menu capacity (menu_layout.capacity and declaration_bounds in xt3-511.json; collision proof
 * lib/menu/xpp/tests/test_capacity_facts.py). */
#define XPP_MENU_CAPACITY_CHECK 1
#define XPP_MENU_PAGES_MAX 12
#define XPP_MENU_VALUE_POOL 322
#define XPP_MENU_PAGE_ROWS 32
#define XPP_MENU_ENTRY_PROPERTY 0x7101
#define XPP_MENU_ENTRY_QUICK_ID 0x7220
#define XPP_MENU_ENTRY_SETUP_ID 0x7221
#define XPP_MENU_ENTRY_KEY 0xfe
#define XPP_MENU_ENTRY_ITEM 0x7e80
#define XPP_MENU_PAGE_ID 0x7600

/* lib/custom-setting-extras: values C1-C7 carry beside the stock record. The full card registers 19 (clarity 1,
 * color_chrome_blue 1, noise_reduction_extra 1, film_simulation 1, grain_roughness and grain_size 2, halation_strength,
 * halation_color and halation_size 3, light_leaks_level, light_leaks_color and light_leaks_expired 3, borders_enabled,
 * borders_style and negative 3, and the X70's date_stamp_on, date_stamp_style, date_stamp_format and
 * date_stamp_corner 4); 20 leaves one spare. CSLOTS.BIN is
 * 8 + 7 * 20 * 8 = 1128 bytes. */
#define FM_CUSTOM_EXTRAS_MAX 20

/* lib/menu-buttons: SET UP > BUTTON/DIAL SETTING (setup_button_table 0x0139cf10, header index 9, id 0x174, parent
 * SETUP_TBL). Its 21 stock rows are {key, child table} pairs at 0x0139ca40 (header word +0x14), ended by
 * {0x7ffffffe, 0} at 0x0139cae8; its resource records start at 0x0139caf0 (header word +0x18). Stock keys are 0x9c,
 * 0x121..0x139 and 0x198, all below X70_BUTTON_MENU_FIRST_KEY (0x1f0). Read from the 5.11 image;
 * lib/menu-buttons/tests/test_buttons_xt3.py checks them. */
#define XPP_BUTTONS_ROWS 0x0139ca40u
#define XPP_BUTTONS_RESOURCES 0x0139caf0u
#define XPP_BUTTONS_STOCK_COUNT 0x15u
#define XPP_BUTTONS_STOCK_ROWS \
    0x121u, 0x13743f8u, 0x122u, 0x1393138u, 0x123u, 0x13b2928u, \
    0x124u, 0x13b2588u, 0x126u, 0x13bdb30u, 0x125u, 0x139d628u, \
    0x128u, 0x13b64b8u, 0x129u, 0x13b6498u, 0x12au, 0x13b62f0u, \
    0x12du, 0x13b3b28u, 0x12eu, 0x13b38d0u, 0x12fu, 0x13c4b60u, \
    0x130u, 0x13655f0u, 0x133u, 0x13b8420u, 0x135u, 0x1375020u, \
    0x136u, 0x1376d48u, 0x12bu, 0x1398e08u, 0x139u, 0x13502a0u, \
    0x198u, 0x13c2a68u, 0x13au, 0x13c24f8u, 0x9cu, 0x13b34e8u

/* The firmware id this header is the target header of (xt3-511.json "firmware"). */
#define FM_FIRMWARE_ID "xt3-511"

/* tone-curve/xpp: HIGHLIGHT TONE and SHADOW TONE. RECMENU_IMAGE_TBL (recmenu_image_table, id 73)
 * rows 10 and 11 are keys 0x2b and 0x2d, whose children are recmenu_highlight_table (id 289,
 * property 0x31e) and recmenu_shadow_table (id 290, property 0x320); the X-T20's are keys
 * 0x1d/0x1e and properties 0x1ed/0x1ee. setp_conv_tables[0x31e] and [0x320] hold 40..-20
 * tenths in column 3 for keys 0..6 (lib/menu-stock-choices/tone-xt3/tests), so the range is
 * -2..+4 as on the X-T20. */
#define XPP_SETP_HIGHLIGHT 0x31e
#define XPP_SETP_SHADOW 0x320
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x2b
#define XPP_TONE_CURVE_ROW_SHADOW 0x2d
#define XPP_TONE_CURVE_MIN (-2)
#define XPP_TONE_CURVE_MAX 4
/* focalized-ui's WB SHIFT editor in a custom setting's page (xt3_menu_screen.c): WHITE BALANCE and its
 * Kelvin value (recipes/xp4/fields.c P_WB), and the shift's R and B settings. */
#define FOCAL_XT3_WB_PROPERTY 0x28eu
#define FOCAL_XT3_KELVIN_PROPERTY 0x290u
#define FOCAL_XT3_WB_SHIFT_R_PROPERTY 0x324u
#define FOCAL_XT3_WB_SHIFT_B_PROPERTY 0x33eu
/* lib/films/xt3-choice converts a card film by its base and the groups its file gives. */
#define FM_FILM_AUTHORED_METADATA 1
#define FM_FILM_BASE_METADATA 1
/* lib/menu's stock-row rules and catalog relabel (tone-curve/xpp). */
#define XPP_MENU_ROW_GREY 1
#define XPP_MENU_ROW_HIDE 1
#define XPP_MENU_RELABEL 1
/* focalized-ui: the shared menu stack (MenuStack, MenuRows) draws the menu tree of
 * lib/menu-provider-stock/xp4 with a native body's row presentation (value pictograms,
 * opener chevrons and custom tint from the menu node), as on the X-T20. */
#define FM_XPP_NATIVE_FOCAL_MENU 1

/* Focalized UI's X-Processor 4 facts (focalized-ui, lib/focal/xpp-menu-model); targets/xt4-212.json,
 * targets/xe4-201.json and targets/xs10-311.json name the other bodies'. The REC menu's tab tables by key (RECMENU_IMAGE_TBL
 * 0x49 .. the MY MENU table 0x4f) and how many keys from 0x49 the tab scan reads: eight, through
 * PLAYMENU_TBL 0x50, which is a row of another tab table and so never a REC tab. */
#define FOCAL_XP4_TAB_IMAGE_QUALITY 0x49u
#define FOCAL_XP4_TAB_AF_MF 0x4au
#define FOCAL_XP4_TAB_SHOOTING 0x4bu
#define FOCAL_XP4_TAB_FLASH 0x4cu
#define FOCAL_XP4_TAB_MOVIE 0x4du
#define FOCAL_XP4_TAB_SET_UP 0x4eu
#define FOCAL_XP4_TAB_MY_MENU 0x4fu
#define FOCAL_XP4_TABS 8u
/* Stock's menu table kinds: FILM SIMULATION's live picker is kind 2; a table that opens a page of
 * settings (POWER MANAGEMENT, the AF-C and custom setting groups) is kind 4 or 6. */
#define FOCAL_XP4_MENU_LIVE_PICKER_KIND 2u
#define FOCAL_XP4_MENU_PAGE_KIND 4u
#define FOCAL_XP4_MENU_PAGE_KIND_ALT 6u
#define FOCAL_XP4_MENU_PAGE_KIND_LIST 4u

/* lib/films/xt20-brackets: native X-T3 5.11 FILM SIMULATION BKT pickers (properties 0x304..0x306,
 * bkt_fsim{1,2,3}_table at 0x0137b818/0x0137bbf0/0x0137bfc8, parent 0x0137c338) and per-frame
 * still profile selection (film_still_profile_slot_call at 0x01d87860 inside profile_build).
 * Verified statically against FWUP0019.DAT (lib/films/xt3/test_bracket_symbols.py). */
#define XPP_FILM_BRACKET_SINGLE_BANK 1
#define XPP_FILM_BRACKET_FIRST 0x304u
#define XPP_FILM_BRACKET_STOCK_ROWS 16
#define XPP_FILM_BRACKET_ROWS { \
    { 0x0, 0 }, { 0x3, 0 }, { 0x1, 0 }, { 0xe, 0 }, \
    { 0xd, 0 }, { 0xc, 0 }, { 0xf, 0 }, { 0x11, 0 }, \
    { 0x13, 0 }, { 0x12, 0 }, { 0x14, 0 }, { 0x8, 0 }, \
    { 0xa, 0 }, { 0x9, 0 }, { 0xb, 0 }, { 0x5, 0 }, \
    { XPP_STOCK_ROW_END, 0 } \
}
#define XPP_STILL_PROFILE_SHOT_LINK_OFFSET 0x14
#define XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET 0x3390
#define XPP_STILL_PROFILE_DRIVE_OFFSET 2
#define XPP_STILL_PROFILE_FILM_BRACKET 6
#define XPP_STILL_PROFILE_BRACKET_FRAME_OFFSET 0x2d2c
/* Setting properties the Focal pages read or write. */
#define FOCAL_XP4_PROPERTY_INTERVAL 0x299u          /* INTERVAL TIMER SHOOTING's hours */
#define FOCAL_XP4_PROPERTY_FILM 0x2fcu              /* FILM SIMULATION, also a slot's stored film */
#define FOCAL_XP4_PROPERTY_INFO_PICKER 0x2acu
#define FOCAL_XP4_PROPERTY_IMAGE_SIZE 0x2d5u
#define FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_FIRST 0x5a2u
#define FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_SECOND 0x5a3u
#define FOCAL_XP4_PROPERTY_CREATE_FOLDER 0x5a4u
#define FOCAL_XP4_PROPERTY_AUTHOR_INFO 0x36fu
#define FOCAL_XP4_PROPERTY_COPYRIGHT_INFO 0x370u
#define FOCAL_XP4_PROPERTY_EDIT_CUSTOM_NAME 0x371u
#define FOCAL_XP4_PROPERTY_ISO_AUTO 0x38eu          /* ISO AUTO SETTING: AUTO1 to AUTO3 */
#define FOCAL_XP4_PROPERTY_BUTTON 0x25au            /* L1 to R4: the open row picks the button */
#define FOCAL_XP4_PROPERTY_FN 0x2dcu                /* UI_SETP_FUNC_SET: the Fn button rows share it */
#define FOCAL_XP4_FN_INDEX_Q 0xffu                  /* its list has no Q (FOCALIZED_FN_NOT_LISTED) */
#define FOCAL_XP4_FN_QUICK_MENU 0xffu               /* and no QUICK MENU */
#define FOCAL_XP4_HANDOFF_COVER_HALF_WIDTH 360u      /* the stock hand-off cover: the whole 720 x 480 frame */
#define FOCAL_XP4_HANDOFF_COVER_HALF_HEIGHT 240u
#define FOCAL_XT3_MENU_TABLE_KEYS 0x146u             /* the menu tables stock's boot walk 0x00f22104 visits */
#define FOCAL_XP4_STOCK_UI_REQUESTS 0u              /* stock's UI request words: not located on this body */
#define FOCAL_XP4_STOCK_UI_MACHINES 0u              /* the states of stock's UI machines: not located on this body */
#define FOCAL_XP4_PROPERTY_DATE_TIME 0x5bu          /* DATE/TIME: stock draws its own editor */
#define FOCAL_XP4_PROPERTY_DATE_FORMAT 0x5cu        /* DATE/TIME's first row, the date format */
#define FOCAL_XP4_USER_SETTING_ROW 196u              /* SET UP's row key of the USER SETTING page */
#define FOCAL_XP4_DATE_TIME_ROW 137u                 /* USER SETTING's row key of DATE/TIME */
#define FOCAL_XP4_PROPERTY_WB 0x28eu                /* UI_SETP_WB: WHITE BALANCE */
#define FOCAL_XP4_PROPERTY_CUSTOM_SELECT 45u        /* SELECT CUSTOM SETTING */
#define FOCAL_XP4_CUSTOM_SETTING_HELD 1u            /* stock keeps the shown one apart: custom_setting_held, custom_setting_base */
#define FOCAL_XP4_PROPERTY_CUSTOM_EDIT 46u          /* EDIT/SAVE CUSTOM SETTING */
#define FOCAL_XP4_PROPERTY_CUSTOM_SAVE 47u          /* a CUSTOM n page */
#define FOCAL_XP4_PROPERTY_COMMANDER 0x5cbu         /* COMMANDER SETTING */
#define FOCAL_XP4_PROPERTY_FLASH_CHANNEL 0x601u     /* CH SETTING */
#define FOCAL_XP4_PROPERTY_LED_LIGHT 0x603u         /* LED LIGHT SETTING */
#define FOCAL_XP4_FLASH_UNIT_STATE 0x24u            /* flash_unit_record's state byte */
#define FOCAL_XP4_PROPERTY_MOVIE_MODE 0x2a4u
#define FOCAL_XP4_PROPERTY_MOVIE_SIZE 0x2a6u
#define FOCAL_XP4_PROPERTY_MOVIE_RATE 0x2a8u
#define FOCAL_XP4_MOVIE_MODE_KEY 0x6cu
/* The Q menu: slot n's setting is setp_get(0x241 + n), its popup table QUICK_SELECTABLE_TBL's key 3,
 * and the settings Q treats apart (lib/focal/xpp-menu-model/xt3_quick_model.c). */
#define FOCAL_XP4_PROPERTY_QUICK_SLOT 0x241u
#define FOCAL_XP4_QUICK_SELECTABLE_KEY 3u
#define FOCAL_XP4_PROPERTY_TOUCH 56u
#define FOCAL_XP4_PROPERTY_FACE_DETECTION 1245u     /* FACE/EYE DETECTION SETTING, Q only */
#define FOCAL_XP4_PROPERTY_FLASH_FUNCTION 1547u     /* FLASH FUNCTION SETTING, Q only */
#define FOCAL_XP4_PROPERTY_BRIGHTNESS 70u           /* the LCD/EVF brightness popup */
#define FOCAL_XP4_PROPERTY_SETUP_LCD_BRIGHTNESS 71u /* SET UP > LCD BRIGHTNESS */
/* Keys (fujimod/catalog/firmware/xt3/5.11/control-ids.generated.json): Q, the rear command dial's press and
 * turns (CMD_PUSH, CMD_LEFT, CMD_RIGHT), the front one's turns (CMD2_L, CMD2_R) and the focus lever
 * (8DIR_U, 8DIR_R, 8DIR_D, 8DIR_L, 8DIR_PUSH). */
#define FOCAL_XP4_KEY_Q 42u
#define FOCAL_XP4_KEY_REAR_DIAL_PUSH 0x23u
#define FOCAL_XP4_KEY_REAR_DIAL_LEFT 0x24u
#define FOCAL_XP4_KEY_REAR_DIAL_RIGHT 0x25u
#define FOCAL_XP4_KEY_FRONT_DIAL_LEFT 0x3du
#define FOCAL_XP4_KEY_FRONT_DIAL_RIGHT 0x3eu
#define FOCAL_XP4_KEY_LEVER_UP 0x34u
#define FOCAL_XP4_KEY_LEVER_RIGHT 0x36u
#define FOCAL_XP4_KEY_LEVER_DOWN 0x38u
#define FOCAL_XP4_KEY_LEVER_LEFT 0x3au
#define FOCAL_XP4_KEY_LEVER_PUSH 0x3cu
/* The lever's diagonals: 8DIR_R_U, 8DIR_R_D, 8DIR_L_D and 8DIR_L_U are this number and every second one after it. */
#define FOCAL_XP4_KEY_STICK_DIAGONALS 0x35u
/* The hidden warm-up starts early: a Q opened right after power-on was built cold and took about
 * 3 s on the camera. */
#define FOCAL_XP4_WARM_MIN_UPTIME_MS 1200u
#define FOCAL_XP4_WARM_KEY_IDLE_MS 400u

/* lib/film-negative: the 4096-byte chroma table links in the data region. The 19-mod card
 * (film-grain .. date-stamp) overflows code region located-0 by 2672 bytes with it in code. */
#define FM_NEGATIVE_CHROMA_PLACEMENT(name) X70_DATA_REGION(name)

/* lib/xpp-gl-session/xt3-511, lib/xpp-osd-publish/xp4: the Focal frame and the pixmap surface it
 * renders into are 720x480, the layout of stock's own pixmaps (corpus 0x0127c1c0, 0x01104658).
 * The session keeps the pixmap and its record across a destroy: after playback had run, a reopen
 * could not get them back and the page fell back to stock. Each session run finishes GLES.
 * XP4_GL_PIXMAP_UNBIND_CALL: the BL 0x0126c95c in stock's ES-release "prepare the current API"
 * (0x0126c7f8) to graphics_wait_render_buffer_adapter 0x01232524 (symbol_evidence in
 * decomp/mods/targets/xt3-511.json). */
#define XP4_GL_FRAME_WIDTH 720u
#define XP4_GL_FRAME_HEIGHT 480u
#define XP4_GL_PIXMAP_WIDTH 720u
#define XP4_GL_RETAINS_PIXMAP 1u
#define XP4_GL_RUN_FINISHES 1u
#define XP4_GL_SCANOUT_FRAMES 0u    /* the displays scan stock's own pixmaps */
#define XP4_GL_COPY_SUBMIT 0u       /* not located: every copy moves the whole frame */
#define XP4_GL_PIXMAP_UNBIND_CALL 0x0126c95cu

/* custom-settings-bkt (xpp/menu.c): DRIVE SETTING > BKT SETTING (RECMENU_BKT_SET_TBL, bkt1_setting_table)
 * is lib/menu's XPP_MENU_SETUP_BKT list. Its rows are keys 0 BKT SELECT, 1 AE, 2 ISO, 3 FILM SIMULATION,
 * 4 WHITE BALANCE and 7 FOCUS BKT. BKT SELECT (property 0x3ff) keys are the rows of its conversion table,
 * which setp_effective_get (0x01d55228) answers as conv_lookup(0x3ff, CONTINUOUS 0x45a, 1, 0): AE 0,
 * ISO 1, FILM 2, DR 3, WB 4, FOCUS 5, listed with WB before DR. The mod's choice takes key 6. */
#define XPP_MENU_BKT 1
#define XPP_SETP_BKT_SELECT 0x3ffu
#define XPP_BKT_FILM_CHOICE 2u
#define XPP_BKT_CUSTOM_SETTINGS_CHOICE 6u
#define XPP_BKT_FILM_ROW_KEY 3u
#define XPP_BKT_SELECT_ROWS(X) \
    X(0) X(1) X(XPP_BKT_FILM_CHOICE) X(4) X(3) X(5)
#define XPP_BKT_PAGE_ROWS(X) \
    X(0, bkt_select_table) \
    X(1, bkt_ae_table) \
    X(2, bkt_iso_table) \
    X(XPP_BKT_FILM_ROW_KEY, bkt_film_table) \
    X(4, bkt_wb_table) \
    X(7, bkt_focus_table)
/* lib/development/xp4/film-bracket: FILM SIMULATION BKT (request drive 6) develops one exposure as three
 * records. still_record_setup fills frame 1's and still_record_clone copies frame 1's into frames 2 and 3;
 * each then stores the frame's bracket film (request +0x70 + frame - 1) in the request's film, +0x1c. The
 * record keeps its request at +0x368, copied from input_settings by 0x011586f4. The film is a FILM BKT picker
 * key (bkt_fsim1_rows: 0 3 1 0xe 0xd 0xc 0xf 0x11 0x13 0x12 0x14 8 0xa 9 0xb 5), the code property 0x2fc
 * stores: its setp_conv_tables rows map each code to itself but lack ACROS Ye 0x13 and G 0x14, so the stored
 * code is written as it is, up to 0x14. The other fields are setp_conv_tables column 2 codes, as
 * input_settings' setters convert them: each pair is (property, request offset) for color, sharpness, noise
 * reduction, highlight, shadow, grain and color chrome. The dynamic range pair is apart: a slot's AUTO
 * (code 0) keeps the shot's value, DR100..DR400 are codes 1..3. */
#define XPP_BKT_FILM_DRIVE 6u
#define XPP_BKT_RECORD_REQUEST 0x368u
#define XPP_BKT_REQUEST_DRIVE 0x4u
#define XPP_BKT_FILM_PROPERTY 0x2fcu
#define XPP_BKT_REQUEST_FILM 0x1cu
#define XPP_BKT_FILM_LAST 0x14u
#define XPP_BKT_FIELDS(X) \
    X(0x31au, 0x1bu) X(0x31cu, 0x1au) X(0x292u, 0x24u) X(XPP_SETP_HIGHLIGHT, 0x6bu) \
    X(XPP_SETP_SHADOW, 0x6cu) X(XPP_SETP_GRAIN, 0x3c0u) X(0x32u, 0x41fu)
#define XPP_BKT_DRANGE_PROPERTY 0x30du
#define XPP_BKT_DRANGE_OFFSET 0x23u

/* lib/menu-tree/xpp: Focalized UI draws FUJIMOD SET-UP in both of its looks (xt3_menu_screen.c,
 * xt3_menu_tree.c) and takes MENU/OK, so stock's SET UP tables hold none of its rows. */
#define FM_PROJECTION_OMITS_fujimod_setup 1
/* smooth-skin: SMOOTH SKIN EFFECT goes right after the stock COLOR CHROME EFFECT row, the X100VI's order.
 * I.Q. row key 244 (0xf4), firmware/xt3/5.11/menu-tree-capture.txt (IMAGE QUALITY SETTING row 6, COLOR
 * CHROME EFFECT, OFF/WEAK/STRONG). The X-T3 has no stock Smooth Skin row. */
#define XPP_SMOOTH_SKIN_AFTER_KEY 0xf4

/* lib/films/xt20-raw-conversion: PLAY > RAW CONVERSION > FILM SIMULATION (PLAY_RAWDEV_FSIM_TBL
 * 0x01368020, property 0x50e, 16 stock rows, 5 added films standing on PROVIA 0). */
#define XPP_SETP_RAW_FILM 0x50eu
#define XPP_FILM_RAW_STOCK_ROWS 16u
#define XPP_FILM_RAW_STOCK_ROW_INIT \
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, \
    {9, 0}, {8, 0}, {10, 0}, {11, 0}, {13, 0}, {12, 0}, {14, 0}, {15, 0}
#define XPP_FILM_RAW_SHOOTING_KEYS \
    0u, 3u, 1u, 14u, 13u, 12u, 15u, 17u, 18u, 19u, 20u, 8u, 9u, 10u, 11u, 5u
#define XPP_FILM_RAW_INIT_RESET 1
#define XPP_FILM_RAW_MAKERNOTE_READ 1
#define XPP_FILM_RAW_NO_CARDS 1

#endif
