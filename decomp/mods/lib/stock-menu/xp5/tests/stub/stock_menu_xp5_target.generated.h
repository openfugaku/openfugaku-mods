/* Host stand-in for the body's located values: the check's own stock. */
#include <stdint.h>
struct fm_menu_node;
struct fm_menu_node *check_lookup(int number);
int check_availability(int setting, int key);
int check_value_get(int setting);
#define STOCK_MENU_XP5_STOCK_MENU_REGISTRY_LOOKUP ((uintptr_t)check_lookup)
#define STOCK_MENU_XP5_STOCK_MENU_ROOT_STILL 0
#define STOCK_MENU_XP5_STOCK_MENU_ROOT_MOVIE 1
#define STOCK_MENU_XP5_STOCK_MENU_ROOT_PLAYBACK 2
#define STOCK_MENU_XP5_STOCK_MENU_AVAILABILITY ((uintptr_t)check_availability)
/* Stock's row reader, which asks the availability test from its own call
 * site: the check's reader searches a menu as stock's does. */
int check_node_row(int menu, int setting, unsigned int row, uint32_t *descriptor);
#define STOCK_MENU_XP5_STOCK_SETTING_ROW ((uintptr_t)check_node_row)
#define STOCK_MENU_XP5_STOCK_MENU_RECORD_TITLE 0
#define STOCK_MENU_XP5_STOCK_MENU_RECORD_VALUE 1
#define STOCK_MENU_XP5_STOCK_MENU_RECORD_LABEL 2
#define STOCK_MENU_XP5_STOCK_MENU_RECORD_HELP 3
#define STOCK_MENU_XP5_STOCK_SETTING_VALUE_GET ((uintptr_t)check_value_get)
#define STOCK_MENU_XP5_UILIB_TEXT_LAST 0x1431
const char *check_tone(int setting);
const char *check_monochromatic(int argument);
const char *check_monochromatic_movie(int argument);
#define STOCK_MENU_XP5_SETTING_TONE_CURVE 0x710
#define STOCK_MENU_XP5_SETTING_TONE_CURVE_MOVIE 0x720
#define STOCK_MENU_XP5_SETTING_MONOCHROMATIC_COLOR 0x7ca
#define STOCK_MENU_XP5_SETTING_MONOCHROMATIC_COLOR_MOVIE 0x7c9
#define STOCK_MENU_XP5_STOCK_MENU_TEXT_TONE_CURVE ((uintptr_t)check_tone)
#define STOCK_MENU_XP5_STOCK_MENU_TEXT_MONOCHROMATIC_COLOR ((uintptr_t)check_monochromatic)
#define STOCK_MENU_XP5_STOCK_MENU_TEXT_MONOCHROMATIC_COLOR_MOVIE ((uintptr_t)check_monochromatic_movie)
/* GRAIN EFFECT: the check's settings 0x10e and 0x112 stand in. */
#define STOCK_MENU_XP5_SETTING_GRAIN_ROUGHNESS 0x10e
#define STOCK_MENU_XP5_SETTING_GRAIN_SIZE 0x112
#define STOCK_MENU_XP5_STOCK_MENU_GRAIN_OFF_KEY 2
#define STOCK_MENU_XP5_STOCK_MENU_GRAIN_OFF 0x338
#define STOCK_MENU_XP5_STOCK_MENU_GRAIN_ARTWORK 0xff000211u
/* Stock's record mode: the check sets it. */
extern volatile uint32_t check_record_mode;
#define STOCK_MENU_XP5_STOCK_RECORD_MODE ((uintptr_t)&check_record_mode)
#define STOCK_MENU_XP5_STOCK_RECORD_MODE_MOVIE 0x2d
/* Words for three stock names: a choice's name text, a choice's artwork,
 * and a name whose words number this part has not. */
#define STOCK_MENU_XP5_STOCK_MENU_WORDS_COUNT 6u
static const unsigned int STOCK_MENU_XP5_STOCK_MENU_WORDS[] = {701, 1, 0xff000021u, 5, 703, 99};
/* Stock's short strings: the check's own, a slider's "+5" among them. */
extern const char check_strings[24];
#define STOCK_MENU_XP5_STOCK_MENU_STRINGS ((uintptr_t)check_strings)
#define STOCK_MENU_XP5_STOCK_MENU_STRINGS_END ((uintptr_t)check_strings + sizeof check_strings)
/* ISO: the check's IMAGE QUALITY stands in; its key 5 is automatic and
 * shows the key the check answers for the record mode. */
int check_iso_auto(int way, int key);
int check_iso_auto_key(unsigned int record_mode);
#define STOCK_MENU_XP5_SETTING_ISO 0x700
#define STOCK_MENU_XP5_STOCK_MENU_ISO_AUTO ((uintptr_t)check_iso_auto)
#define STOCK_MENU_XP5_STOCK_MENU_ISO_AUTO_KEY ((uintptr_t)check_iso_auto_key)
/* Tabs: the check's IMAGE QUALITY tab (key 287), SET UP (300), the
 * playback tab (302) and NETWORK/USB SETTING (301, a tab only while
 * check_more_pages is on); the movie menu's tab (288) is not named. */
#define STOCK_MENU_XP5_STOCK_MENU_TABS_COUNT 8u
static const unsigned int STOCK_MENU_XP5_STOCK_MENU_TABS[] = {287, 1, 300, 8, 302, 11, 301, 9};
/* A picture that stands for letters: the check's own, to words 5. */
#define STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS_COUNT 4u
static const unsigned int STOCK_MENU_XP5_STOCK_MENU_PICTURE_WORDS[] = {0xf36f, 5, 0xf36e, 99};
/* Stock's remembered position: seven settings of the check's own, read and
 * stored by the check's routines and saved from the check's table
 * (stock.h); its map of keys to pages knows SET UP's
 * page 61 and not 62. The shooting display is at rest while check_screen
 * holds 9. */
int check_position_get(int setting, int index);
int check_position_store(int setting, int value, int index);
int check_position_page(int key, int menu);
void check_position_save(int movie);
extern volatile uint16_t check_screen;
#define STOCK_MENU_XP5_STOCK_SETTING_SCREEN_STATE ((uintptr_t)&check_screen)
#define STOCK_MENU_XP5_STOCK_SETTING_SCREEN_SHOOTING 9
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_COUNT 7u
static const unsigned int STOCK_MENU_XP5_STOCK_MENU_POSITION[] = {0xcea, 0xceb, 0xcec, 0xced, 0xcee, 0xcef, 0xcf0};
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_GET ((uintptr_t)check_position_get)
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_STORE ((uintptr_t)check_position_store)
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_PAGE ((uintptr_t)check_position_page)
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_PAGE_NONE 0x2cf
#define STOCK_MENU_XP5_STOCK_MENU_POSITION_SAVE ((uintptr_t)check_position_save)
