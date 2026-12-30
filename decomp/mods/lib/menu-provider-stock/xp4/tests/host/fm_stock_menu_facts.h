/* Host stand-in for the generated fm_stock_menu_facts.h: the check's own
 * tables, named by small addresses, and its own UI mode. */
#ifndef FM_STOCK_MENU_FACTS_H
#define FM_STOCK_MENU_FACTS_H

struct menu_table;

#define FM_STOCK_MENU_MODE_REC 3u
#define FM_STOCK_MENU_MODE_PLAY 4u
#define FM_STOCK_MENU_MODE_SETUP_REC 5u
#define FM_STOCK_MENU_MODE_SETUP_PLAY 6u
#define FM_STOCK_MENU_PLAYBACK_ROOT 0x50u
#define FM_STOCK_MENU_TABLE_ID_MAX 40u
#define FM_STOCK_MENU_TAB_COUNT 2u
#define FM_STOCK_MENU_TAB_KEYS { 0x49u, 0x50u }

/* The check's anchors (provider_check.c names each table and key). */
#define FM_STOCK_MENU_NO_KEY 0xffffffffu
#define FM_STOCK_MENU_PAGE_ANCHORS(X) \
    X(FM_STOCK_MENU_PLACE_SETUP, 0x4eu, FM_STOCK_MENU_NO_KEY, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_POWER_MANAGEMENT, 0x49u, 1u, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING, 0x49u, 5u, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_SAVE_DATA, 0x49u, 2u, FM_STOCK_MENU_NO_KEY)
#define FM_STOCK_MENU_ROW_ANCHORS(X) \
    X(FM_STOCK_MENU_PLACE_IMAGE_SIZE, 0x49u, 2u, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_SHUTTER_TYPE, 0x49u, 6u, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_COLOR, 0x49u, 1u, 1u) \
    X(FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE, 0x49u, 1u, FM_STOCK_MENU_NO_KEY) \
    X(FM_STOCK_MENU_PLACE_SELF_TIMER, 0x49u, 0x99u, FM_STOCK_MENU_NO_KEY)

/* The check's grouped sections: two over I.Q.'s rows (a key I.Q. lacks is passed over; the second
 * takes the remaining rows), and one whose tab is absent. */
#define FM_STOCK_MENU_SECTION_END 0xffffu
#define FM_STOCK_MENU_SECTION_COUNT 3u
#define FM_STOCK_MENU_SECTION_KEYS 4u
#define FM_STOCK_MENU_SECTIONS \
    {"FIRST", 0x49u, 0, {3, 2, 0x99, FM_STOCK_MENU_SECTION_END}}, \
    {"REST", 0x49u, 1, {1, FM_STOCK_MENU_SECTION_END}}, \
    {"GONE", 0x77u, 1, {FM_STOCK_MENU_SECTION_END}},

/* The check's toggles: SHUTTER TYPE's two options, and ISO AUTO's one, which is
 * not a toggle however it is listed. */
#define FM_STOCK_MENU_TOGGLE_PROPERTIES { 0xb1, 0x38e }

/* The check's lists of option tables (provider_check.c names each table). */
#define FM_STOCK_MENU_DISPLAY_PROPERTIES { 0x47, 0 }
#define FM_STOCK_MENU_QUICK_SLOT_PROPERTIES { 0x240, 0 }
#define FM_STOCK_MENU_STOCK_LISTS { 0x102, 0 }
#define FM_STOCK_MENU_ROW_CHOICE_LISTS { 0x3d2, 0 }
#define FM_STOCK_MENU_BACK_RESTORES { 0x25a, 0 }
#define FM_STOCK_MENU_SHIFT_GRIDS { {0x2fc, {0x45c, 0x47a}}, {0, {0, 0}} }
#define FM_STOCK_MENU_TONE_EDITORS { 0x259, 0 }
#define FM_STOCK_MENU_GROUPED_LISTS { 0 }
#define FM_STOCK_MENU_CHECK_BOXES { 0 }
#define FM_STOCK_MENU_MOVIE_LISTS { 0 }
#define FM_STOCK_MENU_UNCHECKED_LISTS { 0 }
#define FM_STOCK_MENU_OPENING_LISTS { 0 }
#define FM_STOCK_MENU_COMMAND_PAGES { 0 }
#define FM_STOCK_MENU_IMMEDIATE_COMMANDS { {0, 0} }
#define FM_STOCK_MENU_HIDDEN_ROWS { {0, 0} }
#define FM_STOCK_MENU_CAPTIONS { {0, 0} }
#define FM_STOCK_MENU_OPTION_NAMES { {0, 0, 0} }
#define FM_STOCK_MENU_PAGED_LISTS { {0, 0, 0} }

/* No movie position with tabs of its own (as the X-T3), until the check says so (check_movie_tab). */
extern unsigned int check_movie_tab;
#define FM_STOCK_MENU_MOVIE_TAB check_movie_tab
#define FM_STOCK_MENU_MOVIE_MODE 0x2du

extern unsigned int check_mode;
const struct menu_table *check_table_at(unsigned int address);
const struct menu_table *check_table_of_id(unsigned int id);

#define FM_STOCK_MENU_MODE() check_mode
#define FM_STOCK_MENU_TABLE_AT(address) check_table_at(address)
#define FM_STOCK_MENU_TABLE_OF_ID(id) check_table_of_id(id)

#endif
