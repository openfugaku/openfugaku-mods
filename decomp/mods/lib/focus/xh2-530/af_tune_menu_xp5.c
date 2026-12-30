/* X-H2 5.30 FujiMod menu integration for xh2-af-tune.
 *
 * Attaches SHOOTING SETTING > FUJIMOD > AF-C TUNING using the shared XP5
 * shadow-tree libraries (decomp/mods/lib/menu/edit-shadow, menu/xp5-tree) and
 * 23 runtime-installed 16-byte trampolines in stock zero padding
 * (0x03196980..0x03196aef, clear of af-tune's 8 AF-C slots 0x03196840..0x031968bf
 * and dv720-slot0's 5 slots 0x03196900..0x0319694f).
 *
 * Menu structure:
 *   SHOOTING SETTING (tab key 282 / 0x11a, reg[116] @ 0x01868d58)
 *    └── FUJIMOD (page key 0x290, cloned from reg[157] @ 0x01c07ac8)
 *         ├── FUJIMOD 0.0.1 (row key 0x291, info row)
 *         └── AF-C TUNING (setting 0xd6c, cloned from reg[241] @ 0x0185eec0)
 *              ├── OFF          (0 -> 0x000, pure stock pass-through)
 *              ├── BUGFIXES     (1 -> 0x3c0, deterministic stock bugfixes)
 *              ├── FAST 60HZ    (2 -> 0x801, rect-deadband + RAM PAF60)
 *              ├── ACTION S4    (3 -> 0xbe3, bugfixes + 60 Hz + State 4)
 *              ├── ADAPTIVE     (4 -> 0xfef, velocity-adaptive half-lead, default)
 *              └── PORTRAIT S5  (5 -> 0xbef, State 5 half-lead)
 *
 * All 23 stock sites and expected words were verified directly against xh2-530
 * (SHA-256 be47168cb075ef726e67cb4bb08175a896047a3b0de2bcb6e65333b22cfcb203).
 * Custom UTF-16 captions use the 9 inline placeholder IDs 0x1331..0x1339 (at
 * stock's #0x1339 ceiling so every stock UILIB bounds check, variants(),
 * advance(), and scales() pass automatically). IDs 0x1337..0x1339 are only
 * overridden while the active menu cursor is inside our FUJIMOD or AF-C TUNING
 * page so stock nodes keep their original strings everywhere else.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_menu_shadow.h"
#include "xp5_patch.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t  u8;

/* Defined in af_tune.c. */

/* ---- Verified xh2-530 menu addresses and stock words -------------------- */
#define XH2_MENU_REGISTRY           0x017d73b8ul
#define XH2_MENU_CURSOR             0x0242e898ul
#define XH2_MENU_CURSOR_ROW_OFFSET  0x0cul

#define XH2_MENU_SHOOTING_KEY       282     /* 0x11a -> Still Root 0 reg[116] @ 0x01868d58 */
#define XH2_MENU_STILL_AFMF_KEY     281     /* 0x119 -> Still Root 0 reg[115] @ 0x0182abc8 */
#define XH2_MENU_MOVIE_AF_KEY       287     /* 0x11f -> Movie Root 1 reg[125] @ 0x017e1438 (AF/MF SETTING) */
#define XH2_MENU_SUBJ_STILL_KEY     0x21d   /* SUBJECT DETECTION SETTING row (stills / Q) */
#define XH2_MENU_SUBJ_MOVIE_KEY     0x21e   /* SUBJECT DETECTION SETTING row (movie / Q) */
#define XH2_MENU_AUTO_PLATE_ICON    0xff0007cbu /* stock 150x42 GVFF "AUTO" plate icon */
#define XH2_MENU_AUTO_Q_ICON        0xff000250u /* stock 80x48 GVFF boxed "AUTO" Q icon */
#define XH2_MENU_PAGE_KEY           0x290
#define XH2_MENU_IDENTITY_KEY       0x291
#define XH2_MENU_SUBPAGE_KEY_BASE   0x292   /* 0x292..0x297: 6 logical FUJIMOD submenus */
#define XH2_MENU_PAGE_TEMPLATE      157     /* reg[157] @ 0x01c07ac8 (kind=10, rpp=8) */
#define XH2_MENU_SUBPAGE_TEMPLATE   252     /* reg[252] @ 0x018ac780 (kind=10, rpp=8) */
#define XH2_MENU_CHOICE_TEMPLATE    241     /* reg[241] @ 0x0185eec0 (kind=12, rpp=8) */
/* FUJIMOD setting IDs. Stock settings are 1..0xd69 (name table 0x0320d048; the raw getter
 * 0x012aa788 and setter 0x011e6bf0 jump tables cover 1..0xd6a, and 0xd6a is the "none"
 * sentinel in 0x01320828). Every ID here is above that range, so no stock getter or setter
 * reaches a stored stock setting through it, and the value map load for it is bounded to a
 * null map by the FM_afTuneValmap veneers. */
#define XH2_MENU_AF_SETTING         0xd6c
#define XH2_MENU_MODEL_SETTING      0xd6d
#define XH2_MENU_EYE_SETTING        0xd6e
#define XH2_MENU_PAF120_SETTING     0xd6f
#define XH2_MENU_MOTOR_SETTING      0xd73
#define XH2_MENU_HONEST_BOX_SETTING 0xd77
#define XH2_MENU_LOCK_SETTING       0xd7a
#define XH2_MENU_SMOOTH_SETTING     0xd7d
#define XH2_MENU_SWITCH_SETTING     0xd7f
#define XH2_MENU_POWER_OSD_SETTING  0xd80
#define XH2_MENU_BOXES_SETTING      0xd81
#define XH2_MENU_SUBJ_AE_SETTING    0xd82
#define XH2_MENU_FAST_CTRL_SETTING  0xd83
#define XH2_MENU_LIMITER_SETTING    0xd84
#define XH2_MENU_FOCUS_SEARCH_SETTING   0xd85
#define XH2_MENU_DV720_BURST_SET    0xd86
#define XH2_MENU_BIF_PRED_SETTING   0xd87
#define XH2_MENU_TELE_CROP_SETTING  0xd88
#define XH2_MENU_PRESHOT_SETTING    0xd89
#define XH2_MENU_RECALL_SETTING     0xd8a
#define XH2_MENU_AUTO_ISO_SETTING   0xd8b
#define XH2_MENU_IBIS_OFF_SETTING   0xd8c
#define XH2_MENU_PORTRAIT_RECALL_SET 0xd8d
#define XH2_MENU_WAVEFORM_SETTING   0xd8e
#define XH2_MENU_FALSE_COLOR_SET    0xd8f
#define XH2_MENU_LOG_ZEBRAS_SETTING 0xd90
#define XH2_MENU_FRAMING_GUIDE_SET  0xd91
#define XH2_MENU_SHUTTER_ANGLE_SET  0xd92
#define XH2_MENU_WRAP_POINT_SETTING 0xd93
#define XH2_MENU_DEFOCUS_519F_SET   0xd9e

/* Stock callees forwarded by wrappers. */
#define XH2_FN_SUBMIT_ACTION        0x02c500b4ul
#define XH2_FN_SETTING_GET_RAW_IMPL 0x012d6bc8ul
#define XH2_FN_SETTING_VAL_MAP_IMPL 0x012e67acul
#define XH2_FN_REPORT_WHITELIST     0x01133ba8ul
#define XH2_FN_MSG_SEND             0x012e863cul
#define XH2_FN_EVENT_POST           0x02bbeb54ul
#define XH2_FN_CHANGE_LEVEL         0x02a015ecul
#define XH2_FN_REBUILD_SELECTED_KEY 0x02cb15d4ul
#define XH2_FN_CHOICE_HELP_DRAW     0x050840f8ul

/* UILIB text state and inline placeholder ID ranges:
 *   0x1331..0x1339 (9 slots; 0x1331..0x1336 have 0 stock refs, 0x1337..0x1339 cursor-gated)
 *   0x1326..0x132d (8 slots; all 8 have 0 stock refs across all 453 registries)
 *   0x131e..0x1324 (7 slots; all 7 have 0 stock refs across all 453 registries)
 *   0x1309..0x130c (4 slots; all 4 have 0 stock refs across all 453 registries)
 *   0x12f5..0x12f8 (4 slots; all 4 have 0 stock refs across all 453 registries) */
#define XH2_UILIB_TEXT_READY        0x04f7af40ul /* +0x90 of 0x04f7aeb0 */
#define XH2_UILIB_TEXT_LAYOUT_ID    0x04ec5e88ul
#define XH2_UILIB_TEXT_FIRST        0x1331u
#define XH2_UILIB_TEXT_SMOOTH_FIRST 0x1326u
#define XH2_UILIB_TEXT_MODEL_FIRST  0x132au
#define XH2_UILIB_TEXT_OPT_FIRST    0x131eu
#define XH2_UILIB_TEXT_LOCK_FIRST   0x1309u
#define XH2_UILIB_TEXT_AUTO_AI      0x130cu /* [AI] AUTO caption for SUBJECT DETECTION type list */
#define XH2_UILIB_TEXT_SWITCH_FIRST 0x12f5u
#define XH2_UILIB_TEXT_AE_FIRST     0x12ebu /* 0x12eb..0x12ed: SUBJECT AE / SUBJECT / HL PROTECT */
#define XH2_UILIB_TEXT_FAST_CTRL    0x12eeu /* 0x12ee: FAST CONTROLS */
#define XH2_UILIB_TEXT_BOXES        0x12efu
#define XH2_UILIB_TEXT_POWER_FIRST  0x12f0u
#define XH2_UILIB_TEXT_BIF_FIRST    0x12bbu /* 0x12bb..0x12d7: 29 BIF/Action/Shoot-Assist labels (0 stock refs) */
#define XH2_UILIB_TEXT_CINE_FIRST   0x1270u /* 0x1270..0x1289: 20 Cinema + 6 Submenu labels (0 stock refs) */
#define XH2_UILIB_TEXT_SUBMENU_FIRST 0x1284u /* 0x1284..0x1289: 6 logical FUJIMOD submenu titles */
#define XH2_UILIB_TEXT_WRAP_POINT   0x0f4cu /* 0x0f4c..0x0f4e: WRAP FOCUS POINT, ENABLE, DISABLE (cursor-gated) */
#define XH2_UILIB_TEXT_DEFOCUS_519F 0x0f4fu /* 0x0f4f: DEFOCUS BYPASS caption (cursor-gated) */
#define XH2_UILIB_HELP_DEFOCUS_519F 0x0f50u /* 0x0f50: DEFOCUS BYPASS help text (cursor-gated) */
#define XH2_UILIB_TEXT_COUNT        99u
#define XH2_UILIB_HELP_FIRST        0x0f2fu /* 0x0f2f..0x0f4b: 29 choice help texts (cursor-gated) */
#define XH2_UILIB_HELP_COUNT        30u

/* Pinned stock hook sites (17 menu engine + 10 UILIB = 27). */
#define SITE_REGISTRY_LOOKUP        0x012e6a84ul
#define OLD_REGISTRY_LOOKUP         0x2a0003e4u  /* mov w4, w0 */

#define SITE_CURSOR_STORE_SAVED     0x02a01668ul
#define OLD_CURSOR_STORE_SAVED      0xf9044c60u  /* str x0, [x3, #0x898] */

#define SITE_CURSOR_STORE_PARENT    0x02a01720ul
#define OLD_CURSOR_STORE_PARENT     0xf9044c03u  /* str x3, [x0, #0x898] */

#define SITE_CURSOR_STORE_CHILD     0x02a0178cul
#define OLD_CURSOR_STORE_CHILD      0xf9044c44u  /* str x4, [x2, #0x898] */

#define SITE_CANCEL_SUBMIT          0x02aeac00ul
#define OLD_CANCEL_SUBMIT           0x9405952du  /* bl 0x02c500b4 */

#define SITE_SETTING_GET_RAW        0x011335ecul
#define OLD_SETTING_GET_RAW         0xa9bf7bfdu  /* stp x29, x30, [sp, #-0x10]! */

#define SITE_SETTING_VALUE_MAP      0x01135930ul
#define OLD_SETTING_VALUE_MAP       0xa9bf7bfdu  /* stp x29, x30, [sp, #-0x10]! */

#define SITE_REPORT_MODE_SELECT     0x0113441cul
#define OLD_REPORT_MODE_SELECT      0x97fffde3u  /* bl 0x01133ba8 */

#define SITE_REPORT_MODE_QUERY_1    0x029f46f8ul
#define OLD_REPORT_MODE_QUERY_1     0x979cfd2cu  /* bl 0x01133ba8 */

#define SITE_REPORT_MODE_QUERY_2    0x029f4718ul
#define OLD_REPORT_MODE_QUERY_2     0x979cfd24u  /* bl 0x01133ba8 */

#define SITE_REPORT_MODE_QUERY_3    0x029f475cul
#define OLD_REPORT_MODE_QUERY_3     0x979cfd13u  /* bl 0x01133ba8 */

#define SITE_SETTING_COMMIT         0x02c4fdecul
#define OLD_SETTING_COMMIT          0x979a6214u  /* bl 0x012e863c */

#define SITE_SELECT_PUBLISH_1       0x02c51d60ul
#define OLD_SELECT_PUBLISH_1        0x97fdb37du  /* bl 0x02bbeb54 */

#define SITE_SELECT_PUBLISH_2       0x02c523e8ul
#define OLD_SELECT_PUBLISH_2        0x97fdb1dbu  /* bl 0x02bbeb54 */

#define SITE_CURSOR_DISPATCH        0x02a01128ul
#define OLD_CURSOR_DISPATCH         0x94000131u  /* bl 0x02a015ec */

#define SITE_REBUILD_VISIBLE        0x02a013a8ul
#define OLD_REBUILD_VISIBLE         0x940ac08bu  /* bl 0x02cb15d4 */

#define SITE_SETTING_VALIDITY       0x02c86350ul
#define OLD_SETTING_VALIDITY        0xa9be7bfdu  /* stp x29, x30, [sp, #-0x20]! */

#define SITE_UILIB_WIDTH            0x05492460ul
#define OLD_UILIB_WIDTH             0xaa0003e1u  /* mov x1, x0 */

#define SITE_UILIB_HEIGHT           0x054924e0ul
#define OLD_UILIB_HEIGHT            0xaa0003e1u  /* mov x1, x0 */

#define SITE_UILIB_PITCH            0x05492560ul
#define OLD_UILIB_PITCH             0xaa0003e1u  /* mov x1, x0 */

#define SITE_UILIB_LINE_COUNT       0x054925e0ul
#define OLD_UILIB_LINE_COUNT        0xaa0003e1u  /* mov x1, x0 */

#define SITE_UILIB_TEXT_ADV         0x05492858ul
#define OLD_UILIB_TEXT_ADV          0xaa0003e1u  /* mov x1, x0 */

#define SITE_UILIB_UTF16            0x054928d4ul
#define OLD_UILIB_UTF16             0xa9be7bfdu  /* stp x29, x30, [sp, #-0x20]! */

#define SITE_UILIB_LINE_OFF         0x05492954ul
#define OLD_UILIB_LINE_OFF          0x7100045fu  /* cmp w2, #1 */

#define SITE_UILIB_LINE_SCALES      0x054929c0ul
#define OLD_UILIB_LINE_SCALES       0xa9bd7bfdu  /* stp x29, x30, [sp, #-0x30]! */

#define SITE_CHOICE_DRAW            0x0521b208ul
#define OLD_CHOICE_DRAW             0xa9ae7bfdu  /* stp x29, x30, [sp, #-0x120]! */

#define SITE_CHOICE_EMPTY_HELP      0x05100c80ul
#define OLD_CHOICE_EMPTY_HELP       0x97fe0d1eu  /* bl 0x050840f8 */

#define MENU_TRAMPOLINE_BASE        0x03196980ul /* slots 0..22:  0x03196980..0x03196aef */
#define MENU_TRAMPOLINE_EXT_BASE    0x03196e10ul /* slots 23..26: 0x03196e10..0x03196e4f (after cine_overlay) */
#define MENU_TRAMPOLINE_BASE_SLOTS  23u
#define MENU_TRAMPOLINE_SIZE        16ul
#define MENU_TRAMPOLINE_LDR_X16     0x58000050u
#define MENU_TRAMPOLINE_BR_X16      0xd61f0200u

#define MENU_ENGINE_HOOKS           17u
#define MENU_UILIB_HOOKS            10u
#define MENU_TOTAL_HOOKS            (MENU_ENGINE_HOOKS + MENU_UILIB_HOOKS)

#define AF_PRESET_COUNT             7u
#define MODEL_OPTION_COUNT          3u
#define TOGGLE_OPTION_COUNT         2u
#define SMOOTH_OPTION_COUNT         4u
#define LOCK_OPTION_COUNT           3u
#define SWITCH_OPTION_COUNT         4u
#define POWER_OSD_OPTION_COUNT      3u
#define SUBJ_AE_OPTION_COUNT        3u
#define LIMITER_OPTION_COUNT        5u
#define TELE_CROP_OPTION_COUNT      3u
#define PRESHOT_OPTION_COUNT        3u
#define RECALL_OPTION_COUNT         4u
#define AUTO_ISO_OPTION_COUNT       5u
#define IBIS_OFF_OPTION_COUNT       4u
#define WAVEFORM_OPTION_COUNT       3u
#define FALSE_COLOR_OPTION_COUNT    3u
#define FRAMING_GUIDE_OPTION_COUNT  6u
#define SHUTTER_ANGLE_OPTION_COUNT  7u
#define MENU_CHOICE_COUNT           30u
#define MENU_SUBPAGE_COUNT          6u
#define MENU_SUBPAGE_MAX_ROWS       8u
#define MENU_ROOT_ROWS              (1u + MENU_SUBPAGE_COUNT)

enum {
    FM_MENU_TRAMP_WRITTEN = 1,
    FM_MENU_TRAMP_NOT_WRITABLE,
    FM_MENU_TRAMP_SLOT_NOT_ZERO,
    FM_MENU_TRAMP_ALREADY_WRITTEN,
    FM_MENU_TRAMP_WRITE_FAILED,
};

struct menu_registry_row {
    int index;
    int reserved;
    struct xp5_menu_node *node;
};

/* ---- Custom UTF-16 captions (0x1331..0x1339, 0x1326..0x132d, 0x131e..0x1324) */
enum {
    CAP_TITLE = 0,     /* 0x1331 */
    CAP_VERSION,       /* 0x1332 */
    CAP_AF_TUNING,     /* 0x1333 */
    CAP_OFF,           /* 0x1334 */
    CAP_BUGFIXES,      /* 0x1335 */
    CAP_FAST60,        /* 0x1336 */
    CAP_ACTION_S4,     /* 0x1337 */
    CAP_ADAPTIVE,      /* 0x1338 */
    CAP_PORTRAIT_S5,   /* 0x1339 */
    CAP_FOCUS_SMOOTH,  /* 0x1326 */
    CAP_SMOOTH_GENTLE, /* 0x1327 */
    CAP_SMOOTH_SCURVE, /* 0x1328 */
    CAP_SMOOTH_CINE,   /* 0x1329 */
    CAP_SUBJECT_MODEL, /* 0x132a */
    CAP_MODEL_STOCK,   /* 0x132b */
    CAP_MODEL_GEN2,    /* 0x132c */
    CAP_MODEL_CUSTOM,  /* 0x132d */
    CAP_HONEST_BOX,    /* 0x131e */
    CAP_VIDEO_SMOOTH,  /* 0x131f */
    CAP_EYE_GRID,      /* 0x1320 */
    CAP_PAF120,        /* 0x1321 */
    CAP_MOTOR_SPD,     /* 0x1322 */
    CAP_ON,            /* 0x1323 */
    CAP_FULL,          /* 0x1324 */
    CAP_SUBJECT_LOCK,  /* 0x1309 */
    CAP_LOCK_STICKY,   /* 0x130a */
    CAP_LOCK_VERY,     /* 0x130b */
    CAP_AUTO_AI,       /* 0x130c */
    CAP_SUBJECT_SWITCH,/* 0x12f5 */
    CAP_SWITCH_PUSH,   /* 0x12f6 */
    CAP_SWITCH_LR,     /* 0x12f7 */
    CAP_SWITCH_AEL,     /* 0x12f8 */
    CAP_SUBJ_AE,        /* 0x12eb */
    CAP_AE_SUBJECT,     /* 0x12ec */
    CAP_AE_HL_PROTECT,  /* 0x12ed */
    CAP_FAST_CTRL,      /* 0x12ee */
    CAP_SUBJ_BOXES,     /* 0x12ef */
    CAP_POWER_OSD,      /* 0x12f0 */
    CAP_POWER_COMPACT,  /* 0x12f1 */
    CAP_POWER_DETAILED, /* 0x12f2 */
    CAP_FOCUS_LIMITER,  /* 0x12bb */
    CAP_LIM_5M_INF,     /* 0x12bc */
    CAP_LIM_10M_INF,    /* 0x12bd */
    CAP_LIM_HERE_INF,   /* 0x12be */
    CAP_LIM_NEAR_HERE,  /* 0x12bf */
    CAP_FOCUS_SEARCH,       /* 0x12c0 */
    CAP_DV720_BURST,    /* 0x12c1 */
    CAP_PCT_100,        /* 0x12c2 */
    CAP_BIF_PREDICT,    /* 0x12c3 */
    CAP_TELE_CROP,      /* 0x12c4 */
    CAP_TELE_2X_TRACK,  /* 0x12c5 */
    CAP_TELE_2X_ALWAYS, /* 0x12c6 */
    CAP_PRESHOT_ROLL,   /* 0x12c7 */
    CAP_PRESHOT_2S,     /* 0x12c8 */
    CAP_PRESHOT_3S,     /* 0x12c9 */
    CAP_BIRD_RECALL,    /* 0x12ca */
    CAP_RECALL_AEL,     /* 0x12cb */
    CAP_RECALL_AFON,    /* 0x12cc */
    CAP_RECALL_STICK,   /* 0x12cd */
    CAP_AUTO_ISO,       /* 0x12ce */
    CAP_ISO_1F4000,     /* 0x12cf */
    CAP_ISO_2F,         /* 0x12d0 */
    CAP_ISO_3F,         /* 0x12d1 */
    CAP_ISO_4F,         /* 0x12d2 */
    CAP_IBIS_OFF,       /* 0x12d3 */
    CAP_IBIS_1000,      /* 0x12d4 */
    CAP_IBIS_2000,      /* 0x12d5 */
    CAP_IBIS_4000,      /* 0x12d6 */
    CAP_PORTRAIT_RECALL,/* 0x12d7 */
    CAP_WAVEFORM,       /* 0x1270 */
    CAP_WAVE_LUMA,      /* 0x1271 */
    CAP_WAVE_PARADE,    /* 0x1272 */
    CAP_FALSE_COLOR,    /* 0x1273 */
    CAP_FC_REC709,      /* 0x1274 */
    CAP_FC_FLOG2,       /* 0x1275 */
    CAP_LOG_ZEBRAS,     /* 0x1276 */
    CAP_FRAMING_GUIDE,  /* 0x1277 */
    CAP_GUIDE_239,      /* 0x1278 */
    CAP_GUIDE_185,      /* 0x1279 */
    CAP_GUIDE_169,      /* 0x127a */
    CAP_GUIDE_45,       /* 0x127b */
    CAP_GUIDE_916,      /* 0x127c */
    CAP_SHUTTER_ANGLE,  /* 0x127d */
    CAP_ANGLE_180,      /* 0x127e */
    CAP_ANGLE_90,       /* 0x127f */
    CAP_ANGLE_144,      /* 0x1280 */
    CAP_ANGLE_1728,     /* 0x1281 */
    CAP_ANGLE_270,      /* 0x1282 */
    CAP_ANGLE_360,      /* 0x1283 */
    CAP_SUB_AUTOFOCUS,  /* 0x1284 */
    CAP_SUB_SUBJECT,    /* 0x1285 */
    CAP_SUB_ACTION,     /* 0x1286 */
    CAP_SUB_EXPOSURE,   /* 0x1287 */
    CAP_SUB_CINEMA,     /* 0x1288 */
    CAP_SUB_BODY,       /* 0x1289 */
    CAP_WRAP_POINT,     /* 0x0f4c */
    CAP_WRAP_ENABLE,    /* 0x0f4d */
    CAP_WRAP_DISABLE,   /* 0x0f4e */
    CAP_DEFOCUS_519F,   /* 0x0f4f */
};

static const u16 cap_title[]          = u"FUJIMOD";
static const u16 cap_version[]        = u"FUJIMOD 0.0.1";
static const u16 cap_af_tuning[]      = u"AF-C TUNING";
static const u16 cap_off[]            = u"OFF";
static const u16 cap_bugfixes[]       = u"BUGFIXES";
static const u16 cap_fast60[]         = u"FAST 60HZ";
static const u16 cap_action_s4[]      = u"ACTION S4";
static const u16 cap_adaptive[]       = u"ADAPTIVE";
static const u16 cap_portrait_s5[]    = u"PORTRAIT S5";
static const u16 cap_focus_smooth[]   = u"FOCUS SMOOTH";
static const u16 cap_smooth_gentle[]  = u"GENTLE";
static const u16 cap_smooth_scurve[]  = u"S-CURVE";
static const u16 cap_smooth_cine[]    = u"CINE SLOW";
static const u16 cap_subject_model[]  = u"SUBJECT MODEL";
static const u16 cap_model_stock[]    = u"STOCK";
static const u16 cap_model_gen2[]     = u"XP5 GEN 2";
static const u16 cap_model_custom[]   = u"CUSTOM 60HZ";
static const u16 cap_honest_box[]     = u"HONEST AF BOX";
static const u16 cap_video_smooth[]   = u"VIDEO SMOOTH";
static const u16 cap_eye_grid[]       = u"EYE-AF & 3X3";
static const u16 cap_paf120[]         = u"120HZ BOOST PAF";
static const u16 cap_motor_spd[]      = u"AF-C MOTOR SPD";
static const u16 cap_on[]             = u"ON";
static const u16 cap_full[]           = u"FULL";
static const u16 cap_subject_lock[]   = u"SUBJECT LOCK";
static const u16 cap_lock_sticky[]    = u"STICKY";
static const u16 cap_lock_very[]      = u"VERY STICKY";
static const u16 cap_auto_ai[]        = u"\uf444" u"AUTO";
static const u16 cap_subject_switch[] = u"SUBJECT SWITCH";
static const u16 cap_switch_push[]    = u"STICK PUSH";
static const u16 cap_switch_lr[]      = u"STICK L/R";
static const u16 cap_switch_ael[]     = u"AE-L";
static const u16 cap_subj_ae[]        = u"SUBJECT AE";
static const u16 cap_ae_subject[]     = u"SUBJECT";
static const u16 cap_ae_hl_protect[]  = u"HL PROTECT";
static const u16 cap_fast_ctrl[]      = u"FAST CONTROLS";
static const u16 cap_subj_boxes[]     = u"SUBJECT BOXES";
static const u16 cap_power_osd[]      = u"POWER OSD";
static const u16 cap_power_compact[]  = u"COMPACT";
static const u16 cap_power_detailed[] = u"DETAILED";
static const u16 cap_focus_limiter[]  = u"FOCUS LIMITER";
static const u16 cap_lim_5m_inf[]     = u"5M - INF";
static const u16 cap_lim_10m_inf[]    = u"10M - INF";
static const u16 cap_lim_here_inf[]   = u"HERE - INF";
static const u16 cap_lim_near_here[]  = u"NEAR - HERE";
static const u16 cap_focus_search[]       = u"FOCUS SEARCH";
static const u16 cap_dv720_burst[]    = u"DV720 BURST";
static const u16 cap_pct_100[]        = u"100%";
static const u16 cap_bif_predict[]    = u"BIF PREDICT";
static const u16 cap_tele_crop[]      = u"DV720 TELE-CROP";
static const u16 cap_tele_2x_track[]  = u"2X TRACK";
static const u16 cap_tele_2x_always[] = u"2X ALWAYS";
static const u16 cap_preshot_roll[]   = u"PRE-SHOT ROLL";
static const u16 cap_preshot_2s[]     = u"2.0 SEC";
static const u16 cap_preshot_3s[]     = u"3.0 SEC";
static const u16 cap_bird_recall[]     = u"BIRD RECALL";
static const u16 cap_recall_ael[]      = u"AE-L HOLD";
static const u16 cap_recall_afon[]     = u"AF-ON HOLD";
static const u16 cap_recall_stick[]    = u"STICK HOLD";
static const u16 cap_auto_iso[]        = u"AUTO-ISO MIN";
static const u16 cap_iso_1f4000[]      = u"1/1F 4000";
static const u16 cap_iso_2f[]          = u"1/2F";
static const u16 cap_iso_3f[]          = u"1/3F";
static const u16 cap_iso_4f[]          = u"1/4F";
static const u16 cap_ibis_off[]        = u"IBIS AUTO-OFF";
static const u16 cap_ibis_1000[]       = u">1/1000";
static const u16 cap_ibis_2000[]       = u">1/2000";
static const u16 cap_ibis_4000[]       = u">1/4000";
static const u16 cap_portrait_recall[] = u"PORTRAIT RECALL";
static const u16 cap_waveform[]        = u"WAVEFORM";
static const u16 cap_wave_luma[]       = u"LUMA";
static const u16 cap_wave_parade[]     = u"RGB PARADE";
static const u16 cap_false_color[]     = u"FALSE COLOR";
static const u16 cap_fc_rec709[]       = u"REC.709";
static const u16 cap_fc_flog2[]        = u"F-LOG2";
static const u16 cap_log_zebras[]      = u"LOG ZEBRAS";
static const u16 cap_framing_guide[]   = u"FRAMING GUIDE";
static const u16 cap_guide_239[]       = u"2.39:1";
static const u16 cap_guide_185[]       = u"1.85:1";
static const u16 cap_guide_169[]       = u"16:9";
static const u16 cap_guide_45[]        = u"4:5 VERT";
static const u16 cap_guide_916[]       = u"9:16 VERT";
static const u16 cap_shutter_angle[]   = u"SHUTTER ANGLE";
static const u16 cap_angle_180[]       = u"180\u00b0";
static const u16 cap_angle_90[]        = u"90\u00b0";
static const u16 cap_angle_144[]       = u"144\u00b0";
static const u16 cap_angle_1728[]      = u"172.8\u00b0";
static const u16 cap_angle_270[]       = u"270\u00b0";
static const u16 cap_angle_360[]       = u"360\u00b0";
static const u16 cap_sub_autofocus[]   = u"AUTOFOCUS";
static const u16 cap_sub_subject[]     = u"SUBJECT & AI";
static const u16 cap_sub_action[]      = u"ACTION & RECALL";
static const u16 cap_sub_exposure[]    = u"EXPOSURE & IBIS";
static const u16 cap_sub_cinema[]      = u"CINEMA & OVERLAYS";
static const u16 cap_sub_body[]        = u"BODY & TELEMETRY";
static const u16 cap_wrap_point[]      = u"WRAP FOCUS POINT";
static const u16 cap_defocus_519f[]    = u"DEFOCUS BYPASS";
static const u16 cap_wrap_enable[]     = u"ENABLE";
static const u16 cap_wrap_disable[]    = u"DISABLE";

const u16 *const FM_afTuneMenuCaptions[XH2_UILIB_TEXT_COUNT] = {
    cap_title,
    cap_version,
    cap_af_tuning,
    cap_off,
    cap_bugfixes,
    cap_fast60,
    cap_action_s4,
    cap_adaptive,
    cap_portrait_s5,
    cap_focus_smooth,
    cap_smooth_gentle,
    cap_smooth_scurve,
    cap_smooth_cine,
    cap_subject_model,
    cap_model_stock,
    cap_model_gen2,
    cap_model_custom,
    cap_honest_box,
    cap_video_smooth,
    cap_eye_grid,
    cap_paf120,
    cap_motor_spd,
    cap_on,
    cap_full,
    cap_subject_lock,
    cap_lock_sticky,
    cap_lock_very,
    cap_auto_ai,
    cap_subject_switch,
    cap_switch_push,
    cap_switch_lr,
    cap_switch_ael,
    cap_subj_ae,
    cap_ae_subject,
    cap_ae_hl_protect,
    cap_fast_ctrl,
    cap_subj_boxes,
    cap_power_osd,
    cap_power_compact,
    cap_power_detailed,
    cap_focus_limiter,
    cap_lim_5m_inf,
    cap_lim_10m_inf,
    cap_lim_here_inf,
    cap_lim_near_here,
    cap_focus_search,
    cap_dv720_burst,
    cap_pct_100,
    cap_bif_predict,
    cap_tele_crop,
    cap_tele_2x_track,
    cap_tele_2x_always,
    cap_preshot_roll,
    cap_preshot_2s,
    cap_preshot_3s,
    cap_bird_recall,
    cap_recall_ael,
    cap_recall_afon,
    cap_recall_stick,
    cap_auto_iso,
    cap_iso_1f4000,
    cap_iso_2f,
    cap_iso_3f,
    cap_iso_4f,
    cap_ibis_off,
    cap_ibis_1000,
    cap_ibis_2000,
    cap_ibis_4000,
    cap_portrait_recall,
    cap_waveform,
    cap_wave_luma,
    cap_wave_parade,
    cap_false_color,
    cap_fc_rec709,
    cap_fc_flog2,
    cap_log_zebras,
    cap_framing_guide,
    cap_guide_239,
    cap_guide_185,
    cap_guide_169,
    cap_guide_45,
    cap_guide_916,
    cap_shutter_angle,
    cap_angle_180,
    cap_angle_90,
    cap_angle_144,
    cap_angle_1728,
    cap_angle_270,
    cap_angle_360,
    cap_sub_autofocus,
    cap_sub_subject,
    cap_sub_action,
    cap_sub_exposure,
    cap_sub_cinema,
    cap_sub_body,
    cap_wrap_point,
    cap_wrap_enable,
    cap_wrap_disable,
    cap_defocus_519f,
};

/* ---- Native choice help text (0x0f2f..0x0f4b, cursor-gated) */
enum {
    HELP_AF_TUNING = 0,     /* 0x0f2f */
    HELP_FOCUS_SMOOTH,      /* 0x0f30 */
    HELP_PAF120,            /* 0x0f31 */
    HELP_MOTOR_SPD,         /* 0x0f32 */
    HELP_EYE_GRID,          /* 0x0f33 */
    HELP_FOCUS_LIMITER,     /* 0x0f34 */
    HELP_HONEST_BOX,        /* 0x0f35 */
    HELP_SUBJECT_MODEL,     /* 0x0f36 */
    HELP_SUBJECT_LOCK,      /* 0x0f37 */
    HELP_SUBJECT_SWITCH,    /* 0x0f38 */
    HELP_SUBJECT_BOXES,     /* 0x0f39 */
    HELP_FOCUS_SEARCH,          /* 0x0f3a */
    HELP_BIF_PREDICT,       /* 0x0f3b */
    HELP_DV720_BURST,       /* 0x0f3c */
    HELP_TELE_CROP,         /* 0x0f3d */
    HELP_PRESHOT_ROLL,      /* 0x0f3e */
    HELP_BIRD_RECALL,       /* 0x0f3f */
    HELP_PORTRAIT_RECALL,   /* 0x0f40 */
    HELP_SUBJECT_AE,        /* 0x0f41 */
    HELP_AUTO_ISO,          /* 0x0f42 */
    HELP_IBIS_OFF,          /* 0x0f43 */
    HELP_WAVEFORM,          /* 0x0f44 */
    HELP_FALSE_COLOR,       /* 0x0f45 */
    HELP_LOG_ZEBRAS,        /* 0x0f46 */
    HELP_FRAMING_GUIDE,     /* 0x0f47 */
    HELP_SHUTTER_ANGLE,     /* 0x0f48 */
    HELP_FAST_CTRL,         /* 0x0f49 */
    HELP_POWER_OSD,         /* 0x0f4a */
    HELP_WRAP_POINT,        /* 0x0f4b */
    HELP_DEFOCUS_519F,      /* 0x0f50 */
};

struct FM_AfTuneMenuHelpEntry {
    const u16 *lines[3];
    u32 line_count;
    u32 reserved;
};
_Static_assert(sizeof(struct FM_AfTuneMenuHelpEntry) == 32u, "help entry stride");
_Static_assert(offsetof(struct FM_AfTuneMenuHelpEntry, line_count) == 24u, "help line_count offset");

const struct FM_AfTuneMenuHelpEntry FM_afTuneMenuHelp[XH2_UILIB_HELP_COUNT] = {
    [HELP_AF_TUNING] = {{
        u"Selects the AF-C tracking and",
        u"focus prediction profile or",
        u"restores stock AF-C (OFF).",
    }, 3u, 0u},
    [HELP_FOCUS_SMOOTH] = {{
        u"Applies smooth focus easing",
        u"for gradual lens transitions.",
        u"OFF uses instant AF drives.",
    }, 3u, 0u},
    [HELP_PAF120] = {{
        u"Increases phase-detect AF to",
        u"120 Hz in Boost mode for low",
        u"latency and fast tracking.",
    }, 3u, 0u},
    [HELP_MOTOR_SPD] = {{
        u"FULL uses maximum focus motor",
        u"speed during AF-C tracking to",
        u"catch rapid distance changes.",
    }, 3u, 0u},
    [HELP_EYE_GRID] = {{
        u"Enables Eye-AF refinement with",
        u"3x3 phase-detect confirmation",
        u"for more accurate eye lock.",
    }, 3u, 0u},
    [HELP_FOCUS_LIMITER] = {{
        u"Limits the autofocus search",
        u"range to prevent hunting.",
        u"HERE locks current distance.",
    }, 3u, 0u},
    [HELP_HONEST_BOX] = {{
        u"Shows the true measured AF-C",
        u"lock status instead of hiding",
        u"brief focus transitions.",
    }, 3u, 0u},
    [HELP_SUBJECT_MODEL] = {{
        u"Selects the NPU AI detector",
        u"model: stock, XP5 Gen 2, or",
        u"custom model from SD card.",
    }, 3u, 0u},
    [HELP_SUBJECT_LOCK] = {{
        u"Increases subject persistence",
        u"so AF stays locked through",
        u"brief occlusions or crosses.",
    }, 3u, 0u},
    [HELP_SUBJECT_SWITCH] = {{
        u"Assigns a control to cycle",
        u"between detected subjects or",
        u"faces without leaving AF-C.",
    }, 3u, 0u},
    [HELP_SUBJECT_BOXES] = {{
        u"Displays live boxes around all",
        u"detected subjects in addition",
        u"to the active AF target.",
    }, 3u, 0u},
    [HELP_FOCUS_SEARCH] = {{
        u"Searches the full focus range",
        u"when AF-C loses the subject,",
        u"without pressing again.",
    }, 3u, 0u},
    [HELP_BIF_PREDICT] = {{
        u"Adds predictive velocity lead",
        u"for fast erratic birds and",
        u"rapidly approaching targets.",
    }, 3u, 0u},
    [HELP_DV720_BURST] = {{
        u"Keeps AI subject detection at",
        u"100% rate during high-speed",
        u"bursts instead of throttling.",
    }, 3u, 0u},
    [HELP_TELE_CROP] = {{
        u"Feeds a 2x center crop to the",
        u"AI detector for higher detail",
        u"on small or distant subjects.",
    }, 3u, 0u},
    [HELP_PRESHOT_ROLL] = {{
        u"Extends the Pre-Shot ES ring",
        u"buffer to 2.0 or 3.0 seconds",
        u"before full shutter press.",
    }, 3u, 0u},
    [HELP_BIRD_RECALL] = {{
        u"Hold the assigned button to",
        u"temporarily switch to a fast",
        u"bird-in-flight AF/ES preset.",
    }, 3u, 0u},
    [HELP_PORTRAIT_RECALL] = {{
        u"Hold the assigned button to",
        u"temporarily switch to an eye",
        u"and portrait focus preset.",
    }, 3u, 0u},
    [HELP_SUBJECT_AE] = {{
        u"Meters exposure directly on",
        u"the tracked subject. HL mode",
        u"also protects bright sky/RAW.",
    }, 3u, 0u},
    [HELP_AUTO_ISO] = {{
        u"Scales Auto-ISO min shutter",
        u"speed by focal length (1/1f",
        u"to 1/4f) for sharp action.",
    }, 3u, 0u},
    [HELP_IBIS_OFF] = {{
        u"Pauses IBIS above the chosen",
        u"shutter speed to save power",
        u"and reduce panning jitter.",
    }, 3u, 0u},
    [HELP_WAVEFORM] = {{
        u"Displays a live luminance or",
        u"RGB parade waveform monitor",
        u"in the lower-right corner.",
    }, 3u, 0u},
    [HELP_FALSE_COLOR] = {{
        u"Maps image exposure to color",
        u"bands calibrated for Rec.709",
        u"or F-Log2 tone curves.",
    }, 3u, 0u},
    [HELP_LOG_ZEBRAS] = {{
        u"Highlights overexposed areas",
        u"using F-Log2 / F-Log2C clip",
        u"thresholds while shooting.",
    }, 3u, 0u},
    [HELP_FRAMING_GUIDE] = {{
        u"Overlays cinema or vertical",
        u"aspect-ratio crop guides on",
        u"the live view display.",
    }, 3u, 0u},
    [HELP_SHUTTER_ANGLE] = {{
        u"Locks movie shutter speed to",
        u"a fixed shutter angle (e.g.",
        u"180\u00b0) across frame rates.",
    }, 3u, 0u},
    [HELP_FAST_CTRL] = {{
        u"Reduces menu, dial, and key",
        u"input debounce latency for a",
        u"snappier body response.",
    }, 3u, 0u},
    [HELP_POWER_OSD] = {{
        u"Displays live battery % and",
        u"board temperature telemetry",
        u"in compact or full layout.",
    }, 3u, 0u},
    [HELP_WRAP_POINT] = {{
        u"Choose whether focus-area",
        u"selection stops at the borders",
        u"of the display or wraps around.",
    }, 3u, 0u},
    [HELP_DEFOCUS_519F] = {{
        u"Uses full defocus gain when",
        u"far from focus for faster AF-C",
        u"refocus; stock 50% near focus.",
    }, 3u, 0u},
};

/* ---- Shared shadow-menu storage and exported state ---------------------- */
struct FM_AfTuneMenuState {
    u32 attached;
    u32 configured;
    u32 uilib_published;
    u32 menu_hooks_ok;
    u32 uilib_hooks_ok;
    u32 preset_commits;
    u32 suppress_empty_help;
    u32 model_commits;
    u32 option_commits;
    FM_FocusPatchResult hook[MENU_TOTAL_HOOKS];
    FM_FocusPatchResult trampoline[MENU_TOTAL_HOOKS];
};

struct FM_AfTuneMenuState FM_afTuneMenu;

/* Globals accessed directly from naked assembly veneers. */
volatile u32 FM_afTuneMenuConfigured;
volatile u32 FM_afTuneMenuTextPublished;
/* Null-terminated (stock, copy) pointer pairs for cursor-store remapping (up to 13 pairs). */
struct xp5_menu_node *FM_afTuneMenuCursorMap[28];
struct xp5_menu_node *FM_afTuneMenuPageNode;
struct xp5_menu_node *FM_afTuneMenuSubPageNodes[MENU_SUBPAGE_COUNT + 1];
struct xp5_menu_node *FM_afTuneMenuChoiceNodes[MENU_CHOICE_COUNT + 1];

/* Shadow nodes for native SUBJECT AUTO in Stills (0x620), Movie (0x621), and Q-Menu (0x622/0x623). */
static struct xp5_menu_node *auto_still_afmf_stock;
static struct xp5_menu_node  auto_still_afmf_node;
static struct xp5_menu_row   auto_still_afmf_rows[24];
static struct xp5_menu_node *auto_reg160_stock;
static struct xp5_menu_node  auto_reg160_node;
static struct xp5_menu_row   auto_reg160_rows[4];
static struct xp5_menu_node *auto_still_stock;
static struct xp5_menu_node  auto_still_node;
static struct xp5_menu_row   auto_still_rows[8];
static u32                   auto_still_records[8][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_node *auto_reg206_stock;
static struct xp5_menu_node  auto_reg206_node;
static struct xp5_menu_row   auto_reg206_rows[4];
static struct xp5_menu_node *auto_movie_stock;
static struct xp5_menu_node  auto_movie_node;
static struct xp5_menu_row   auto_movie_rows[8];
static u32                   auto_movie_records[8][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_node *auto_qroot_stock;
static struct xp5_menu_node  auto_qroot_node;
static struct xp5_menu_row   auto_qroot_rows[80];
static struct xp5_menu_node *auto_qstill_stock;
static struct xp5_menu_node  auto_qstill_node;
static struct xp5_menu_row   auto_qstill_rows[9];
static u32                   auto_qstill_records[9][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_node *auto_qmovie_stock;
static struct xp5_menu_node  auto_qmovie_node;
static struct xp5_menu_row   auto_qmovie_rows[9];
static u32                   auto_qmovie_records[9][XP5_MENU_RECORD_BYTES / 4];
static u32                   auto_subject_menu_ready;

static _Alignas(16) unsigned char shadow_arena[3072];
static struct xp5_menu_shadow shadow;
static _Alignas(16) unsigned char movie_shadow_arena[3072];
static struct xp5_menu_shadow movie_shadow;
struct fm_menu_subpage {
    struct xp5_menu_node node;
    u32 count;
    struct xp5_menu_row rows[MENU_SUBPAGE_MAX_ROWS + 1];
    u32 records[MENU_SUBPAGE_MAX_ROWS + 1][XP5_MENU_RECORD_BYTES / 4];
};

static struct xp5_menu_shadow_page fujimod_page;
static struct xp5_menu_shadow_page movie_fujimod_page;
static struct xp5_menu_row page_rows[MENU_ROOT_ROWS + 1];
static u32 page_records[MENU_ROOT_ROWS + 1][XP5_MENU_RECORD_BYTES / 4];
static struct fm_menu_subpage sub_pages[MENU_SUBPAGE_COUNT];
static struct xp5_menu_shadow_choice af_choice;
static struct xp5_menu_row choice_rows[AF_PRESET_COUNT + 1];
static u32 choice_records[AF_PRESET_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice model_choice;
static struct xp5_menu_row model_choice_rows[MODEL_OPTION_COUNT + 1];
static u32 model_choice_records[MODEL_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice eye_choice;
static struct xp5_menu_row eye_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 eye_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice paf120_choice;
static struct xp5_menu_row paf120_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 paf120_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice motor_choice;
static struct xp5_menu_row motor_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 motor_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice honest_choice;
static struct xp5_menu_row honest_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 honest_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice smooth_choice;
static struct xp5_menu_row smooth_choice_rows[SMOOTH_OPTION_COUNT + 1];
static u32 smooth_choice_records[SMOOTH_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice lock_choice;
static struct xp5_menu_row lock_choice_rows[LOCK_OPTION_COUNT + 1];
static u32 lock_choice_records[LOCK_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice switch_choice;
static struct xp5_menu_row switch_choice_rows[SWITCH_OPTION_COUNT + 1];
static u32 switch_choice_records[SWITCH_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice boxes_choice;
static struct xp5_menu_row boxes_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 boxes_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice subj_ae_choice;
static struct xp5_menu_row subj_ae_choice_rows[SUBJ_AE_OPTION_COUNT + 1];
static u32 subj_ae_choice_records[SUBJ_AE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice fast_ctrl_choice;
static struct xp5_menu_row fast_ctrl_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 fast_ctrl_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice power_osd_choice;
static struct xp5_menu_row power_osd_choice_rows[POWER_OSD_OPTION_COUNT + 1];
static u32 power_osd_choice_records[POWER_OSD_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice limiter_choice;
static struct xp5_menu_row limiter_choice_rows[LIMITER_OPTION_COUNT + 1];
static u32 limiter_choice_records[LIMITER_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice focus_search_choice;
static struct xp5_menu_row focus_search_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 focus_search_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice dv720_burst_choice;
static struct xp5_menu_row dv720_burst_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 dv720_burst_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice bif_predict_choice;
static struct xp5_menu_row bif_predict_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 bif_predict_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice tele_crop_choice;
static struct xp5_menu_row tele_crop_choice_rows[TELE_CROP_OPTION_COUNT + 1];
static u32 tele_crop_choice_records[TELE_CROP_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice preshot_choice;
static struct xp5_menu_row preshot_choice_rows[PRESHOT_OPTION_COUNT + 1];
static u32 preshot_choice_records[PRESHOT_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice recall_choice;
static struct xp5_menu_row recall_choice_rows[RECALL_OPTION_COUNT + 1];
static u32 recall_choice_records[RECALL_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice portrait_recall_choice;
static struct xp5_menu_row portrait_recall_choice_rows[RECALL_OPTION_COUNT + 1];
static u32 portrait_recall_choice_records[RECALL_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice auto_iso_choice;
static struct xp5_menu_row auto_iso_choice_rows[AUTO_ISO_OPTION_COUNT + 1];
static u32 auto_iso_choice_records[AUTO_ISO_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice ibis_off_choice;
static struct xp5_menu_row ibis_off_choice_rows[IBIS_OFF_OPTION_COUNT + 1];
static u32 ibis_off_choice_records[IBIS_OFF_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice waveform_choice;
static struct xp5_menu_row waveform_choice_rows[WAVEFORM_OPTION_COUNT + 1];
static u32 waveform_choice_records[WAVEFORM_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice false_color_choice;
static struct xp5_menu_row false_color_choice_rows[FALSE_COLOR_OPTION_COUNT + 1];
static u32 false_color_choice_records[FALSE_COLOR_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice log_zebras_choice;
static struct xp5_menu_row log_zebras_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 log_zebras_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice framing_guide_choice;
static struct xp5_menu_row framing_guide_choice_rows[FRAMING_GUIDE_OPTION_COUNT + 1];
static u32 framing_guide_choice_records[FRAMING_GUIDE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice shutter_angle_choice;
static struct xp5_menu_row shutter_angle_choice_rows[SHUTTER_ANGLE_OPTION_COUNT + 1];
static u32 shutter_angle_choice_records[SHUTTER_ANGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice wrap_point_choice;
static struct xp5_menu_row wrap_point_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 wrap_point_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static struct xp5_menu_shadow_choice defocus_519f_choice;
static struct xp5_menu_row defocus_519f_choice_rows[TOGGLE_OPTION_COUNT + 1];
static u32 defocus_519f_choice_records[TOGGLE_OPTION_COUNT + 1][XP5_MENU_RECORD_BYTES / 4];
static u32 configuring;

static struct xp5_menu_shadow_choice *const owned_choices[MENU_CHOICE_COUNT] = {
    &af_choice,
    &model_choice,
    &eye_choice,
    &paf120_choice,
    &motor_choice,
    &honest_choice,
    &smooth_choice,
    &lock_choice,
    &switch_choice,
    &boxes_choice,
    &subj_ae_choice,
    &fast_ctrl_choice,
    &limiter_choice,
    &focus_search_choice,
    &dv720_burst_choice,
    &bif_predict_choice,
    &tele_crop_choice,
    &preshot_choice,
    &recall_choice,
    &portrait_recall_choice,
    &auto_iso_choice,
    &ibis_off_choice,
    &power_osd_choice,
    &waveform_choice,
    &false_color_choice,
    &log_zebras_choice,
    &framing_guide_choice,
    &shutter_angle_choice,
    &wrap_point_choice,
    &defocus_519f_choice,
};

static inline struct xp5_menu_node *active_cursor(void)
{
    return *(struct xp5_menu_node *const volatile *)XH2_MENU_CURSOR;
}

static inline u32 cursor_row(void)
{
    return *(const volatile u32 *)(XH2_MENU_CURSOR + XH2_MENU_CURSOR_ROW_OFFSET);
}

/* ---- Trampoline + late hook helper -------------------------------------- */
struct menu_hook_spec {
    u64 site;
    u32 old;
    u32 link;
    u64 veneer;
};

static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == MENU_TRAMPOLINE_LDR_X16 && slot[1] == MENU_TRAMPOLINE_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

static inline u64 menu_trampoline_slot(u32 index)
{
    return (index < MENU_TRAMPOLINE_BASE_SLOTS)
        ? (MENU_TRAMPOLINE_BASE + MENU_TRAMPOLINE_SIZE * (u64)index)
        : (MENU_TRAMPOLINE_EXT_BASE + MENU_TRAMPOLINE_SIZE * (u64)(index - MENU_TRAMPOLINE_BASE_SLOTS));
}

static int install_hook(u32 index, const struct menu_hook_spec *spec)
{
    FM_FocusPatchResult *tr = &FM_afTuneMenu.trampoline[index];
    FM_FocusPatchResult *hr = &FM_afTuneMenu.hook[index];
    const u64 slot_addr = menu_trampoline_slot(index);
    volatile u32 *slot = (volatile u32 *)slot_addr;
    const u64 page = slot_addr & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = FM_MENU_TRAMP_NOT_WRITABLE;
        return 0;
    }
    if (trampoline_matches(slot, spec->veneer)) {
        tr->word = slot[0];
        tr->result = FM_MENU_TRAMP_ALREADY_WRITTEN;
    } else {
        for (int i = 0; i < 4; ++i) {
            if (slot[i] != 0u) {
                tr->word = slot[i];
                tr->result = FM_MENU_TRAMP_SLOT_NOT_ZERO;
                return 0;
            }
        }
        slot[0] = MENU_TRAMPOLINE_LDR_X16;
        slot[1] = MENU_TRAMPOLINE_BR_X16;
        slot[2] = (u32)spec->veneer;
        slot[3] = (u32)(spec->veneer >> 32);
        FM_FocusPatch_syncCode(slot_addr, MENU_TRAMPOLINE_SIZE);
        tr->word = slot[0];
        tr->result = trampoline_matches(slot, spec->veneer)
                         ? FM_MENU_TRAMP_WRITTEN
                         : FM_MENU_TRAMP_WRITE_FAILED;
        if (tr->result != FM_MENU_TRAMP_WRITTEN)
            return 0;
    }

    const FM_FocusPatchHook hook = {spec->site, slot_addr, spec->old, spec->link};
    FM_FocusPatch_apply(&hook, hr);
    return hr->result == FM_FOCUS_PATCH_WRITTEN ||
           hr->result == FM_FOCUS_PATCH_ALREADY_WRITTEN;
}

/* ---- Naked veneers for cursor stores, validity, UILIB text, choice draw - */
void FM_afMenuCursorStoreSaved(void);
void FM_afMenuCursorStoreParent(void);
void FM_afMenuCursorStoreChild(void);
void FM_afMenuChoiceValidityEntry(void);
void FM_afMenuTextWidth(void);
void FM_afMenuTextHeight(void);
void FM_afMenuTextPitch(void);
void FM_afMenuTextLineCount(void);
void FM_afMenuTextAdv(void);
void FM_afMenuTextUtf16(void);
void FM_afMenuTextLineOff(void);
void FM_afMenuTextLineScales(void);
void FM_afMenuChoiceDrawEntry(void);

#define MAP_CURSOR_ASM(reg) \
    "stp x16, x17, [sp, #-32]!\n" \
    "mrs x16, nzcv\n" \
    "str x16, [sp, #16]\n" \
    "adrp x16, FM_afTuneMenuConfigured\n" \
    "add  x16, x16, :lo12:FM_afTuneMenuConfigured\n" \
    "ldar w17, [x16]\n" \
    "cbz  w17, 3f\n" \
    "adrp x16, FM_afTuneMenuCursorMap\n" \
    "add  x16, x16, :lo12:FM_afTuneMenuCursorMap\n" \
    "1:\n" \
    "ldr  x17, [x16], #16\n" \
    "cbz  x17, 3f\n" \
    "cmp  " reg ", x17\n" \
    "b.ne 1b\n" \
    "ldr  " reg ", [x16, #-8]\n" \
    "3:\n" \
    "ldr  x16, [sp, #16]\n" \
    "msr  nzcv, x16\n" \
    "ldp  x16, x17, [sp], #32\n"

__attribute__((naked)) void FM_afMenuCursorStoreSaved(void)
{
    __asm__ volatile(
        MAP_CURSOR_ASM("x0")
        "str x0, [x3, #0x898]\n"
        "ldr x16, 4f\n"
        "br  x16\n"
        ".balign 8\n"
        "4: .quad 0x02a0166c\n"
    );
}

__attribute__((naked)) void FM_afMenuCursorStoreParent(void)
{
    __asm__ volatile(
        MAP_CURSOR_ASM("x3")
        "str x3, [x0, #0x898]\n"
        "ldr x16, 4f\n"
        "br  x16\n"
        ".balign 8\n"
        "4: .quad 0x02a01724\n"
    );
}

__attribute__((naked)) void FM_afMenuCursorStoreChild(void)
{
    __asm__ volatile(
        MAP_CURSOR_ASM("x4")
        "str x4, [x2, #0x898]\n"
        "ldr x16, 4f\n"
        "br  x16\n"
        ".balign 8\n"
        "4: .quad 0x02a01790\n"
    );
}

static const struct fm_menu_subpage *find_owned_subpage(const struct xp5_menu_node *node)
{
    for (u32 s = 0u; s < MENU_SUBPAGE_COUNT; ++s) {
        if (node == &sub_pages[s].node)
            return &sub_pages[s];
    }
    return 0;
}

static int is_owned_subpage_node(const struct xp5_menu_node *node)
{
    return find_owned_subpage(node) != 0;
}

static int is_owned_choice_node(const struct xp5_menu_node *node)
{
    for (u32 i = 0u; i < MENU_CHOICE_COUNT; ++i) {
        if (node == &owned_choices[i]->node)
            return 1;
    }
    return 0;
}

static const struct xp5_menu_shadow_choice *find_owned_choice(u32 setting)
{
    if (!__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE))
        return 0;
    struct xp5_menu_node *active = active_cursor();
    if (active != &fujimod_page.node &&
        !is_owned_subpage_node(active) &&
        !is_owned_choice_node(active))
        return 0;
    for (u32 i = 0u; i < MENU_CHOICE_COUNT; ++i) {
        if (setting == (u32)owned_choices[i]->node.setting)
            return owned_choices[i];
    }
    return 0;
}

/* 0x02c86350(mode, setting, value) is uiMenu_isAsyncSetting: returning non-zero
 * forces the menu input loops (0x02b3943c, 0x02b3ea88, 0x02b3f720) onto the
 * async 0x31 command path and skips the synchronous 0x02c6e7f4(0x8031) OSD
 * screen switch. Because FM_afMenuChoiceMessage swallows event 0x31 for our
 * owned settings, returning 1 leaves the OSD stuck on the parent submenu screen
 * 0x463 (0x05104160, 1-line white bottom bar) instead of switching to 0x465
 * (0x050ff700, 3-line blue-gray help box). Returning 0 for owned choices runs
 * 0x02c6e7f4(0x8031) immediately on entry and option navigation; returning -1
 * forwards unrelated stock settings untouched to 0x02c86354. */
/* Return addresses (bl + 4) of the menu input loops' calls of 0x02c86350 (0x02b3943c, 0x02b3ea88,
 * 0x02b3f720 and their neighbours; read from the 5.30 image). Only these may get 0 for an owned
 * setting: the OK/decide handler and the publish functions call the same function, and 0 there
 * skips the commit and level change (5.33 camera: empty screen after OK, BACK broken). */
static const u64 choice_loop_returns[] = {
    0x02b39440ul, 0x02b39460ul, 0x02b394f8ul, 0x02b3ea8cul, 0x02b3eb1cul, 0x02b3eb3cul,
    0x02b3f724ul, 0x02b3f744ul, 0x02b3f990ul,
};

int FM_afMenuChoiceValidity(int setting, u32 value, u64 caller)
{
    const struct xp5_menu_shadow_choice *choice = find_owned_choice((u32)setting);
    if (!choice)
        return -1;
    for (u32 i = 0u; i < sizeof choice_loop_returns / sizeof choice_loop_returns[0]; ++i)
        if (caller == choice_loop_returns[i])
            return 0; /* synchronous 0x8031 switch to the 0x465 help layout */
    return (int)(value < choice->count); /* OK / publish: the async path that commits */
}

__attribute__((naked)) void FM_afMenuChoiceValidityEntry(void)
{
    __asm__ volatile(
        "stp x29, x30, [sp, #-48]!\n"
        "stp x0, x1, [sp, #16]\n"
        "str x2, [sp, #32]\n"
        "mov w0, w1\n"
        "mov w1, w2\n"
        "mov x2, x30\n" /* caller: see FM_afMenuChoiceValidity */
        "bl  FM_afMenuChoiceValidity\n"
        "tbnz w0, #31, 1f\n"
        "ldp x29, x30, [sp], #48\n"
        "ret\n"
        "1:\n"
        "ldp x0, x1, [sp, #16]\n"
        "ldr x2, [sp, #32]\n"
        "ldp x29, x30, [sp], #48\n"
        "stp x29, x30, [sp, #-32]!\n"
        "ldr x16, 2f\n"
        "br  x16\n"
        ".balign 8\n"
        "2: .quad 0x02c86354\n"
    );
}

/* Check whether text resource x0 is owned by our custom caption/help tables.
 * On match, falls through with x16 = table index (< 98 captions, 98..126 help);
 * otherwise branches to label 9f.
 *   0x0f2f..0x0f4b -> 98..126 (cursor-gated to FUJIMOD / subpages / owned choices)
 *   0x0f4c..0x0f4e -> 95..97  (cursor-gated the same way; WRAP FOCUS POINT, ENABLE, DISABLE)
 *   0x1331..0x1339 -> 0..8    (0..5 always owned, 6..8 cursor-gated to FUJIMOD / subpages / owned choices)
 *   0x1326..0x132d -> 9..16   (always owned; 0 stock menu refs)
 *   0x131e..0x1324 -> 17..23  (always owned; 0 stock menu refs)
 *   0x1309..0x130c -> 24..27  (always owned; 0 stock menu refs; 0x130c = [AI] AUTO)
 *   0x12f5..0x12f8 -> 28..31  (always owned; 0 stock menu refs)
 *   0x12eb..0x12f2 -> 32..39  (always owned; 0 stock menu refs; SUBJECT AE / FAST CONTROLS / BOXES / POWER OSD)
 *   0x12bb..0x12d7 -> 40..68  (always owned; 0 stock menu refs; BIF / Action / Shoot-Assist toggles)
 *   0x1270..0x1289 -> 69..94  (always owned; 0 stock menu refs; Cinema Overlays, Shutter Angle & Submenus)
 * Uses only AAPCS64 caller-saved scratch registers x9, x10, x16, x17. */
#define CHECK_TEXT_OWNED_ASM \
    "adrp x17, FM_afTuneMenuTextPublished\n" \
    "add  x17, x17, :lo12:FM_afTuneMenuTextPublished\n" \
    "ldar w17, [x17]\n" \
    "cbz  w17, 9f\n" \
    "mov  x16, #0x0f2f\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #34\n" \
    "b.hs 16f\n" \
    "cmp  x16, #33\n" \
    "b.eq 19f\n" \
    "cmp  x16, #29\n" \
    "b.hs 18f\n" \
    "add  x16, x16, #99\n" \
    "b    17f\n" \
    "19:\n" \
    "mov  x16, #128\n" \
    "b    17f\n" \
    "18:\n" \
    "add  x16, x16, #66\n" \
    "b    17f\n" \
    "16:\n" \
    "mov  x16, #0x1270\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #26\n" \
    "b.hs 13f\n" \
    "add  x16, x16, #69\n" \
    "b    8f\n" \
    "13:\n" \
    "mov  x16, #0x12bb\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #29\n" \
    "b.hs 12f\n" \
    "add  x16, x16, #40\n" \
    "b    8f\n" \
    "12:\n" \
    "mov  x16, #0x12eb\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #8\n" \
    "b.hs 10f\n" \
    "add  x16, x16, #32\n" \
    "b    8f\n" \
    "10:\n" \
    "mov  x16, #0x12f5\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #4\n" \
    "b.hs 3f\n" \
    "add  x16, x16, #28\n" \
    "b    8f\n" \
    "3:\n" \
    "mov  x16, #0x1309\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #4\n" \
    "b.hs 0f\n" \
    "add  x16, x16, #24\n" \
    "b    8f\n" \
    "0:\n" \
    "mov  x16, #0x131e\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #7\n" \
    "b.hs 1f\n" \
    "add  x16, x16, #17\n" \
    "b    8f\n" \
    "1:\n" \
    "mov  x16, #0x1326\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #8\n" \
    "b.hs 2f\n" \
    "add  x16, x16, #9\n" \
    "b    8f\n" \
    "2:\n" \
    "mov  x16, #0x1331\n" \
    "sub  x16, x0, x16\n" \
    "cmp  x16, #9\n" \
    "b.hs 9f\n" \
    "cmp  x16, #6\n" \
    "b.lo 8f\n" \
    "17:\n" \
    "ldr  x9, 7f\n" \
    "ldr  x9, [x9]\n" \
    "adrp x10, FM_afTuneMenuPageNode\n" \
    "ldr  x10, [x10, :lo12:FM_afTuneMenuPageNode]\n" \
    "cmp  x9, x10\n" \
    "b.eq 8f\n" \
    "adrp x10, FM_afTuneMenuSubPageNodes\n" \
    "add  x10, x10, :lo12:FM_afTuneMenuSubPageNodes\n" \
    "14:\n" \
    "ldr  x17, [x10], #8\n" \
    "cbz  x17, 15f\n" \
    "cmp  x9, x17\n" \
    "b.eq 8f\n" \
    "b    14b\n" \
    "15:\n" \
    "adrp x10, FM_afTuneMenuChoiceNodes\n" \
    "add  x10, x10, :lo12:FM_afTuneMenuChoiceNodes\n" \
    "11:\n" \
    "ldr  x17, [x10], #8\n" \
    "cbz  x17, 9f\n" \
    "cmp  x9, x17\n" \
    "b.ne 11b\n" \
    "8:\n"

#define DEFINE_TEXT_METRIC_VENEER(name, value, resume_hex) \
__attribute__((naked)) void name(void) \
{ \
    __asm__ volatile( \
        CHECK_TEXT_OWNED_ASM \
        "ldr  x17, 6f\n" \
        "ldr  x17, [x17]\n" \
        "cmp  x0, x17\n" \
        "b.eq 9f\n" \
        "mov  w0, #" #value "\n" \
        "ret\n" \
        "9:\n" \
        "mov  x1, x0\n" \
        "ldr  x16, 5f\n" \
        "br   x16\n" \
        ".balign 8\n" \
        "5: .quad " resume_hex "\n" \
        "6: .quad 0x04ec5e88\n" \
        "7: .quad 0x0242e898\n" \
    ); \
}

DEFINE_TEXT_METRIC_VENEER(FM_afMenuTextWidth,  30, "0x05492464")
DEFINE_TEXT_METRIC_VENEER(FM_afMenuTextHeight, 36, "0x054924e4")
DEFINE_TEXT_METRIC_VENEER(FM_afMenuTextPitch,  48, "0x05492564")
DEFINE_TEXT_METRIC_VENEER(FM_afMenuTextAdv,    50, "0x0549285c")

__attribute__((naked)) void FM_afMenuTextLineCount(void)
{
    __asm__ volatile(
        CHECK_TEXT_OWNED_ASM
        "cmp  x16, #99\n"
        "b.lo 4f\n"
        "sub  x16, x16, #99\n"
        "adrp x17, FM_afTuneMenuHelp\n"
        "add  x17, x17, :lo12:FM_afTuneMenuHelp\n"
        "add  x17, x17, x16, lsl #5\n"
        "ldr  w0, [x17, #24]\n"
        "ret\n"
        "4:\n"
        "mov  w0, #1\n"
        "ret\n"
        "9:\n"
        "mov  x1, x0\n"
        "ldr  x16, 5f\n"
        "br   x16\n"
        ".balign 8\n"
        "5: .quad 0x054925e4\n"
        "7: .quad 0x0242e898\n"
    );
}

__attribute__((naked)) void FM_afMenuTextUtf16(void)
{
    __asm__ volatile(
        CHECK_TEXT_OWNED_ASM
        "cmp  x16, #99\n"
        "b.hs 6f\n"
        "cbnz w1, 4f\n"
        "adrp x17, FM_afTuneMenuCaptions\n"
        "add  x17, x17, :lo12:FM_afTuneMenuCaptions\n"
        "ldr  x0, [x17, x16, lsl #3]\n"
        "ret\n"
        "6:\n"
        "sub  x16, x16, #99\n"
        "adrp x17, FM_afTuneMenuHelp\n"
        "add  x17, x17, :lo12:FM_afTuneMenuHelp\n"
        "add  x17, x17, x16, lsl #5\n"
        "ldr  w9, [x17, #24]\n"
        "cmp  w1, w9\n"
        "b.hs 4f\n"
        "ldr  x0, [x17, w1, uxtw #3]\n"
        "ret\n"
        "4:\n"
        "mov  x0, #0\n"
        "ret\n"
        "9:\n"
        "stp  x29, x30, [sp, #-0x20]!\n"
        "ldr  x16, 5f\n"
        "br   x16\n"
        ".balign 8\n"
        "5: .quad 0x054928d8\n"
        "7: .quad 0x0242e898\n"
    );
}

__attribute__((naked)) void FM_afMenuTextLineOff(void)
{
    __asm__ volatile(
        CHECK_TEXT_OWNED_ASM
        "mov  w0, #0\n"
        "ret\n"
        "9:\n"
        "cmp  w2, #1\n"
        "ldr  x16, 5f\n"
        "br   x16\n"
        ".balign 8\n"
        "5: .quad 0x05492958\n"
        "7: .quad 0x0242e898\n"
    );
}

__attribute__((naked)) void FM_afMenuTextLineScales(void)
{
    __asm__ volatile(
        CHECK_TEXT_OWNED_ASM
        "mov  w16, #0x64\n"
        "strh w16, [x2]\n"
        "strh w16, [x3]\n"
        "ret\n"
        "9:\n"
        "stp  x29, x30, [sp, #-0x30]!\n"
        "ldr  x16, 5f\n"
        "br   x16\n"
        ".balign 8\n"
        "5: .quad 0x054929c4\n"
        "7: .quad 0x0242e898\n"
    );
}

__attribute__((naked)) void FM_afMenuChoiceDrawEntry(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTuneMenuConfigured\n"
        "add  x16, x16, :lo12:FM_afTuneMenuConfigured\n"
        "ldar w17, [x16]\n"
        "cbz  w17, 1f\n"
        "ldr  x16, 3f\n"
        "ldr  x16, [x16]\n"
        "adrp x9, FM_afTuneMenuChoiceNodes\n"
        "add  x9, x9, :lo12:FM_afTuneMenuChoiceNodes\n"
        "5:\n"
        "ldr  x17, [x9], #8\n"
        "cbz  x17, 1f\n"
        "cmp  x16, x17\n"
        "b.ne 5b\n"
        "4:\n"
        "cmp  w1, #0x90\n"
        "b.ne 1f\n"
        "mov  w1, #0x30\n"
        "1:\n"
        "stp  x29, x30, [sp, #-0x120]!\n"
        "ldr  x16, 2f\n"
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x0521b20c\n"
        "3: .quad 0x0242e898\n"
    );
}

/* ---- C menu handlers and lazy configuration ----------------------------- */

static struct xp5_menu_node *stock_registry_lookup(int index)
{
    const struct menu_registry_row *row = (const struct menu_registry_row *)XH2_MENU_REGISTRY;
    for (; row->node; ++row)
        if (row->index == index)
            return row->node;
    return 0;
}

static int apply_af_preset(u32 context, u32 value)
{
    int changed = FM_FocusTune_applyPreset(context, value);
    FM_afTuneMenu.preset_commits++;
    return changed;
}

static int apply_model_choice(u32 context, u32 value)
{
    int changed = FM_FocusDetector_selectFromCard(context, value);
    FM_Persist_subjectModelConfirmed();
    if (changed)
        FM_afTuneMenu.model_commits++;
    return changed;
}

static int apply_option_choice(u32 bit, u32 value)
{
    int changed = FM_FocusTune_applyOption(bit, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_smooth_choice(u32 context, u32 value)
{
    int changed = FM_FocusTune_applySmooth(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_lock_choice(u32 context, u32 value)
{
    int changed = FM_FocusTune_applyLock(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_switch_choice(u32 context, u32 value)
{
    int changed = FM_FocusTune_applySwitch(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_power_osd_choice(u32 context, u32 value)
{
    int changed = FM_FocusTune_applyPowerOsd(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_subj_ae_choice(u32 context, u32 value)
{
    int changed = FM_FocusTune_applySubjectAe(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_limiter_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyLimiter(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_wrap_point_choice(u32 context, u32 value)
{
    int changed = FM_FocusPoint_applyWrap(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_focus_search_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyFocusSearch(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_dv720_burst_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyDv720Burst(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_bif_predict_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyBifPredict(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_tele_crop_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyTeleCrop(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_preshot_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyPreShotRoll(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_recall_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyBirdRecall(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_portrait_recall_choice(u32 context, u32 value)
{
    int changed = FM_BifAction_applyPortraitRecall(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_auto_iso_choice(u32 context, u32 value)
{
    int changed = FM_ShootAssist_applyAutoIso(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_ibis_off_choice(u32 context, u32 value)
{
    int changed = FM_ShootAssist_applyIbisAutoOff(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_waveform_choice(u32 context, u32 value)
{
    int changed = FM_CineOverlay_applyWaveform(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_false_color_choice(u32 context, u32 value)
{
    int changed = FM_CineOverlay_applyFalseColor(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_log_zebras_choice(u32 context, u32 value)
{
    int changed = FM_CineOverlay_applyLogZebras(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_framing_guide_choice(u32 context, u32 value)
{
    int changed = FM_CineOverlay_applyFramingGuide(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static int apply_shutter_angle_choice(u32 context, u32 value)
{
    int changed = FM_CineOverlay_applyShutterAngle(context, value);
    FM_afTuneMenu.option_commits++;
    return changed;
}

static void terminate_record(u32 *record)
{
    for (u32 word = 0u; word < XP5_MENU_RECORD_BYTES / 4u; ++word)
        record[word] = UINT32_MAX;
}

void FM_afMenuRenderEmptyHelp(const void *layout)
{
    typedef void (*render_fn)(const void *);
    if (__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE)) {
        struct xp5_menu_node *active = active_cursor();
        if (is_owned_choice_node(active)) {
            FM_afTuneMenu.suppress_empty_help = 1u;
            return;
        }
        if (FM_afTuneMenu.suppress_empty_help) {
            FM_afTuneMenu.suppress_empty_help = 0u;
            if (active == &fujimod_page.node || is_owned_subpage_node(active))
                return;
        }
    }
    ((render_fn)XH2_FN_CHOICE_HELP_DRAW)(layout);
}

static int install_uilib_hooks(void)
{
    const volatile u8 *ready = (const volatile u8 *)XH2_UILIB_TEXT_READY;
    if (*ready != 1u)
        return -1;
    if (__atomic_load_n(&FM_afTuneMenuTextPublished, __ATOMIC_ACQUIRE))
        return 0;

    const struct menu_hook_spec uilib_specs[MENU_UILIB_HOOKS] = {
        {SITE_UILIB_WIDTH,       OLD_UILIB_WIDTH,       0u, (u64)FM_afMenuTextWidth},
        {SITE_UILIB_HEIGHT,      OLD_UILIB_HEIGHT,      0u, (u64)FM_afMenuTextHeight},
        {SITE_UILIB_PITCH,       OLD_UILIB_PITCH,       0u, (u64)FM_afMenuTextPitch},
        {SITE_UILIB_UTF16,       OLD_UILIB_UTF16,       0u, (u64)FM_afMenuTextUtf16},
        {SITE_CHOICE_DRAW,       OLD_CHOICE_DRAW,       0u, (u64)FM_afMenuChoiceDrawEntry},
        {SITE_CHOICE_EMPTY_HELP, OLD_CHOICE_EMPTY_HELP, 1u, (u64)FM_afMenuRenderEmptyHelp},
        {SITE_UILIB_LINE_COUNT,  OLD_UILIB_LINE_COUNT,  0u, (u64)FM_afMenuTextLineCount},
        {SITE_UILIB_TEXT_ADV,    OLD_UILIB_TEXT_ADV,    0u, (u64)FM_afMenuTextAdv},
        {SITE_UILIB_LINE_OFF,    OLD_UILIB_LINE_OFF,    0u, (u64)FM_afMenuTextLineOff},
        {SITE_UILIB_LINE_SCALES, OLD_UILIB_LINE_SCALES, 0u, (u64)FM_afMenuTextLineScales},
    };
    u32 ok = 0u;
    for (u32 i = 0u; i < MENU_UILIB_HOOKS; ++i) {
        if (install_hook(MENU_ENGINE_HOOKS + i, &uilib_specs[i]))
            ok++;
    }
    FM_afTuneMenu.uilib_hooks_ok = ok;
    if (ok != MENU_UILIB_HOOKS)
        return -1;
    FM_afTuneMenu.uilib_published = 1u;
    __atomic_store_n(&FM_afTuneMenuTextPublished, 1u, __ATOMIC_RELEASE);
    FM_PowerOsd_tryInstall();
    return 0;
}

static void map_cursor_pair(u32 *n, struct xp5_menu_node *stock, struct xp5_menu_node *copy)
{
    if (!stock || !copy || *n + 2u >= 28u)
        return;
    FM_afTuneMenuCursorMap[*n] = stock;
    FM_afTuneMenuCursorMap[*n + 1u] = copy;
    *n += 2u;
    FM_afTuneMenuCursorMap[*n] = 0;
    FM_afTuneMenuCursorMap[*n + 1u] = 0;
}

static int count_node_rows(const struct xp5_menu_node *node, u32 max_rows)
{
    if (!node || !node->children)
        return -1;
    for (u32 i = 0u; i <= max_rows; ++i) {
        if (node->children[i].key == XP5_MENU_END_KEY)
            return (int)i;
    }
    return -1;
}

/* Clone a 6-row stock subject type node (0x620 stills / 0x621 movie) with AUTO first (key=6). */
static int build_auto_type_node(struct xp5_menu_node *dst, struct xp5_menu_row *dst_rows,
                                u32 (*dst_recs)[XP5_MENU_RECORD_BYTES / 4],
                                const struct xp5_menu_node *stock, struct xp5_menu_node *parent)
{
    if (!stock || !stock->records || count_node_rows(stock, 8u) != 6)
        return -1;
    xp5_menu_copy(dst, stock, sizeof *dst);
    dst->parent = parent;
    dst->children = dst_rows;
    dst->records = (unsigned char *)dst_recs;
    static const int order[7] = {6, 0, 1, 2, 3, 4, 5};
    for (u32 i = 0u; i < 7u; ++i)
        dst_rows[i] = (struct xp5_menu_row){.key = order[i], .reserved = 0, .child = 0};
    dst_rows[7] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY, .reserved = 0, .child = 0};

    /* Slot 0: AUTO (plate icon 0x7cb + [AI] AUTO caption 0x130c). Slots 1..6: stock rows 0..5. */
    for (u32 w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
        dst_recs[0][w] = 0u;
    dst_recs[0][2] = XH2_MENU_AUTO_PLATE_ICON; /* u64[1] = 0xff0007cb */
    dst_recs[0][4] = XH2_UILIB_TEXT_AUTO_AI;   /* u64[2] = 0x130c ("[AI] AUTO") */
    for (u32 i = 0u; i < 6u; ++i)
        xp5_menu_copy(dst_recs[1u + i], stock->records + i * XP5_MENU_RECORD_BYTES, XP5_MENU_RECORD_BYTES);
    terminate_record(dst_recs[7]);
    return 0;
}

/* Clone a 7-row stock Q-menu subject grid node (0x622 stills / 0x623 movie) with AUTO first (key=7). */
static int build_auto_q_node(struct xp5_menu_node *dst, struct xp5_menu_row *dst_rows,
                             u32 (*dst_recs)[XP5_MENU_RECORD_BYTES / 4],
                             const struct xp5_menu_node *stock, struct xp5_menu_node *parent)
{
    if (!stock || !stock->records || count_node_rows(stock, 8u) != 7)
        return -1;
    xp5_menu_copy(dst, stock, sizeof *dst);
    dst->parent = parent;
    dst->children = dst_rows;
    dst->records = (unsigned char *)dst_recs;
    static const int order[8] = {7, 0, 1, 2, 3, 4, 5, 6};
    for (u32 i = 0u; i < 8u; ++i)
        dst_rows[i] = (struct xp5_menu_row){.key = order[i], .reserved = 0, .child = 0};
    dst_rows[8] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY, .reserved = 0, .child = 0};

    /* Slot 0: AUTO (keeps stock header u64[0] + boxed 80x48 "AUTO" Q icon 0x250 at u64[4]). */
    for (u32 w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
        dst_recs[0][w] = 0u;
    xp5_menu_copy(&dst_recs[0][0], stock->records, 8u);
    dst_recs[0][8] = XH2_MENU_AUTO_Q_ICON; /* u64[4] = 0xff000250 */
    for (u32 i = 0u; i < 7u; ++i)
        xp5_menu_copy(dst_recs[1u + i], stock->records + i * XP5_MENU_RECORD_BYTES, XP5_MENU_RECORD_BYTES);
    terminate_record(dst_recs[8]);
    return 0;
}

/* Wire shadow-cloned Stills (0x620), Movie (0x621), and Q-Menu (0x622/0x623) SUBJECT AUTO nodes. */
static void configure_auto_subject(u32 *map_len)
{
    struct xp5_menu_node *still_afmf = stock_registry_lookup(115);
    struct xp5_menu_node *reg160 = stock_registry_lookup(160);
    struct xp5_menu_node *reg206 = stock_registry_lookup(206);
    struct xp5_menu_node *qroot = stock_registry_lookup(5);
    if (!still_afmf || !reg160 || !reg206 || !qroot)
        return;

    int afmf_cnt = count_node_rows(still_afmf, 23u);
    int r160_cnt = count_node_rows(reg160, 3u);
    int r206_cnt = count_node_rows(reg206, 3u);
    int qroot_cnt = count_node_rows(qroot, 79u);
    if (afmf_cnt <= 0 || r160_cnt != 2 || r206_cnt != 2 || qroot_cnt <= 0)
        return;

    struct xp5_menu_node *stock_620 = reg160->children[0].child;
    struct xp5_menu_node *stock_621 = reg206->children[0].child;
    if (!stock_620 || stock_620->setting != 0x620 || !stock_621 || stock_621->setting != 0x621)
        return;

    int q622_idx = -1, q623_idx = -1;
    for (int i = 0; i < qroot_cnt; ++i) {
        struct xp5_menu_node *ch = qroot->children[i].child;
        if (qroot->children[i].key == XH2_MENU_SUBJ_STILL_KEY && ch && ch->setting == 0x622)
            q622_idx = i;
        if (qroot->children[i].key == XH2_MENU_SUBJ_MOVIE_KEY && ch && ch->setting == 0x623)
            q623_idx = i;
    }
    if (q622_idx < 0 || q623_idx < 0)
        return;
    struct xp5_menu_node *stock_622 = qroot->children[q622_idx].child;
    struct xp5_menu_node *stock_623 = qroot->children[q623_idx].child;

    /* 1. Build shadow clones of the 4 leaf subject nodes. */
    if (build_auto_type_node(&auto_still_node, auto_still_rows, auto_still_records,
                             stock_620, &auto_reg160_node) != 0)
        return;
    if (build_auto_type_node(&auto_movie_node, auto_movie_rows, auto_movie_records,
                             stock_621, &auto_reg206_node) != 0)
        return;
    if (build_auto_q_node(&auto_qstill_node, auto_qstill_rows, auto_qstill_records,
                          stock_622, &auto_qroot_node) != 0)
        return;
    if (build_auto_q_node(&auto_qmovie_node, auto_qmovie_rows, auto_qmovie_records,
                          stock_623, &auto_qroot_node) != 0)
        return;

    /* 2. Shadow Still AF/MF SETTING (reg[115]) and reg[160] -> auto_still_node (0x620). */
    xp5_menu_copy(&auto_still_afmf_node, still_afmf, sizeof auto_still_afmf_node);
    xp5_menu_copy(auto_still_afmf_rows, still_afmf->children,
                  sizeof auto_still_afmf_rows[0] * (size_t)(afmf_cnt + 1));
    auto_still_afmf_node.parent = shadow.copy[0];
    auto_still_afmf_node.children = auto_still_afmf_rows;
    for (int i = 0; i < afmf_cnt; ++i) {
        if (auto_still_afmf_rows[i].child == reg160)
            auto_still_afmf_rows[i].child = &auto_reg160_node;
    }
    for (u32 i = 0u; i <= XP5_MENU_MAX_ROWS; ++i) {
        if (shadow.copy[0]->children[i].key == XP5_MENU_END_KEY)
            break;
        if (shadow.copy[0]->children[i].key == XH2_MENU_STILL_AFMF_KEY &&
            shadow.copy[0]->children[i].child == still_afmf) {
            shadow.copy[0]->children[i].child = &auto_still_afmf_node;
            break;
        }
    }
    xp5_menu_copy(&auto_reg160_node, reg160, sizeof auto_reg160_node);
    xp5_menu_copy(auto_reg160_rows, reg160->children, sizeof auto_reg160_rows[0] * 3u);
    auto_reg160_node.parent = &auto_still_afmf_node;
    auto_reg160_node.children = auto_reg160_rows;
    auto_reg160_rows[0].child = &auto_still_node;

    /* 3. Shadow Movie reg[206] -> auto_movie_node (0x621) inside movie_shadow.copy[1]. */
    xp5_menu_copy(&auto_reg206_node, reg206, sizeof auto_reg206_node);
    xp5_menu_copy(auto_reg206_rows, reg206->children, sizeof auto_reg206_rows[0] * 3u);
    auto_reg206_node.parent = movie_shadow.levels >= 2u ? movie_shadow.copy[1] : reg206->parent;
    auto_reg206_node.children = auto_reg206_rows;
    auto_reg206_rows[0].child = &auto_movie_node;
    if (movie_shadow.levels >= 2u) {
        struct xp5_menu_node *mtab = movie_shadow.copy[1];
        for (u32 i = 0u; i <= XP5_MENU_MAX_ROWS; ++i) {
            if (mtab->children[i].key == XP5_MENU_END_KEY)
                break;
            if (mtab->children[i].child == reg206) {
                mtab->children[i].child = &auto_reg206_node;
                break;
            }
        }
    }

    /* 4. Shadow Q-Menu root reg[5] -> auto_qstill_node (0x622) & auto_qmovie_node (0x623). */
    xp5_menu_copy(&auto_qroot_node, qroot, sizeof auto_qroot_node);
    xp5_menu_copy(auto_qroot_rows, qroot->children,
                  sizeof auto_qroot_rows[0] * (size_t)(qroot_cnt + 1));
    auto_qroot_node.children = auto_qroot_rows;
    auto_qroot_rows[q622_idx].child = &auto_qstill_node;
    auto_qroot_rows[q623_idx].child = &auto_qmovie_node;

    auto_still_afmf_stock = still_afmf;
    auto_reg160_stock = reg160;
    auto_still_stock = stock_620;
    auto_reg206_stock = reg206;
    auto_movie_stock = stock_621;
    auto_qroot_stock = qroot;
    auto_qstill_stock = stock_622;
    auto_qmovie_stock = stock_623;

    map_cursor_pair(map_len, still_afmf, &auto_still_afmf_node);
    map_cursor_pair(map_len, reg160, &auto_reg160_node);
    map_cursor_pair(map_len, stock_620, &auto_still_node);
    map_cursor_pair(map_len, reg206, &auto_reg206_node);
    map_cursor_pair(map_len, stock_621, &auto_movie_node);
    map_cursor_pair(map_len, qroot, &auto_qroot_node);
    map_cursor_pair(map_len, stock_622, &auto_qstill_node);
    map_cursor_pair(map_len, stock_623, &auto_qmovie_node);
    auto_subject_menu_ready = 1u;
}

static int configure_menu(void)
{
    struct xp5_menu_node *root = stock_registry_lookup(0);
    struct xp5_menu_node *movie_root = stock_registry_lookup(1);
    const struct xp5_menu_node *page_layout = stock_registry_lookup(XH2_MENU_PAGE_TEMPLATE);
    const struct xp5_menu_node *subpage_layout = stock_registry_lookup(XH2_MENU_SUBPAGE_TEMPLATE);
    const struct xp5_menu_node *choice_layout = stock_registry_lookup(XH2_MENU_CHOICE_TEMPLATE);
    if (!root || !page_layout || !subpage_layout || !choice_layout)
        return -1;
    if (install_uilib_hooks() != 0)
        return -1;

    shadow.arena = shadow_arena;
    shadow.capacity = sizeof shadow_arena;
    static const struct xp5_menu_page_layout shooting = {
        .tab_key = XH2_MENU_SHOOTING_KEY,
        .page_key = XH2_MENU_PAGE_KEY,
        .row_key = XH2_MENU_IDENTITY_KEY,
        .template_index = XH2_MENU_PAGE_TEMPLATE,
    };
    const u32 base = XH2_UILIB_TEXT_FIRST;
    if (xp5_menu_attach_page(&shadow, &fujimod_page, root, page_layout, &shooting,
                                 base + CAP_TITLE, base + CAP_VERSION))
        return -1;

    /* Attach the same FUJIMOD page under Movie Root 1 > AF/MF SETTING (tab key 287). */
    movie_shadow.arena = movie_shadow_arena;
    movie_shadow.capacity = sizeof movie_shadow_arena;
    movie_shadow.levels = 0u;
    movie_shadow.used = 0u;
    if (movie_root) {
        static const struct xp5_menu_page_layout movie_af = {
            .tab_key = XH2_MENU_MOVIE_AF_KEY,
            .page_key = XH2_MENU_PAGE_KEY,
            .row_key = XH2_MENU_IDENTITY_KEY,
            .template_index = XH2_MENU_PAGE_TEMPLATE,
        };
        if (xp5_menu_attach_page(&movie_shadow, &movie_fujimod_page, movie_root, page_layout,
                                 &movie_af, base + CAP_TITLE, base + CAP_VERSION) == 0) {
            struct xp5_menu_node *mtab = movie_shadow.copy[1];
            for (u32 i = 0u; i <= XP5_MENU_MAX_ROWS; ++i) {
                if (mtab->children[i].key == XH2_MENU_PAGE_KEY) {
                    mtab->children[i].child = &fujimod_page.node;
                    break;
                }
                if (mtab->children[i].key == XP5_MENU_END_KEY)
                    break;
            }
        }
    }

    const u32 obase = XH2_UILIB_TEXT_OPT_FIRST;
    const u32 option_labels[AF_PRESET_COUNT] = {
        base + CAP_OFF,
        base + CAP_BUGFIXES,
        base + CAP_FAST60,
        base + CAP_ACTION_S4,
        base + CAP_ADAPTIVE,
        base + CAP_PORTRAIT_S5,
        obase + 1u, /* VIDEO SMOOTH */
    };
    af_choice = (struct xp5_menu_shadow_choice){
        .count = AF_PRESET_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentPreset,
        .apply = apply_af_preset,
    };
    if (xp5_menu_build_choice(&af_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_AF_SETTING, base + CAP_AF_TUNING,
                             option_labels, choice_rows, choice_records))
        return -1;

    const u32 mbase = XH2_UILIB_TEXT_MODEL_FIRST;
    const u32 model_labels[MODEL_OPTION_COUNT] = {
        mbase + 1u, /* STOCK */
        mbase + 2u, /* XP5 GEN 2 */
        mbase + 3u, /* CUSTOM 60HZ */
    };
    model_choice = (struct xp5_menu_shadow_choice){
        .count = MODEL_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusDetector_currentMode,
        .apply = apply_model_choice,
    };
    if (xp5_menu_build_choice(&model_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_MODEL_SETTING, mbase,
                             model_labels, model_choice_rows, model_choice_records))
        return -1;

    const u32 off_on_labels[TOGGLE_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        obase + 5u,     /* ON */
    };
    const u32 stock_full_labels[TOGGLE_OPTION_COUNT] = {
        mbase + 1u,     /* STOCK */
        obase + 6u,     /* FULL */
    };

    eye_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_EYE_GRID3X3,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&eye_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_EYE_SETTING, obase + 2u,
                             off_on_labels, eye_choice_rows, eye_choice_records))
        return -1;

    paf120_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_PAF120,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&paf120_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_PAF120_SETTING, obase + 3u,
                             off_on_labels, paf120_choice_rows, paf120_choice_records))
        return -1;

    motor_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_MOTOR_FULL,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&motor_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_MOTOR_SETTING, obase + 4u,
                             stock_full_labels, motor_choice_rows, motor_choice_records))
        return -1;

    honest_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_HONEST_BOX,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&honest_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_HONEST_BOX_SETTING, obase + 0u,
                             off_on_labels, honest_choice_rows, honest_choice_records))
        return -1;

    const u32 sbase = XH2_UILIB_TEXT_SMOOTH_FIRST;
    const u32 smooth_labels[SMOOTH_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        sbase + 1u,     /* GENTLE */
        sbase + 2u,     /* S-CURVE */
        sbase + 3u,     /* CINE SLOW */
    };
    smooth_choice = (struct xp5_menu_shadow_choice){
        .count = SMOOTH_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentSmooth,
        .apply = apply_smooth_choice,
    };
    if (xp5_menu_build_choice(&smooth_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_SMOOTH_SETTING, sbase,
                             smooth_labels, smooth_choice_rows, smooth_choice_records))
        return -1;

    const u32 lbase = XH2_UILIB_TEXT_LOCK_FIRST;
    const u32 lock_labels[LOCK_OPTION_COUNT] = {
        mbase + 1u, /* STOCK */
        lbase + 1u, /* STICKY */
        lbase + 2u, /* VERY STICKY */
    };
    lock_choice = (struct xp5_menu_shadow_choice){
        .count = LOCK_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentLock,
        .apply = apply_lock_choice,
    };
    if (xp5_menu_build_choice(&lock_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_LOCK_SETTING, lbase,
                             lock_labels, lock_choice_rows, lock_choice_records))
        return -1;

    const u32 swbase = XH2_UILIB_TEXT_SWITCH_FIRST;
    const u32 switch_labels[SWITCH_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        swbase + 1u,    /* STICK PUSH */
        swbase + 2u,    /* STICK L/R */
        swbase + 3u,    /* AE-L */
    };
    switch_choice = (struct xp5_menu_shadow_choice){
        .count = SWITCH_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentSwitch,
        .apply = apply_switch_choice,
    };
    if (xp5_menu_build_choice(&switch_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_SWITCH_SETTING, swbase,
                             switch_labels, switch_choice_rows, switch_choice_records))
        return -1;

    boxes_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_SUBJ_BOXES,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&boxes_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_BOXES_SETTING, XH2_UILIB_TEXT_BOXES,
                             off_on_labels, boxes_choice_rows, boxes_choice_records))
        return -1;

    const u32 aebase = XH2_UILIB_TEXT_AE_FIRST;
    const u32 subj_ae_labels[SUBJ_AE_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        aebase + 1u,    /* SUBJECT */
        aebase + 2u,    /* HL PROTECT */
    };
    subj_ae_choice = (struct xp5_menu_shadow_choice){
        .count = SUBJ_AE_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentSubjectAe,
        .apply = apply_subj_ae_choice,
    };
    if (xp5_menu_build_choice(&subj_ae_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_SUBJ_AE_SETTING, aebase,
                             subj_ae_labels, subj_ae_choice_rows, subj_ae_choice_records))
        return -1;

    fast_ctrl_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_FAST_CTRL,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&fast_ctrl_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_FAST_CTRL_SETTING, XH2_UILIB_TEXT_FAST_CTRL,
                             off_on_labels, fast_ctrl_choice_rows, fast_ctrl_choice_records))
        return -1;

    const u32 bbase = XH2_UILIB_TEXT_BIF_FIRST; /* 0x12bb..0x12cd */
    const u32 limiter_labels[LIMITER_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        bbase + 1u,     /* 5M - INF */
        bbase + 2u,     /* 10M - INF */
        bbase + 3u,     /* HERE - INF */
        bbase + 4u,     /* NEAR - HERE */
    };
    limiter_choice = (struct xp5_menu_shadow_choice){
        .count = LIMITER_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentLimiter,
        .apply = apply_limiter_choice,
    };
    if (xp5_menu_build_choice(&limiter_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_LIMITER_SETTING, bbase + 0u,
                             limiter_labels, limiter_choice_rows, limiter_choice_records))
        return -1;

    focus_search_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentFocusSearch,
        .apply = apply_focus_search_choice,
    };
    if (xp5_menu_build_choice(&focus_search_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_FOCUS_SEARCH_SETTING, bbase + 5u,
                             off_on_labels, focus_search_choice_rows, focus_search_choice_records))
        return -1;

    const u32 burst_labels[TOGGLE_OPTION_COUNT] = {
        mbase + 1u, /* STOCK */
        bbase + 7u, /* 100% */
    };
    dv720_burst_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentDv720Burst,
        .apply = apply_dv720_burst_choice,
    };
    if (xp5_menu_build_choice(&dv720_burst_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_DV720_BURST_SET, bbase + 6u,
                             burst_labels, dv720_burst_choice_rows, dv720_burst_choice_records))
        return -1;

    bif_predict_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentBifPredict,
        .apply = apply_bif_predict_choice,
    };
    if (xp5_menu_build_choice(&bif_predict_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_BIF_PRED_SETTING, bbase + 8u,
                             off_on_labels, bif_predict_choice_rows, bif_predict_choice_records))
        return -1;

    const u32 tele_labels[TELE_CROP_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        bbase + 10u,    /* 2X TRACK */
        bbase + 11u,    /* 2X ALWAYS */
    };
    tele_crop_choice = (struct xp5_menu_shadow_choice){
        .count = TELE_CROP_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentTeleCrop,
        .apply = apply_tele_crop_choice,
    };
    if (xp5_menu_build_choice(&tele_crop_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_TELE_CROP_SETTING, bbase + 9u,
                             tele_labels, tele_crop_choice_rows, tele_crop_choice_records))
        return -1;

    const u32 preshot_labels[PRESHOT_OPTION_COUNT] = {
        mbase + 1u,  /* STOCK */
        bbase + 13u, /* 2.0 SEC */
        bbase + 14u, /* 3.0 SEC */
    };
    preshot_choice = (struct xp5_menu_shadow_choice){
        .count = PRESHOT_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentPreShotRoll,
        .apply = apply_preshot_choice,
    };
    if (xp5_menu_build_choice(&preshot_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_PRESHOT_SETTING, bbase + 12u,
                             preshot_labels, preshot_choice_rows, preshot_choice_records))
        return -1;

    const u32 recall_labels[RECALL_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        bbase + 16u,    /* AE-L HOLD */
        bbase + 17u,    /* AF-ON HOLD */
        bbase + 18u,    /* STICK HOLD */
    };
    recall_choice = (struct xp5_menu_shadow_choice){
        .count = RECALL_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentBirdRecall,
        .apply = apply_recall_choice,
    };
    if (xp5_menu_build_choice(&recall_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_RECALL_SETTING, bbase + 15u,
                             recall_labels, recall_choice_rows, recall_choice_records))
        return -1;

    portrait_recall_choice = (struct xp5_menu_shadow_choice){
        .count = RECALL_OPTION_COUNT,
        .context = 0u,
        .current = FM_BifAction_currentPortraitRecall,
        .apply = apply_portrait_recall_choice,
    };
    if (xp5_menu_build_choice(&portrait_recall_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_PORTRAIT_RECALL_SET, bbase + 28u,
                             recall_labels, portrait_recall_choice_rows, portrait_recall_choice_records))
        return -1;

    const u32 auto_iso_labels[AUTO_ISO_OPTION_COUNT] = {
        mbase + 1u,  /* STOCK */
        bbase + 20u, /* 1/1F 4000 */
        bbase + 21u, /* 1/2F */
        bbase + 22u, /* 1/3F */
        bbase + 23u, /* 1/4F */
    };
    auto_iso_choice = (struct xp5_menu_shadow_choice){
        .count = AUTO_ISO_OPTION_COUNT,
        .context = 0u,
        .current = FM_ShootAssist_currentAutoIso,
        .apply = apply_auto_iso_choice,
    };
    if (xp5_menu_build_choice(&auto_iso_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_AUTO_ISO_SETTING, bbase + 19u,
                             auto_iso_labels, auto_iso_choice_rows, auto_iso_choice_records))
        return -1;

    const u32 ibis_off_labels[IBIS_OFF_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        bbase + 25u,    /* >1/1000 */
        bbase + 26u,    /* >1/2000 */
        bbase + 27u,    /* >1/4000 */
    };
    ibis_off_choice = (struct xp5_menu_shadow_choice){
        .count = IBIS_OFF_OPTION_COUNT,
        .context = 0u,
        .current = FM_ShootAssist_currentIbisAutoOff,
        .apply = apply_ibis_off_choice,
    };
    if (xp5_menu_build_choice(&ibis_off_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_IBIS_OFF_SETTING, bbase + 24u,
                             ibis_off_labels, ibis_off_choice_rows, ibis_off_choice_records))
        return -1;

    const u32 pbase = XH2_UILIB_TEXT_POWER_FIRST;
    const u32 power_osd_labels[POWER_OSD_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        pbase + 1u,     /* COMPACT */
        pbase + 2u,     /* DETAILED */
    };
    power_osd_choice = (struct xp5_menu_shadow_choice){
        .count = POWER_OSD_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusTune_currentPowerOsd,
        .apply = apply_power_osd_choice,
    };
    if (xp5_menu_build_choice(&power_osd_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_POWER_OSD_SETTING, pbase,
                             power_osd_labels, power_osd_choice_rows, power_osd_choice_records))
        return -1;

    const u32 cbase = XH2_UILIB_TEXT_CINE_FIRST; /* 0x1270..0x1283 */
    const u32 waveform_labels[WAVEFORM_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        cbase + 1u,     /* LUMA */
        cbase + 2u,     /* RGB PARADE */
    };
    waveform_choice = (struct xp5_menu_shadow_choice){
        .count = WAVEFORM_OPTION_COUNT,
        .context = 0u,
        .current = FM_CineOverlay_currentWaveform,
        .apply = apply_waveform_choice,
    };
    if (xp5_menu_build_choice(&waveform_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_WAVEFORM_SETTING, cbase + 0u,
                             waveform_labels, waveform_choice_rows, waveform_choice_records))
        return -1;

    const u32 false_color_labels[FALSE_COLOR_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        cbase + 4u,     /* REC.709 */
        cbase + 5u,     /* F-LOG2 */
    };
    false_color_choice = (struct xp5_menu_shadow_choice){
        .count = FALSE_COLOR_OPTION_COUNT,
        .context = 0u,
        .current = FM_CineOverlay_currentFalseColor,
        .apply = apply_false_color_choice,
    };
    if (xp5_menu_build_choice(&false_color_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_FALSE_COLOR_SET, cbase + 3u,
                             false_color_labels, false_color_choice_rows, false_color_choice_records))
        return -1;

    log_zebras_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_CineOverlay_currentLogZebras,
        .apply = apply_log_zebras_choice,
    };
    if (xp5_menu_build_choice(&log_zebras_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_LOG_ZEBRAS_SETTING, cbase + 6u,
                             off_on_labels, log_zebras_choice_rows, log_zebras_choice_records))
        return -1;

    const u32 framing_guide_labels[FRAMING_GUIDE_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        cbase + 8u,     /* 2.39:1 */
        cbase + 9u,     /* 1.85:1 */
        cbase + 10u,    /* 16:9 */
        cbase + 11u,    /* 4:5 VERT */
        cbase + 12u,    /* 9:16 VERT */
    };
    framing_guide_choice = (struct xp5_menu_shadow_choice){
        .count = FRAMING_GUIDE_OPTION_COUNT,
        .context = 0u,
        .current = FM_CineOverlay_currentFramingGuide,
        .apply = apply_framing_guide_choice,
    };
    if (xp5_menu_build_choice(&framing_guide_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_FRAMING_GUIDE_SET, cbase + 7u,
                             framing_guide_labels, framing_guide_choice_rows, framing_guide_choice_records))
        return -1;

    const u32 shutter_angle_labels[SHUTTER_ANGLE_OPTION_COUNT] = {
        base + CAP_OFF, /* OFF */
        cbase + 14u,    /* 180° */
        cbase + 15u,    /* 90° */
        cbase + 16u,    /* 144° */
        cbase + 17u,    /* 172.8° */
        cbase + 18u,    /* 270° */
        cbase + 19u,    /* 360° */
    };
    shutter_angle_choice = (struct xp5_menu_shadow_choice){
        .count = SHUTTER_ANGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_CineOverlay_currentShutterAngle,
        .apply = apply_shutter_angle_choice,
    };
    if (xp5_menu_build_choice(&shutter_angle_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_SHUTTER_ANGLE_SET, cbase + 13u,
                             shutter_angle_labels, shutter_angle_choice_rows, shutter_angle_choice_records))
        return -1;

    const u32 wrap_point_labels[TOGGLE_OPTION_COUNT] = {
        XH2_UILIB_TEXT_WRAP_POINT + 1u, /* ENABLE */
        XH2_UILIB_TEXT_WRAP_POINT + 2u, /* DISABLE */
    };
    wrap_point_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = 0u,
        .current = FM_FocusPoint_currentWrap,
        .apply = apply_wrap_point_choice,
    };
    if (xp5_menu_build_choice(&wrap_point_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_WRAP_POINT_SETTING, XH2_UILIB_TEXT_WRAP_POINT,
                             wrap_point_labels, wrap_point_choice_rows, wrap_point_choice_records))
        return -1;

    defocus_519f_choice = (struct xp5_menu_shadow_choice){
        .count = TOGGLE_OPTION_COUNT,
        .context = FM_FOCUS_OPT_DEFOCUS_519F,
        .current = FM_FocusTune_currentOption,
        .apply = apply_option_choice,
    };
    if (xp5_menu_build_choice(&defocus_519f_choice, choice_layout, &fujimod_page.node,
                             XH2_MENU_DEFOCUS_519F_SET, XH2_UILIB_TEXT_DEFOCUS_519F,
                             off_on_labels, defocus_519f_choice_rows, defocus_519f_choice_records))
        return -1;

    /* Logical FUJIMOD submenu hierarchy (root + 6 single-screen submenus, zero pagination):
     *   FUJIMOD (7 rows: FUJIMOD 0.0.1 + 6 submenus)
     *     ├── AUTOFOCUS         (6): AF-C TUNING, 120HZ BOOST PAF, AF-C MOTOR SPD,
     *     │                          EYE-AF & 3X3, HONEST AF BOX, FOCUS SMOOTH
     *     ├── SUBJECT & AI      (4): SUBJECT MODEL, SUBJECT LOCK, SUBJECT SWITCH, SUBJECT BOXES
     *     ├── ACTION & RECALL   (8): FOCUS LIMITER, FOCUS SEARCH, BIF PREDICT, DV720 BURST,
     *     │                          DV720 TELE-CROP, PRE-SHOT ROLL, BIRD RECALL, PORTRAIT RECALL
     *     ├── EXPOSURE & IBIS   (3): SUBJECT AE, AUTO-ISO MIN, IBIS AUTO-OFF
     *     ├── CINEMA & OVERLAYS (5): WAVEFORM, FALSE COLOR, LOG ZEBRAS, FRAMING GUIDE, SHUTTER ANGLE
     *     └── BODY & TELEMETRY  (2): FAST CONTROLS, POWER OSD */
    const u32 smbase = XH2_UILIB_TEXT_SUBMENU_FIRST; /* 0x1284..0x1289 */
    const u32 hbase = XH2_UILIB_HELP_FIRST;          /* 0x0f2f..0x0f4a */
    const struct {
        u32 title_id;
        u32 count;
        struct xp5_menu_shadow_choice *choices[MENU_SUBPAGE_MAX_ROWS];
        u32 labels[MENU_SUBPAGE_MAX_ROWS];
        u32 help_ids[MENU_SUBPAGE_MAX_ROWS];
    } groups[MENU_SUBPAGE_COUNT] = {
        {
            smbase + 0u, 8u,
            {&af_choice, &paf120_choice, &motor_choice, &eye_choice, &honest_choice, &smooth_choice,
             &wrap_point_choice, &defocus_519f_choice},
            {base + CAP_AF_TUNING, obase + 3u, obase + 4u, obase + 2u, obase + 0u, sbase,
             XH2_UILIB_TEXT_WRAP_POINT, XH2_UILIB_TEXT_DEFOCUS_519F},
            {hbase + HELP_AF_TUNING, hbase + HELP_PAF120, hbase + HELP_MOTOR_SPD,
             hbase + HELP_EYE_GRID, hbase + HELP_HONEST_BOX, hbase + HELP_FOCUS_SMOOTH,
             hbase + HELP_WRAP_POINT, XH2_UILIB_HELP_DEFOCUS_519F},
        },
        {
            smbase + 1u, 4u,
            {&model_choice, &lock_choice, &switch_choice, &boxes_choice},
            {mbase, lbase, swbase, XH2_UILIB_TEXT_BOXES},
            {hbase + HELP_SUBJECT_MODEL, hbase + HELP_SUBJECT_LOCK,
             hbase + HELP_SUBJECT_SWITCH, hbase + HELP_SUBJECT_BOXES},
        },
        {
            smbase + 2u, 8u,
            {&limiter_choice, &focus_search_choice, &bif_predict_choice, &dv720_burst_choice,
             &tele_crop_choice, &preshot_choice, &recall_choice, &portrait_recall_choice},
            {bbase + 0u, bbase + 5u, bbase + 8u, bbase + 6u,
             bbase + 9u, bbase + 12u, bbase + 15u, bbase + 28u},
            {hbase + HELP_FOCUS_LIMITER, hbase + HELP_FOCUS_SEARCH, hbase + HELP_BIF_PREDICT,
             hbase + HELP_DV720_BURST, hbase + HELP_TELE_CROP, hbase + HELP_PRESHOT_ROLL,
             hbase + HELP_BIRD_RECALL, hbase + HELP_PORTRAIT_RECALL},
        },
        {
            smbase + 3u, 3u,
            {&subj_ae_choice, &auto_iso_choice, &ibis_off_choice},
            {aebase, bbase + 19u, bbase + 24u},
            {hbase + HELP_SUBJECT_AE, hbase + HELP_AUTO_ISO, hbase + HELP_IBIS_OFF},
        },
        {
            smbase + 4u, 5u,
            {&waveform_choice, &false_color_choice, &log_zebras_choice,
             &framing_guide_choice, &shutter_angle_choice},
            {cbase + 0u, cbase + 3u, cbase + 6u, cbase + 7u, cbase + 13u},
            {hbase + HELP_WAVEFORM, hbase + HELP_FALSE_COLOR, hbase + HELP_LOG_ZEBRAS,
             hbase + HELP_FRAMING_GUIDE, hbase + HELP_SHUTTER_ANGLE},
        },
        {
            smbase + 5u, 2u,
            {&fast_ctrl_choice, &power_osd_choice},
            {XH2_UILIB_TEXT_FAST_CTRL, pbase},
            {hbase + HELP_FAST_CTRL, hbase + HELP_POWER_OSD},
        },
    };

    /* Populate the flat owned-choice list for choice-draw / text-gating veneers. */
    for (u32 i = 0u; i < MENU_CHOICE_COUNT; ++i)
        FM_afTuneMenuChoiceNodes[i] = &owned_choices[i]->node;
    FM_afTuneMenuChoiceNodes[MENU_CHOICE_COUNT] = 0;

    /* Build root FUJIMOD page: row 0 = FUJIMOD 0.0.1, rows 1..6 = 6 submenus. */
    page_rows[0] = fujimod_page.rows[0];
    xp5_menu_copy(page_records[0], fujimod_page.records[0], XP5_MENU_RECORD_BYTES);

    for (u32 s = 0u; s < MENU_SUBPAGE_COUNT; ++s) {
        struct fm_menu_subpage *sp = &sub_pages[s];
        xp5_menu_copy(&sp->node, subpage_layout, sizeof sp->node);
        sp->node.setting = fujimod_page.node.setting; /* 0xa (submenu page, cancel -> 0x17) */
        sp->node.parent = &fujimod_page.node;
        sp->node.children = sp->rows;
        sp->node.records = (unsigned char *)sp->records;
        sp->count = groups[s].count;

        for (u32 j = 0u; j < groups[s].count; ++j) {
            struct xp5_menu_shadow_choice *ch = groups[s].choices[j];
            ch->node.parent = &sp->node;
            /* Match stock help-enabled choice templates (reg[167]/169/175/184: rpp=5)
             * so 6-7 option choices paginate cleanly above the y=300..441 help box. */
            ch->node.rows_per_page = 5;
            for (u32 v = 0u; v < ch->count; ++v) {
                u32 *rec = (u32 *)(ch->node.records + v * XP5_MENU_RECORD_BYTES);
                rec[6] = groups[s].help_ids[j];
                rec[7] = 0u;
            }
            sp->rows[j] = (struct xp5_menu_row){
                .key = ch->node.setting,
                .child = &ch->node,
            };
            for (u32 w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
                sp->records[j][w] = 0u;
            sp->records[j][0] = groups[s].title_id;
            sp->records[j][4] = groups[s].labels[j];
        }
        sp->rows[groups[s].count] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY};
        terminate_record(sp->records[groups[s].count]);

        FM_afTuneMenuSubPageNodes[s] = &sp->node;
        page_rows[1u + s] = (struct xp5_menu_row){
            .key = XH2_MENU_SUBPAGE_KEY_BASE + (int32_t)s,
            .child = &sp->node,
        };
        for (u32 w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
            page_records[1u + s][w] = 0u;
        page_records[1u + s][0] = base + CAP_TITLE;
        page_records[1u + s][4] = groups[s].title_id;
    }
    FM_afTuneMenuSubPageNodes[MENU_SUBPAGE_COUNT] = 0;
    page_rows[MENU_ROOT_ROWS] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY};
    terminate_record(page_records[MENU_ROOT_ROWS]);
    fujimod_page.node.children = page_rows;
    fujimod_page.node.records = (unsigned char *)page_records;

    u32 map_len = 0u;
    FM_afTuneMenuCursorMap[0] = 0;
    FM_afTuneMenuCursorMap[1] = 0;
    map_cursor_pair(&map_len, shadow.stock[0], shadow.copy[0]);
    map_cursor_pair(&map_len, shadow.stock[1], shadow.copy[1]);
    if (movie_shadow.levels >= 2u) {
        map_cursor_pair(&map_len, movie_shadow.stock[0], movie_shadow.copy[0]);
        map_cursor_pair(&map_len, movie_shadow.stock[1], movie_shadow.copy[1]);
    }
    configure_auto_subject(&map_len);
    FM_afTuneMenuPageNode = &fujimod_page.node;
    FM_afTuneMenu.configured = 1u;
    return 0;
}

struct xp5_menu_node *FM_afMenuRegistryLookup(int index)
{
    if (!__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE) &&
        !__atomic_exchange_n(&configuring, 1u, __ATOMIC_ACQUIRE)) {
        if (!__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_RELAXED) && configure_menu() == 0)
            __atomic_store_n(&FM_afTuneMenuConfigured, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&configuring, 0u, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE)) {
        struct xp5_menu_node *active = active_cursor();
        const struct fm_menu_subpage *sub = find_owned_subpage(active);
        if (active == &fujimod_page.node) {
            if (index == fujimod_page.node.index)
                return &fujimod_page.node;
            u32 row = cursor_row();
            if (row >= 1u && row <= MENU_SUBPAGE_COUNT &&
                index == sub_pages[row - 1u].node.index)
                return &sub_pages[row - 1u].node;
        } else if (sub) {
            if (index == sub->node.index)
                return active;
            if (index == fujimod_page.node.index)
                return &fujimod_page.node;
            u32 row = cursor_row();
            if (row < sub->count && sub->rows[row].child &&
                index == sub->rows[row].child->index)
                return sub->rows[row].child;
        } else if (is_owned_choice_node(active)) {
            if (index == active->index)
                return active;
            if (active->parent && index == active->parent->index)
                return active->parent;
            if (index == fujimod_page.node.index)
                return &fujimod_page.node;
        } else if (auto_subject_menu_ready) {
            if ((active == &auto_still_node || active == &auto_movie_node ||
                 active == &auto_qstill_node || active == &auto_qmovie_node) &&
                index == active->index)
                return active;
        }
        if (index == fujimod_page.node.index) {
            if (xp5_menu_shadow_owns(&shadow, active)) {
                fujimod_page.node.parent = shadow.copy[1];
                return &fujimod_page.node;
            }
            if (movie_shadow.levels >= 2u && xp5_menu_shadow_owns(&movie_shadow, active)) {
                fujimod_page.node.parent = movie_shadow.copy[1];
                return &fujimod_page.node;
            }
        }
        struct xp5_menu_node *stock = stock_registry_lookup(index);
        struct xp5_menu_node *mapped = xp5_menu_shadow_map(&shadow, stock);
        if (mapped != stock) {
            fujimod_page.node.parent = shadow.copy[1];
            return mapped;
        }
        mapped = xp5_menu_shadow_map(&movie_shadow, stock);
        if (mapped != stock) {
            fujimod_page.node.parent = movie_shadow.copy[1];
            return mapped;
        }
        if (auto_subject_menu_ready) {
            if (stock == auto_still_afmf_stock)
                return &auto_still_afmf_node;
            if (stock == auto_reg160_stock)
                return &auto_reg160_node;
            if (stock == auto_reg206_stock)
                return &auto_reg206_node;
            if (stock == auto_qroot_stock)
                return &auto_qroot_node;
        }
        return stock;
    }
    return stock_registry_lookup(index);
}

void FM_afMenuCancelList(int action, int reason)
{
    typedef void (*submit_fn)(int, int);
    if (__atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE)) {
        struct xp5_menu_node *active = active_cursor();
        if (active == &fujimod_page.node || is_owned_subpage_node(active))
            action = 0x17;
    }
    ((submit_fn)XH2_FN_SUBMIT_ACTION)(action, reason);
}

int FM_afMenuSettingGetRaw(int setting, int index)
{
    typedef int (*raw_fn)(int, int);
    const struct xp5_menu_shadow_choice *choice = find_owned_choice((u32)setting);
    if (choice)
        return choice->current(choice->context);
    int held;
    if (index == 0 && FM_BifAction_settingOverride((u32)setting, &held))
        return held;
    return ((raw_fn)XH2_FN_SETTING_GET_RAW_IMPL)(setting, index);
}

int FM_afMenuSettingValueMap(u32 setting, int value, int mode, int kind)
{
    typedef int (*map_fn)(u32, int, int, int);
    const struct xp5_menu_shadow_choice *choice = find_owned_choice(setting);
    return choice ? choice->current(choice->context)
                  : ((map_fn)XH2_FN_SETTING_VAL_MAP_IMPL)(setting, value, mode, kind);
}

int FM_afMenuReportMode(int id, int setting, int key, void *parent, void *child)
{
    typedef int (*wl_fn)(int, int, int, void *, void *);
    return find_owned_choice((u32)setting)
               ? 1
               : ((wl_fn)XH2_FN_REPORT_WHITELIST)(id, setting, key, parent, child);
}

int FM_afMenuReportRowMode(int id, int setting, int key, void *parent, void *child)
{
    typedef int (*wl_fn)(int, int, int, void *, void *);
    if (find_owned_choice((u32)setting)) {
        struct xp5_menu_node *active = active_cursor();
        return (active == &fujimod_page.node || is_owned_subpage_node(active)) ? 0 : 1;
    }
    return ((wl_fn)XH2_FN_REPORT_WHITELIST)(id, setting, key, parent, child);
}

static const struct xp5_menu_shadow_choice *active_selection(u32 ev, u32 setting)
{
    const struct xp5_menu_shadow_choice *choice = ev == 0x31u ? find_owned_choice(setting) : 0;
    return choice && active_cursor() == &choice->node ? choice : 0;
}

int FM_afMenuChoiceEvent(u32 ev, u32 setting, u32 option, u32 a3,
                         u32 a4, u32 a5, u32 a6, u32 a7)
{
    typedef int (*post_fn)(u32, u32, u32, u32, u32, u32, u32, u32);
    /* The publish queues 0x35 UI_EXE_REC_RECMENU_COMMON_START before 0x31 UI_EXE_SETPARAM;
     * swallowing only 0x31 left START queued with no SETPARAM behind it (5.33 camera: slow
     * return after OK). Its setting argument is 0, so key it on the owned choice screen. */
    if (ev == 0x35u && is_owned_choice_node(active_cursor()))
        return 0;
    return active_selection(ev, setting)
               ? 0
               : ((post_fn)XH2_FN_EVENT_POST)(ev, setting, option, a3, a4, a5, a6, a7);
}

int FM_afMenuChoiceMessage(u32 ev, u32 setting, u32 option, u32 a3, u32 a4)
{
    typedef int (*send_fn)(u32, u32, u32, u32, u32);
    return active_selection(ev, setting)
               ? 0
               : ((send_fn)XH2_FN_MSG_SEND)(ev, setting, option, a3, a4);
}

int FM_afMenuConfirmChoice(int mode, int direction, int index, int kind, int reason)
{
    typedef int (*level_fn)(int, int, int, int, int);
    if (direction == 0x17 && reason == 0x25 &&
        __atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE)) {
        struct xp5_menu_node *active = active_cursor();
        for (u32 i = 0u; i < MENU_CHOICE_COUNT; ++i) {
            if (active == &owned_choices[i]->node && index == owned_choices[i]->node.index) {
                xp5_menu_choice_commit(owned_choices[i], cursor_row());
                FM_Persist_markDirty();
                break;
            }
        }
    }
    return ((level_fn)XH2_FN_CHANGE_LEVEL)(mode, direction, index, kind, reason);
}

int FM_afMenuRetainListKey(int mode, int action, int index, int setting)
{
    typedef int (*retain_fn)(int, int, int, int);
    if (action == 0x17 && __atomic_load_n(&FM_afTuneMenuConfigured, __ATOMIC_ACQUIRE)) {
        struct xp5_menu_node *active = active_cursor();
        u32 row = cursor_row();
        if (active == &fujimod_page.node && index == fujimod_page.node.index) {
            if (row < MENU_ROOT_ROWS)
                return fujimod_page.node.children[row].key;
        } else {
            const struct fm_menu_subpage *sub = find_owned_subpage(active);
            if (sub && index == sub->node.index && row < sub->count)
                return sub->node.children[row].key;
        }
    }
    return ((retain_fn)XH2_FN_REBUILD_SELECTED_KEY)(mode, action, index, setting);
}

int FM_FocusTune_attachMenu(void)
{
    const struct menu_hook_spec engine_specs[MENU_ENGINE_HOOKS] = {
        {SITE_REGISTRY_LOOKUP,    OLD_REGISTRY_LOOKUP,    0u, (u64)FM_afMenuRegistryLookup},
        {SITE_CURSOR_STORE_SAVED, OLD_CURSOR_STORE_SAVED, 0u, (u64)FM_afMenuCursorStoreSaved},
        {SITE_CURSOR_STORE_PARENT,OLD_CURSOR_STORE_PARENT,0u, (u64)FM_afMenuCursorStoreParent},
        {SITE_CURSOR_STORE_CHILD, OLD_CURSOR_STORE_CHILD, 0u, (u64)FM_afMenuCursorStoreChild},
        {SITE_CANCEL_SUBMIT,      OLD_CANCEL_SUBMIT,      1u, (u64)FM_afMenuCancelList},
        {SITE_SETTING_GET_RAW,    OLD_SETTING_GET_RAW,    0u, (u64)FM_afMenuSettingGetRaw},
        {SITE_SETTING_VALUE_MAP,  OLD_SETTING_VALUE_MAP,  0u, (u64)FM_afMenuSettingValueMap},
        {SITE_REPORT_MODE_SELECT, OLD_REPORT_MODE_SELECT, 1u, (u64)FM_afMenuReportMode},
        {SITE_REPORT_MODE_QUERY_1,OLD_REPORT_MODE_QUERY_1,1u, (u64)FM_afMenuReportRowMode},
        {SITE_REPORT_MODE_QUERY_2,OLD_REPORT_MODE_QUERY_2,1u, (u64)FM_afMenuReportRowMode},
        {SITE_REPORT_MODE_QUERY_3,OLD_REPORT_MODE_QUERY_3,1u, (u64)FM_afMenuReportRowMode},
        {SITE_SETTING_COMMIT,     OLD_SETTING_COMMIT,     1u, (u64)FM_afMenuChoiceMessage},
        {SITE_SELECT_PUBLISH_1,   OLD_SELECT_PUBLISH_1,   1u, (u64)FM_afMenuChoiceEvent},
        {SITE_SELECT_PUBLISH_2,   OLD_SELECT_PUBLISH_2,   1u, (u64)FM_afMenuChoiceEvent},
        {SITE_CURSOR_DISPATCH,    OLD_CURSOR_DISPATCH,    1u, (u64)FM_afMenuConfirmChoice},
        {SITE_REBUILD_VISIBLE,    OLD_REBUILD_VISIBLE,    1u, (u64)FM_afMenuRetainListKey},
        {SITE_SETTING_VALIDITY,   OLD_SETTING_VALIDITY,   0u, (u64)FM_afMenuChoiceValidityEntry},
    };

    u32 ok = 0u;
    for (u32 i = 0u; i < MENU_ENGINE_HOOKS; ++i) {
        if (install_hook(i, &engine_specs[i]))
            ok++;
    }
    FM_afTuneMenu.menu_hooks_ok = ok;
    FM_afTuneMenu.attached = (ok == MENU_ENGINE_HOOKS) ? 1u : 0u;
    return FM_afTuneMenu.attached ? 0 : -1;
}
