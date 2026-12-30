#ifndef CHECK_STOCK_H
#define CHECK_STOCK_H

#include <stdint.h>

/* The check's own stock: a still menu with an IMAGE QUALITY tab (a setting
 * with artwork values and a choice that stands for choices of its own, a
 * setting with text values, a screen, commands, a page two rows open, a
 * hidden row, a setting whose value field is an address) and a SET UP tab,
 * and a playback menu. It has a movie menu only while `check_movie_menu`
 * is set: one tab that lists IMAGE QUALITY again. */
enum {
    PAGE_SETTING = 10, FILM = 0x7c9, ACROS = 0x7ca, QUALITY = 0x700, GRAIN = 0x710, POINTER = 0x720,
    ART = 0xff000000,
};

/* Stock's composing routines stand on four of the nodes: GRAIN and POINTER
 * are the two tone settings, ACROS and FILM the two monochromatic ones. The
 * tone routine answers no text while `tone_absent`. */
extern int tone_absent;
extern int film_value, acros_value, quality_value, check_movie_menu;
/* Stock's status of IMAGE QUALITY's row (1 shown, 2 dimmed). */
extern int quality_row;
/* Stock's record mode word (0x2d: movies). */
extern volatile uint32_t check_record_mode;
extern const char check_strings[24];
/* The label field of the choice whose name is a string's address. */
void check_pointer_label(uintptr_t label);
void check_stock(void);
/* Sets the rows stock shows on a screen of the check's IMAGE QUALITY tab. */
void check_tab_rows(int rows);
/* From now on the registry answers a mod's copy of the still menu. */
void check_copy(void);
/* With `on`, SET UP lists two rows that open pages (key 61: rows 90 and
 * 91, a page stock's map knows; key 62: row 92, one it does not), and the
 * movie menu a NETWORK/USB SETTING tab (key 301: rows 95, 96). */
void check_more_pages(int on);
/* With `on` (and check_more_pages), key 61's page holds two settings, as
 * GRAIN EFFECT's does: ROUGHNESS (0x10e, value check_grain_roughness) and
 * SIZE (0x112, value check_grain_size). */
void check_grain_page(int on);
extern int check_grain_roughness, check_grain_size;
/* Stock's remembered position: the value of setting 0xcea + n is
 * check_positions[n]; check_stores counts the stores, check_last_store
 * names the last setting stored. */
extern int check_positions[7], check_stores, check_last_store;
/* Stock's table of remembered rows as stock's save routine copies it into
 * the settings: a nonzero word of check_table is stored (the still menu's
 * two words, or with `movie` the movie menu's, and the last three);
 * check_saves counts the saves, check_saved_movie holds the last `movie`. */
extern int check_table[7], check_saves, check_saved_movie;
/* A mod's hook at stock's row reader's call of the availability test: it
 * answers 3 for key check_hook_key of setting check_hook_setting (-1: none);
 * check_reader_calls counts the reader's calls. */
extern int check_hook_setting, check_hook_key, check_reader_calls;
/* Stock's screen state word: 9 at the shooting display. */
extern volatile uint16_t check_screen;

#endif
