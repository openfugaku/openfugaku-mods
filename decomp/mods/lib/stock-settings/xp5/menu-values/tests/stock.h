#ifndef FM_STOCK_SETTINGS_XP5_MENU_VALUES_CHECK_STOCK_H
#define FM_STOCK_SETTINGS_XP5_MENU_VALUES_CHECK_STOCK_H

/* Stock's side of the part, for host checks: a page with the three
 * settings' rows, each setting's list of choices, the value stock shows,
 * the one pending "change a setting" command and the machine that runs it. */

#include <stdint.h>

enum {
    CHECK_FILM = 1993, CHECK_WHITE_BALANCE = 1724, CHECK_DYNAMIC_RANGE = 2065,
    CHECK_PAGE = 129, CHECK_PAGE_SETTING = 10, CHECK_SOURCE = 0xf002, CHECK_SOURCE_MENU = 0xf000, CHECK_SOURCE_OTHER = 0xf005, CHECK_SHOOTING = 9,
    /* The machine's state while the camera side works on a change. */
    CHECK_WORKING = 5,
    /* The camera side's two replies to a change (live view is stopped; the
     * parameter is set), another notification of stock's, and what the
     * step answers for the first reply and when the second ends a change. */
    CHECK_STOPPED = 0x805b, CHECK_SET = 0x802d, CHECK_OTHER_NOTIFICATION = 0x8005,
    CHECK_MOVED = 58, CHECK_ENDED = -1,
    /* The command "change a setting". */
    CHECK_CHANGE_COMMAND = 0x31,
    /* The number of stock's quick menu among its menu screens. */
    CHECK_QUICK_MENU = 4,
    /* A setting the body does not list as changed by the command alone;
     * FILM SIMULATION is another here. */
    CHECK_NOT_PLAIN = 2487,
};

int check_list_info(int page, int setting, uint32_t *info);
int check_row(uint32_t page, uint32_t setting, uint32_t row, uint32_t *out);
int check_value_get(int setting);
/* ISO's automatic keys (7 here) and the AUTO profile's key (2 here, 1 for
 * movies by the record mode word). */
int check_iso_auto(int way, int key);
int check_iso_auto_key(uint32_t record_mode);
extern volatile uint32_t check_record_mode;
/* Stock's status of a choice of a list: 0 free, 2 dimmed, 3 left out. */
int check_availability(int setting, int key);
void check_change(uint32_t setting, uint32_t key, uint32_t source, uint32_t action);
int check_change_run(void);
int check_command(uint32_t command, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4);
extern volatile uint16_t check_change_state, check_screen_state;

struct Check_Stock {
    /* The key stock shows for each setting. */
    uint32_t film, white_balance, dynamic_range;
    /* The film dial is off C: stock holds FILM SIMULATION's row. */
    int film_held;
    /* Stock holds this DYNAMIC RANGE choice, or none (all ones). */
    uint32_t dynamic_range_held;
    /* The remembered filters of the two film groups. */
    uint32_t monochrome, acros;
    /* DYNAMIC RANGE answers as ISO does: its key 2 (an AUTO profile) as
     * the automatic key 7. */
    int iso_like;
    /* The camera side drops the next change: the value stays. */
    int drop_next;
    uint32_t pending_setting, pending_key, pending_source, pending_action;
    int has_pending;
    /* The source word of the change the machine works on, and the menu
     * screen stock's menu cursor names: the one stock showed last (its
     * quick menu is CHECK_QUICK_MENU), open or closed; zero before the
     * first. At the camera side's first reply stock does what the asker's
     * screen needs: for the menu's source word it redraws that menu screen
     * without asking whether it is open, for any other it brings the
     * shooting display up to date. */
    uint32_t working_source, last_menu_screen;
    uint32_t menu_redraws, shooting_refreshes;
    /* The camera side answered the first half of the change the machine
     * works on. */
    int stopped;
    /* The UI loop's mark: it waits for the camera side. The machine's
     * start sets it; the loop clears it when the first reply arrives in a
     * receive of its waiting mode. */
    int waiting;
    /* The mode of the loop's current receive: a pass that starts with the
     * mark set receives in the waiting mode, where every message but the
     * first reply is put off. */
    int wait_mode;
    /* The key part does not give the loop a pass when a wait begins inside
     * a receive (what lib/input/xp5 did before it learned to). */
    int no_pass;
    /* Calls of the step by anyone, and those of stock's own shooting
     * display among them; commands the machine dropped; times the pending
     * command was cleared by a call of the command routine; passes of the
     * loop without a message; messages put off. */
    uint32_t changes, runs, stock_runs, dropped, clears, empty_passes, put_off;
    uint32_t list_reads, row_reads;
};
extern struct Check_Stock Check_stock;

/* Stock as the emulated camera starts: PROVIA, AUTO, DR100, the shooting
 * display, the machine at rest. */
void Check_reset(void);
/* The UI message stock's loop holds: the step reads it. */
extern uint32_t check_message;
/* A UI message arrives that stock's loop receives and no filter keeps: it
 * is the current one, the filters see it before stock (Check_notify, which
 * each check defines over its own filter chain), and then stock's loop
 * dispatches it and ends its pass. If a wait began inside the receive
 * before this one, the key part first ended that receive, and the loop made
 * a pass without a message. */
void Check_message(uint32_t code);
void Check_notify(unsigned int code);
/* The camera side's two replies arrive, one after the other. */
void Check_complete(void);

#endif
