/* Recipes on the X-T3 5.11 (README.md): the interface between the four units
 * catalog.c, fields.c, recall.c and chooser.c. Names follow decomp/mods/README.md
 * "C names": mod namespace RecipesXp4.
 *
 * Only SD card slot 1 (drive A:) is read. Nothing here writes the SD card or the
 * camera's flash. The parse is the generated recipe schema (lib/settings) with
 * the X-T3's bounds; the X70 parser (../format.c) is not used. */
#ifndef RECIPES_XP4_H
#define RECIPES_XP4_H

#include <stdint.h>
#include "../../lib/recipe-files/include/fm_recipe_names.h"
#if __has_include("recipes_xp4_ids.generated.h")
#include "recipes_xp4_ids.generated.h"
#endif
#ifndef RECIPES_XP4_TONE_SCALE
#define RECIPES_XP4_TONE_SCALE 1
#endif

/* Capacities and permanent static footprint. The catalog holds file names and
 * cached display labels (`refs` + `names`, ~4.4 KB); recipe values are parsed
 * from the SD card on load. Because `spare-memory` does not support XP4, the
 * scan/parse workspaces (`work`, `effective`, `value`, ~8 KB) and settings
 * buffer (`slots_buffer`, 512 B) are static too, ~13 KB total in .bss.
 * Recipe JSON files are limited to RECIPES_XP4_FILE_MAX (2048) bytes; larger
 * files are skipped during scans (with a diagnostic logged) and refused. */
#define RECIPES_XP4_MAX 96
#define RECIPES_XP4_NAME_MAX 31
#define RECIPES_XP4_FILE_MAX FM_RECIPE_FILE_BYTES
#define RECIPES_XP4_SLOTS 7

/* One catalog entry: the file and where it lives. The label shown in the
 * chooser is the recipe's name (RecipesXp4_catalogName), read once per scan. */
typedef struct {
    char file[13];              /* "NAME.JSN" */
    unsigned char folder;       /* enum FM_RecipeFolder */
} RecipesXp4_Ref;

/* film_key is the film's Fujifilm film code (lib/recipe-codes), the c3 of its FILM SIMULATION row, the
 * same on every body, or RECIPES_XP4_FILM_NONE when unknown (skipped while the rest of the recipe is
 * applied). */
#define RECIPES_XP4_FILM_NONE (-1)

/* A parsed recipe in X-T3 units. A field is applied only when its bit in
 * `present` is set. Menu values are signed steps as shown on the camera
 * (highlight -2..+4 in whole steps, color -4..+4, sharpness -4..+4,
 * nr -4..+4, wb shift -9..+9); the fields unit converts to conv row indices. */
enum {
    RecipesXp4_FILM = 1 << 0, RecipesXp4_DR = 1 << 1, RecipesXp4_WB = 1 << 2,
    RecipesXp4_KELVIN = 1 << 3, RecipesXp4_SHIFT = 1 << 4, RecipesXp4_COLOR = 1 << 5,
    RecipesXp4_HIGHLIGHT = 1 << 6, RecipesXp4_SHADOW = 1 << 7, RecipesXp4_SHARPNESS = 1 << 8,
    RecipesXp4_NR = 1 << 9, RecipesXp4_GRAIN = 1 << 10, RecipesXp4_CHROME = 1 << 11,
    RecipesXp4_CLARITY = 1 << 12, RecipesXp4_CHROME_BLUE = 1 << 13,
    RecipesXp4_HIGHLIGHT_TENTHS = 1 << 14, RecipesXp4_SHADOW_TENTHS = 1 << 15,
    RecipesXp4_DR_PRIORITY = 1 << 16
};
/* `present` is one word; past bit 31, move it to an fm_bits.h set as the
 * core recipes did. */
_Static_assert(RecipesXp4_DR_PRIORITY < (1u << 31), "RecipesXp4_Recipe.present is one 32-bit word");

typedef struct {
    char name[RECIPES_XP4_NAME_MAX + 1];
    char file[13];
    char film_name[32];         /* as written in the file, e.g. "Classic Chrome" */
    short film_key;             /* FM_RecipeCode_film, or RECIPES_XP4_FILM_NONE */
    short dr;                   /* 0 AUTO, 100, 200, 400 */
    unsigned char wb;           /* RecipesXp4_WB_* below */
    unsigned short kelvin;      /* 2500..10000 when wb == RecipesXp4_WB_KELVIN */
    signed char shift_r, shift_b;
    signed char color, highlight, shadow, sharpness, nr;
    unsigned char grain;        /* 0 OFF, 1 WEAK, 2 STRONG */
    unsigned char grain_large;  /* 0 SMALL, 1 LARGE; applied through a stock grain size setting */
    unsigned char grain_size_unknown; /* 1 when grain_large came from a stock setting without a verified mapping */
    signed char highlight_tenths; /* -20..+40 in tenths of a step, half steps kept */
    signed char shadow_tenths;    /* -20..+40 in tenths of a step, half steps kept */
    unsigned char chrome;       /* 0 OFF, 1 WEAK, 2 STRONG */
    unsigned char chrome_blue;  /* COLOR CHROME FX BLUE: 0 OFF, 1 WEAK, 2 STRONG; applied through color-chrome, or a stock setting */
    signed char clarity;        /* -5..+5, 0 OFF; applied through clarity, or a stock setting */
    unsigned char dr_priority;  /* 0 OFF, 1 AUTO, 2 WEAK, 3 STRONG; native on X-T30 II */
    unsigned int present;       /* RecipesXp4_* bits */
    unsigned short unread[4];   /* RecipesXp4_readCurrent only: stock's answers for the settings of a recipe that this
                                 * body has and fields.c has no values for (RX_UNREAD); only compared */
} RecipesXp4_Recipe;

/* White balance modes in the recipe schema's order minus UNSET, as FM_RecipeCode_whiteBalance takes them. */
enum {
    RecipesXp4_WB_AUTO, RecipesXp4_WB_DAYLIGHT, RecipesXp4_WB_SHADE,
    RecipesXp4_WB_FLUORESCENT_1, RecipesXp4_WB_FLUORESCENT_2, RecipesXp4_WB_FLUORESCENT_3,
    RecipesXp4_WB_INCANDESCENT, RecipesXp4_WB_UNDERWATER,
    RecipesXp4_WB_CUSTOM_1, RecipesXp4_WB_CUSTOM_2, RecipesXp4_WB_KELVIN,
    RecipesXp4_WB_AUTO_WHITE_PRIORITY, RecipesXp4_WB_AUTO_AMBIENCE_PRIORITY, RecipesXp4_WB_CUSTOM_3
};

/* clarity/xp4 and color-chrome/xp4 (weak: null when the mod is not on the card): CLARITY (-5..+5, 0 OFF) and
 * COLOR CHROME FX BLUE (0 OFF, 1 WEAK, 2 STRONG) by recipe value. Without the mod the value is skipped: the X-T3
 * has no stock setting for either. persist saves the mod's SETTINGS.JSN section. */
void FM_ClaritySet(int value, int persist) __attribute__((weak));
void ColorChrome_recipeApplyBlue(int blue, int persist) __attribute__((weak));
/* The current values of the same mods, for RecipesXp4_readCurrent (weak: null when the mod is not on the card):
 * color-chrome's FX BLUE level and clarity's value. */
extern volatile int color_chrome_blue __attribute__((weak));
int FM_ClarityValue(void) __attribute__((weak));

/* ---- catalog.c (R1, R4) -------------------------------------------------- */

/* Parse recipe JSON text (strict; inherited overrides.xprocessor4 resolved
 * through x70_json_resolve). Pure: no SD card access, safe in host tests.
 * Returns 0 and fills *out, -16 while the shared JSON workspace is busy (call
 * again), or -22 when the file is
 * invalid, exceeds RECIPES_XP4_FILE_MAX bytes, or asks for anything the X-T3
 * cannot express (value outside the X-T3's range, half-step tones). Controls
 * the X-T3 has no setting for (halation, borders, ISO, ...) are read and
 * ignored; custom setting owners are not checked. `file` is copied to
 * out->file. Uses one shared static workspace; not reentrant. */
int RecipesXp4_parse(RecipesXp4_Recipe *out, const char *file, const char *text, int length);

/* Start listing CSETTING\*.JSN then RECIPES\*.JSN with FM_Cardio_list. The
 * result is a bounded table (RECIPES_XP4_MAX), de-duplicated by file name with
 * CSETTING winning, sorted by name; files exceeding RECIPES_XP4_FILE_MAX bytes
 * are skipped with a diagnostic logged. Runs asynchronously on the stock timer
 * task. Returns 0 if scheduled, -16 if SD card I/O is busy, -19 when no SD card. The
 * end of a scan, successful or not, is reported to the RecipesXp4_catalogOnScanned
 * listener; RecipesXp4_catalogState has the same result. */
int RecipesXp4_catalogScan(void);
/* Boot: scan now, or as soon as the SD card is ready and not busy. */
void RecipesXp4_catalogBoot(void);
/* The listener (one; the chooser) called on the stock timer task when a scan ends: status 0
 * with the entry count, or a negative errno (-19 SD card gone, -16 SD card I/O stayed busy) with
 * count 0. A listener that touches the menu posts to the UI task. Registered once, at boot. */
typedef void (*RecipesXp4_ScanDone)(int status, int count);
void RecipesXp4_catalogOnScanned(RecipesXp4_ScanDone listener);

/* 0 idle/never scanned (or stale after a media epoch change), 1 scanning, 2 ready,
 * negative errno on failure. Accessors treat a media epoch mismatch as not scanned
 * and schedule a rescan on the timer task when an SD card is ready. */
int RecipesXp4_catalogState(void);
int RecipesXp4_catalogCount(void);
/* Event entry: start a rescan when the list is stale or was never scanned. */
void RecipesXp4_catalogRefresh(void);
/* The list the last successful scan published (empty before the first); it stays unchanged while
 * a rescan runs or after a failed one. These never schedule a scan or touch the SD card. */
int RecipesXp4_catalogCachedCount(void);
/* UI task only: make the last finished scan the cached list. A scan finished on the timer task
 * is not cached, and no scan starts, until this runs (the listener posts a UI pass that calls it). */
void RecipesXp4_catalogPublish(void);
const RecipesXp4_Ref *RecipesXp4_catalogCachedRef(int index);
const char *RecipesXp4_catalogCachedName(int index);
int RecipesXp4_catalogCachedFind(const char *file);
/* Entry i, or 0 when out of range. A negative index counts from the end. */
const RecipesXp4_Ref *RecipesXp4_catalogRef(int index);
/* The menu label of entry i: the recipe's name (uppercase, at most 31 characters), or the
 * file stem when the file has none; 0 when out of range. A negative index counts from the
 * end. */
const char *RecipesXp4_catalogName(int index);
/* Index of a file name (case-insensitive), or -1. */
int RecipesXp4_catalogFind(const char *file);
/* Load and parse one recipe from the SD card. Asynchronous (runs on the stock timer task):
 * returns 0 when scheduled, or -22 for a bad ref, -16 when a scan, a load or other SD card
 * I/O is running, -19 when no SD card. `done` is then called exactly once, on the stock timer
 * task, with the parsed recipe (valid until the next load) or 0 when the file could not be
 * read, exceeds RECIPES_XP4_FILE_MAX bytes, or could not be parsed. It may start the next
 * load. */
typedef void (*RecipesXp4_LoadDone)(const RecipesXp4_Recipe *recipe);
int RecipesXp4_catalogLoad(const RecipesXp4_Ref *ref, RecipesXp4_LoadDone done);
/* Slot file names of SETTINGS.JSN "recipes" c1..c7 (section owned here through
 * X70_SETTINGS_SECTION; read-only: never written). slot is 1..7; returns the
 * file name or 0 when the slot is empty or the settings are not loaded. */
const char *RecipesXp4_slotFile(int slot);

/* ---- fields.c (R2) ------------------------------------------------------- */

/* Apply a recipe through setp_apply_row_hook_stock. Each present field becomes
 * the row index of the conv row holding its value (setp_apply_row selects by row
 * index and stores that row's c0). A film outside the
 * stock list is skipped and the rest applied. Returns the number of fields
 * applied (>= 0), or a negative errno when nothing could be applied (not in
 * a mode that accepts settings). Runs on the UI task. */
int RecipesXp4_apply(const RecipesXp4_Recipe *recipe);
/* The name of the recipe RecipesXp4_apply last applied, from a chooser pick or a C1-C7 recall (its "name", else its
 * file name without the extension), or 0 when none was applied since boot or RecipesXp4_forgetLoaded ran since. The
 * settings may have changed since. The pointer stays valid; the text changes with the next apply. UI task. */
const char *RecipesXp4_loadedName(void);
/* A C1-C7 recall of a slot that names no recipe: the settings are the slot's, not a recipe's. */
void RecipesXp4_forgetLoaded(void);
/* The inverse of RecipesXp4_apply: fills *out (cleared first; name and file stay empty) with the values the camera
 * shows now, in recipe units, read from the same conversion rows RecipesXp4_apply selects (setp_effective_get, then
 * the row's c3). film_name is the stock film's display name ("Classic Chrome", "Acros+R"); while an added film is in
 * use there is none and film_key is that film's identity. Returns the `present` bits of what could be read: a setting
 * whose row is missing or holds a fraction is left out. Reads only; any task. */
unsigned int RecipesXp4_readCurrent(RecipesXp4_Recipe *out);
#ifdef RECIPES_XP4_NATIVE_SETTINGS
/* UI task only. OFF restores the settings from before this session; a custom-slot recall starts a new
 * session without writing the old values into the new slot. */
void RecipesXp4_restore(void);
void RecipesXp4_forget(void);
void RecipesXp4_off(void);
#endif
/* UI task: publish the recipe a completed async apply actually installed (0 for none). */
void RecipesXp4_showApplied(const RecipesXp4_Recipe *recipe);
/* Whose settings are these? 1, with the loaded recipe's name (as RecipesXp4_loadedName) copied to `name`. `*edited` is
 * then 0 while `settings`, as RecipesXp4_readCurrent filled it, are still what that recipe's apply left, and 1 once
 * one was changed. 0 before the first recipe, at a custom setting (C1-C7) that names none, and while a recipe is
 * being applied. Any task; it never waits. */
int RecipesXp4_nameOfSettings(const RecipesXp4_Recipe *settings, char name[RECIPES_XP4_NAME_MAX + 1], int *edited);
/* ---- in_use.c ------------------------------------------------------------ */

/* The settings and name for lib/recipe-in-use, into a cleared answer (every value FM_RECIPE_ABSENT). */
struct FM_RecipeInUse;
void RecipesXp4_describe(struct FM_RecipeInUse *out, const RecipesXp4_Recipe *settings, const char *name, int edited);

/* ---- recall.c (R3a) ------------------------------------------------------ */

/* The entry hook on custom_setting_recall(slot) schedules recall_posted via
 * x70_menu_post when slot < 7 (C1..C7), so it runs on a subsequent UI pass
 * after stock finishes copying the slot, loads the slot's recipe
 * (RecipesXp4_slotFile) and applies it. No flash writes.
 * RecipesXp4_recallSlot is the same step without the hook: slot 1..7; returns
 * 0 started, -2 slot empty, -16 busy.
 * RecipesXp4_applyRef loads one catalog entry and applies it on the UI task when
 * the load is done (one at a time): 0 started, else the RecipesXp4_catalogLoad
 * error or -16 when a previous apply is still running. */
int RecipesXp4_recallSlot(int slot);
int RecipesXp4_applyRef(const RecipesXp4_Ref *ref);

/* ---- chooser.c (R3b) ----------------------------------------------------- */

/* One paged X70_MENU_ITEM (.dynamic_choices) on ui_shooting_menu_node (I.Q.
 * tab): the current page of recipe names plus "< PREV" and
 * "NEXT >" rows, .choice_capacity 16, so 14 recipes per page; up to 15 recipes
 * list on one page without them. Committing
 * PREV/NEXT changes page and refreshes the choices; committing a recipe loads
 * and applies it; committing NONE when unscanned or failed starts a scan.
 * The staged value is reset to -1 so the row stays neutral. */
#define RECIPES_XP4_PAGE 14

/* UI task, from recall.c: the load a chooser row started ended with no recipe (file unreadable or
 * refused). The row's value names the last recipe that was applied again, or "---". */
void RecipesXp4_chooserNotApplied(void);

#endif
