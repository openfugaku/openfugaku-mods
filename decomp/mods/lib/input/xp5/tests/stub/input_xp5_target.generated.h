/* Host stand-in for the body's located values: codes no two roles share. */
#define INPUT_XP5_UI_KEY_MENU_OK 0x01
#define INPUT_XP5_UI_KEY_DISP_BACK 0x09
#define INPUT_XP5_UI_KEY_PLAY 0x0a
#define INPUT_XP5_UI_KEY_Q 0x2c
#define INPUT_XP5_UI_KEY_SHUTTER_HALF 0x07
#define INPUT_XP5_UI_KEY_STICK_UP 0x3c
#define INPUT_XP5_UI_KEY_STICK_RIGHT 0x3e
#define INPUT_XP5_UI_KEY_STICK_DOWN 0x40
#define INPUT_XP5_UI_KEY_STICK_LEFT 0x42
#define INPUT_XP5_UI_KEY_STICK_PUSH 0x44
#define INPUT_XP5_UI_KEY_REAR_DIAL_LEFT 0x26
#define INPUT_XP5_UI_KEY_REAR_DIAL_RIGHT 0x27
#define INPUT_XP5_UI_KEY_REAR_DIAL_PUSH 0x25
#define INPUT_XP5_UI_KEY_FRONT_DIAL_LEFT 0x46
#define INPUT_XP5_UI_KEY_FRONT_DIAL_RIGHT 0x47
#define INPUT_XP5_UI_KEY_FRONT_DIAL_PUSH 0x45
#define INPUT_XP5_UI_KEY_AE_LOCK 0x2027
#define INPUT_XP5_UI_KEY_MOVIE_REC 0x2e
/* Stock's key table: rows of the physical key, its UI code and a flag. Each
 * check supplies its own table and row count. */
#include <stdint.h>
extern const uint32_t check_key_table[];
#define INPUT_XP5_UI_KEY_TABLE ((uintptr_t)check_key_table)
extern const unsigned int check_key_table_rows;
#define INPUT_XP5_UI_KEY_TABLE_ROWS check_key_table_rows
/* Stock's UI message sender: each check that posts supplies it. */
extern int check_ui_event_send(uint32_t code, uint32_t argument);
#define INPUT_XP5_UI_EVENT_SEND ((uintptr_t)check_ui_event_send)
/* The codes of stock's key table that are states of the body and no keys
 * (the eye sensor, the HDMI cable and the focus mode selector's three
 * positions on the X-E5); a check lists the ones it uses in its table. */
static const unsigned int INPUT_XP5_UI_KEY_STATES[] = {0x2d, 0x14, 0x19, 0x1a, 0x1b};
#define INPUT_XP5_UI_KEY_STATES_COUNT 5u
/* Stock's inactivity timer handle and its restart: each check supplies
 * them. */
extern uint32_t check_idle_timer;
#define INPUT_XP5_UI_IDLE_TIMER ((uintptr_t)&check_idle_timer)
extern void check_idle_restart(void);
#define INPUT_XP5_UI_IDLE_RESTART ((uintptr_t)check_idle_restart)
