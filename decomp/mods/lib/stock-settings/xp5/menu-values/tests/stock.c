#include "stock.h"

#include <string.h>

volatile uint16_t check_change_state, check_screen_state;
uint32_t check_message;
struct Check_Stock Check_stock;

static const uint32_t page_rows[] = {108, 110, 303, 304, 38, 40, 42, 305, 57, 44, 46};
/* The order of stock's own lists. */
static const uint32_t film_rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
static const uint32_t white_balance_rows[] = {1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
static const uint32_t dynamic_range_rows[] = {0, 1, 2, 3};

void Check_reset(void)
{
    memset(&Check_stock, 0, sizeof Check_stock);
    Check_stock.white_balance = 0;
    Check_stock.dynamic_range = 1;
    Check_stock.dynamic_range_held = 0xffffffffu;
    Check_stock.monochrome = 8;
    Check_stock.acros = 22;
    check_change_state = 0;
    check_message = 0;
    check_screen_state = CHECK_SHOOTING;
}

static const uint32_t *list_of(uint32_t setting, uint32_t *count)
{
    switch (setting) {
    case CHECK_PAGE_SETTING:
        *count = sizeof page_rows / sizeof page_rows[0];
        return page_rows;
    case CHECK_FILM:
        *count = sizeof film_rows / sizeof film_rows[0];
        return film_rows;
    case CHECK_WHITE_BALANCE:
        *count = sizeof white_balance_rows / sizeof white_balance_rows[0];
        return white_balance_rows;
    case CHECK_DYNAMIC_RANGE:
        *count = sizeof dynamic_range_rows / sizeof dynamic_range_rows[0];
        return dynamic_range_rows;
    default:
        *count = 0;
        return 0;
    }
}

int check_list_info(int page, int setting, uint32_t *info)
{
    uint32_t count;
    ++Check_stock.list_reads;
    if (page != CHECK_PAGE || !info)
        return 0;
    memset(info, 0, 6 * sizeof *info);
    /* Stock answers 1 for a setting the page does not hold, with no rows. */
    (void)list_of((uint32_t)setting, &count);
    info[0] = count;
    return 1;
}

int check_row(uint32_t page, uint32_t setting, uint32_t row, uint32_t *out)
{
    uint32_t count;
    const uint32_t *list = list_of(setting, &count);
    ++Check_stock.row_reads;
    if (page != CHECK_PAGE || !out)
        return 0;
    out[0] = 0x7ffffffe;
    out[1] = 3;
    out[2] = out[3] = 0;
    if (!list || row >= count)
        return 1;
    out[0] = list[row];
    out[1] = 0;
    if (setting == CHECK_PAGE_SETTING && list[row] == 40 && Check_stock.film_held)
        out[1] = 2;
    if (setting == CHECK_DYNAMIC_RANGE && list[row] == Check_stock.dynamic_range_held)
        out[1] = 2;
    return 1;
}

int check_value_get(int setting)
{
    switch (setting) {
    case CHECK_FILM: return (int)Check_stock.film;
    case CHECK_WHITE_BALANCE: return (int)Check_stock.white_balance;
    case CHECK_DYNAMIC_RANGE:
        return Check_stock.iso_like && Check_stock.dynamic_range == 2 ? 7 : (int)Check_stock.dynamic_range;
    default: return 0x7ffffffe;
    }
}

volatile uint32_t check_record_mode;
int check_iso_auto(int way, int key) { return !way && key == 7; }
int check_iso_auto_key(uint32_t record_mode) { return record_mode == 0x2d ? 1 : 2; }

int check_availability(int setting, int key)
{
    uint32_t count, row;
    const uint32_t *list = list_of((uint32_t)setting, &count);
    if (setting == CHECK_DYNAMIC_RANGE && (uint32_t)key == Check_stock.dynamic_range_held)
        return 2;
    for (row = 0; row < count; ++row)
        if (list[row] == (uint32_t)key)
            return 0;
    return 3;
}

int check_command(uint32_t command, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
    if (!command) {
        if (Check_stock.has_pending)
            ++Check_stock.clears;
        Check_stock.has_pending = 0;
        return 0;
    }
    Check_stock.pending_setting = a1;
    Check_stock.pending_key = a2;
    Check_stock.pending_source = a3;
    Check_stock.pending_action = a4;
    Check_stock.has_pending = 1;
    return 0;
}

void check_change(uint32_t setting, uint32_t key, uint32_t source, uint32_t action)
{
    ++Check_stock.changes;
    (void)check_command(CHECK_CHANGE_COMMAND, setting, key, source, action);
}

int check_change_run(void)
{
    ++Check_stock.runs;
    /* A command comes before the message, and the step leaves it written. */
    if (Check_stock.has_pending) {
        /* A machine that is not at rest drops the command. */
        if (check_change_state) {
            ++Check_stock.dropped;
            return 0;
        }
        if (Check_stock.drop_next) {
            Check_stock.drop_next = 0;
        } else {
            const uint32_t key = Check_stock.pending_key;
            switch (Check_stock.pending_setting) {
            case CHECK_FILM:
                Check_stock.film = key == 7 ? Check_stock.monochrome
                    : key == 20 ? Check_stock.acros : key;
                break;
            case CHECK_WHITE_BALANCE: Check_stock.white_balance = key; break;
            case CHECK_DYNAMIC_RANGE: Check_stock.dynamic_range = key; break;
            default: break;
            }
        }
        check_change_state = CHECK_WORKING;
        Check_stock.working_source = Check_stock.pending_source;
        Check_stock.stopped = 0;
        Check_stock.waiting = 1;
        return 2;
    }
    /* No command: the step looks at the current message, and the camera
     * side's replies move the change the machine works on. */
    if (check_change_state != CHECK_WORKING)
        return 0;
    if (!Check_stock.stopped && check_message == CHECK_STOPPED) {
        Check_stock.stopped = 1;
        /* The asker's screen: the menu's source word sends stock to the
         * menu screen its cursor names, shown or not. */
        if (Check_stock.working_source != CHECK_SOURCE_MENU)
            ++Check_stock.shooting_refreshes;
        else if (Check_stock.last_menu_screen)
            ++Check_stock.menu_redraws;
        return CHECK_MOVED;
    }
    if (Check_stock.stopped && check_message == CHECK_SET) {
        check_change_state = 0;
        return CHECK_ENDED;
    }
    return 0;
}

/* The end of a pass of stock's UI loop: the command is cleared, and the
 * next receive runs in the mode the mark asks for. */
static void pass_ends(void)
{
    Check_stock.has_pending = 0;
    Check_stock.wait_mode = Check_stock.waiting;
}

void Check_message(uint32_t code)
{
    /* A wait that began inside the last receive: the key part ended that
     * receive with no message, and the loop made a pass. */
    if (Check_stock.waiting && !Check_stock.wait_mode && !Check_stock.no_pass) {
        ++Check_stock.empty_passes;
        pass_ends();
    }
    check_message = code;
    Check_notify(code);
    if (Check_stock.wait_mode) {
        if (code != CHECK_STOPPED) {
            /* Put off until the wait ends. */
            ++Check_stock.put_off;
            return;
        }
        Check_stock.waiting = 0;
    }
    /* Stock's shooting display runs the step for the message. */
    ++Check_stock.stock_runs;
    (void)check_change_run();
    pass_ends();
}

void Check_complete(void)
{
    Check_message(CHECK_STOPPED);
    Check_message(CHECK_SET);
}
