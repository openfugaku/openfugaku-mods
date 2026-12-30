/* SHOOTING MENU in the X100VI's IMAGE QUALITY order.
 * The image rows come first in the
 * X100VI's order (RECIPES directly under FILM SIMULATION), then focus, shooting, flash, movie, wireless and the mod
 * tools. Stock rows are named by the setting they open (generate.py: the keys
 * are per body, DYNAMIC RANGE X70 0x18, X100T 0x17), mod rows by their records; a key missing from a build is skipped, and rows not listed
 * follow in their usual order (lib/menu x70_menu_binding .order). */
#include "x70mod.h"
#include "fm_projection_record_keys.h"
#include "more_shooting_options.generated.h"
#include "menu_order_rows.generated.h"

const int x70_menu_shooting_order[] = {
    /* Page 1: IMAGE SIZE, IMAGE QUALITY, FILM SIMULATION, RECIPES, GRAIN EFFECT, FILM EFFECTS, FUJIMOD,
     * with the mod rows of IMAGE SIZE, IMAGE QUALITY and FILM SIMULATION after each */
#ifdef FM_MENU_ORDER_ROW_IMAGE_SIZE
    FM_MENU_ORDER_ROW_IMAGE_SIZE,  /* IMAGE SIZE */
#endif
    0x1a1,  /* ASPECT RATIO */
#ifdef FM_PROJECTION_RECORD_KEY_shape_item
    FM_PROJECTION_RECORD_KEY_shape_item,  /* SHAPE & ASPECT (lib/shape-state) */
#endif
#ifdef FM_MENU_ORDER_ROW_IMAGE_QUALITY
    FM_MENU_ORDER_ROW_IMAGE_QUALITY,  /* IMAGE QUALITY */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_matte_item
    FM_PROJECTION_RECORD_KEY_matte_item,  /* MATTE */
#endif
#ifdef FM_MENU_ORDER_ROW_FILM_SIMULATION
    FM_MENU_ORDER_ROW_FILM_SIMULATION,  /* FILM SIMULATION */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_monochromatic_color_item
    FM_PROJECTION_RECORD_KEY_monochromatic_color_item,  /* MONOCHROMATIC COLOR (monochromatic-color) */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_film_editor_item
    FM_PROJECTION_RECORD_KEY_film_editor_item,  /* FILM EDITOR (film-editor) */
#endif
#ifdef FM_MENU_ORDER_ROW_SELECT_CUSTOM_SETTING
    FM_MENU_ORDER_ROW_SELECT_CUSTOM_SETTING,  /* SELECT CUSTOM SETTING (hidden by recipes) */
#endif
#ifdef FM_MENU_ORDER_ROW_EDIT_CUSTOM_SETTING
    FM_MENU_ORDER_ROW_EDIT_CUSTOM_SETTING,  /* EDIT/SAVE CUSTOM SETTING, or RECIPES with the recipes mod: under FILM SIMULATION */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_film_grain_effect_item
    FM_PROJECTION_RECORD_KEY_film_grain_effect_item,  /* GRAIN EFFECT (film-grain) */
#endif
#if FM_MENU_ORDER_COLOR_CHROME_ROWS && defined(FM_PROJECTION_RECORD_KEY_color_chrome_effect_item)
    FM_PROJECTION_RECORD_KEY_color_chrome_effect_item,  /* COLOR CHROME EFFECT (color-chrome FM_COLOR_CHROME_ROWS) */
    FM_PROJECTION_RECORD_KEY_color_chrome_blue_item,    /* COLOR CHROME FX BLUE */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_film_effects_item
    FM_PROJECTION_RECORD_KEY_film_effects_item,  /* FILM EFFECTS (lib/film-effects) */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_fujimod_page_item
    FM_PROJECTION_RECORD_KEY_fujimod_page_item,  /* FUJIMOD card page (fujimod-page) */
#endif
#ifdef FM_MENU_ORDER_ROW_ISO
    FM_MENU_ORDER_ROW_ISO,  /* ISO */
#endif
#ifdef FM_MENU_ORDER_ROW_WHITE_BALANCE
    FM_MENU_ORDER_ROW_WHITE_BALANCE,  /* WHITE BALANCE */
#endif
#ifdef FM_MENU_ORDER_ROW_DYNAMIC_RANGE
    FM_MENU_ORDER_ROW_DYNAMIC_RANGE,  /* DYNAMIC RANGE */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_d_range_priority_item
    /* The row's record: on the SHOOTING MENU page in the default build, and
     * below every stock key when the optional DYNAMIC RANGE page holds it. */
    FM_PROJECTION_RECORD_KEY_d_range_priority_item,  /* D RANGE PRIORITY (d-range-priority) */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_color_chrome_item
    FM_PROJECTION_RECORD_KEY_color_chrome_item,  /* COLOR CHROME (color-chrome): EFFECT and FX BLUE */
#endif
#ifdef FM_MENU_ORDER_ROW_HIGHLIGHT_TONE
    FM_MENU_ORDER_ROW_HIGHLIGHT_TONE,  /* HIGHLIGHT TONE (tone-curve: TONE CURVE) */
#endif
#ifdef FM_MENU_ORDER_ROW_SHADOW_TONE
    FM_MENU_ORDER_ROW_SHADOW_TONE,  /* SHADOW TONE (tone-curve) */
#endif
#ifdef FM_MENU_ORDER_ROW_COLOR
    FM_MENU_ORDER_ROW_COLOR,  /* COLOR */
#endif
#ifdef FM_MENU_ORDER_ROW_SHARPNESS
    FM_MENU_ORDER_ROW_SHARPNESS,  /* SHARPNESS */
#endif
#ifdef FM_MENU_ORDER_ROW_NOISE_REDUCTION
    FM_MENU_ORDER_ROW_NOISE_REDUCTION,  /* NOISE REDUCTION (X100VI: HIGH ISO NR) */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_clarity_item
    FM_PROJECTION_RECORD_KEY_clarity_item,  /* CLARITY (clarity) */
#endif
#if !FM_MENU_ORDER_MORE_SHOOTING_PAGE
#ifdef FM_MENU_ORDER_ROW_LONG_EXPOSURE_NR
    FM_MENU_ORDER_ROW_LONG_EXPOSURE_NR,  /* LONG EXPOSURE NR */
#endif
#endif
    /* AF/MF */
#ifdef FM_MENU_ORDER_ROW_AUTOFOCUS_SETTING
    FM_MENU_ORDER_ROW_AUTOFOCUS_SETTING,  /* AUTOFOCUS SETTING */
#endif
#ifdef FM_MENU_ORDER_ROW_MF_ASSIST
    FM_MENU_ORDER_ROW_MF_ASSIST,  /* MF ASSIST */
#endif
    0x1a4,  /* MF SNAP FOCUS */
#ifdef FM_MENU_ORDER_ROW_INTERLOCK_SPOT_AE
    FM_MENU_ORDER_ROW_INTERLOCK_SPOT_AE,  /* INTERLOCK SPOT AE & FOCUS AREA */
#endif
    /* SHOOTING SETTING */
#ifdef FM_MENU_ORDER_ROW_ADVANCED_FILTER
    FM_MENU_ORDER_ROW_ADVANCED_FILTER,  /* ADVANCED FILTER (stock shows it in Advanced Filter drive only) */
#endif
#ifdef FM_MENU_ORDER_ROW_SCENE_POSITION
    FM_MENU_ORDER_ROW_SCENE_POSITION,  /* SCENE POSITION slot, hidden: the row is on the AE/AF & SCENE page */
#endif
#ifdef FM_MENU_ORDER_ROW_SELF_TIMER
    FM_MENU_ORDER_ROW_SELF_TIMER,  /* SELF-TIMER */
#endif
#ifdef FM_MENU_ORDER_ROW_INTERVAL_TIMER
    FM_MENU_ORDER_ROW_INTERVAL_TIMER,  /* INTERVAL TIMER SHOOTING */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_interval_priority_item
    FM_PROJECTION_RECORD_KEY_interval_priority_item,  /* INTERVAL PRIORITY MODE (interval-timer) */
#endif
#ifdef FM_PROJECTION_RECORD_KEY_interval_smoothing_item
    FM_PROJECTION_RECORD_KEY_interval_smoothing_item,  /* INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING (interval-timer) */
#endif
    0x1a5,  /* SOFTWARE ND (software-nd) */
#ifdef FM_MENU_ORDER_ROW_PHOTOMETRY
    FM_MENU_ORDER_ROW_PHOTOMETRY,  /* PHOTOMETRY */
#endif
#ifdef FM_MENU_ORDER_ROW_SHUTTER_TYPE
    FM_MENU_ORDER_ROW_SHUTTER_TYPE,  /* SHUTTER TYPE */
#endif
#ifdef FM_MENU_ORDER_ROW_WIDE_CONVERSION_LENS
    FM_MENU_ORDER_ROW_WIDE_CONVERSION_LENS,  /* WIDE CONVERSION LENS */
#endif
#ifdef FM_MENU_ORDER_ROW_DIGITAL_TELE_CONV
    FM_MENU_ORDER_ROW_DIGITAL_TELE_CONV,  /* DIGITAL TELE-CONV. */
#endif
#ifdef FM_MENU_ORDER_ROW_FILM_SIMULATION_BKT
    FM_MENU_ORDER_ROW_FILM_SIMULATION_BKT,  /* FILM SIMULATION BKT */
#endif
#ifdef FM_MENU_ORDER_ROW_AE_AF_LOCK_MODE
    FM_MENU_ORDER_ROW_AE_AF_LOCK_MODE,  /* AE/AF & SCENE page (ae_af_lock.c): AE/AF-LOCK MODE, AE/AF-LOCK BUTTON, SCENE POSITION */
#endif
#ifdef FM_MENU_ORDER_ROW_AE_AF_LOCK_BUTTON
    FM_MENU_ORDER_ROW_AE_AF_LOCK_BUTTON,  /* AE/AF-LOCK BUTTON slot, hidden: the row is on the AE/AF & SCENE page */
#endif
#ifdef FM_MENU_ORDER_ROW_CONTROL_RING
    FM_MENU_ORDER_ROW_CONTROL_RING,  /* CONTROL RING SETTING */
#endif
#ifdef FM_MENU_ORDER_ROW_TOUCH_SCREEN_MODE
    FM_MENU_ORDER_ROW_TOUCH_SCREEN_MODE,  /* TOUCH SCREEN MODE */
#endif
    /* FLASH, MOVIE, CONNECTION */
#ifdef FM_MENU_ORDER_ROW_FLASH_SET_UP
    FM_MENU_ORDER_ROW_FLASH_SET_UP,  /* FLASH SET-UP */
#endif
#ifdef FM_MENU_ORDER_ROW_MOVIE_SET_UP
    FM_MENU_ORDER_ROW_MOVIE_SET_UP,  /* MOVIE SET-UP */
#endif
#ifdef FM_MENU_ORDER_ROW_WIRELESS
    FM_MENU_ORDER_ROW_WIRELESS,  /* WIRELESS COMMUNICATION */
#endif
#if FM_MENU_ORDER_MORE_SHOOTING_PAGE
    FM_MORE_LONG_NR_KEY,   /* MORE SHOOTING OPTIONS, replacing LONG EXPOSURE NR */
#endif
};
const unsigned int x70_menu_shooting_order_count =
    sizeof x70_menu_shooting_order / sizeof x70_menu_shooting_order[0];
