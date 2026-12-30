#ifndef FOCALIZED_UI_XP5_STOCK_WATCH_H
#define FOCALIZED_UI_XP5_STOCK_WATCH_H

#include <stdint.h>

/* The watch on stock leaving the shooting display (session.c), read by
 * checks and emulator runs: UI messages it saw (`all`; `messages` while
 * the app was open), closes it asked because stock had left, and the cost
 * of asking whether stock's shooting display is at rest: `rests`
 * questions, `full` of them answered by reading stock's settings, `reads`
 * settings reads those made, and why a full read was made (`opened`: no
 * rest known since the app opened, or the word unreadable; `state`: one of
 * the body's states went to stock; `timer`: the period passed; `revision`:
 * the menu was read again, after a change or an opening); `skipped`
 * questions of the closed app at a message that cannot open it. */
struct Focalized_Xp5StockWatch {
    uint32_t messages, left, all, rests, reads, full;
    uint32_t opened, state, timer, revision;
    /* Questions the closed app answered with no read: a UI message other
     * than MENU/OK's press (it cannot open the app). */
    uint32_t skipped;
};
extern struct Focalized_Xp5StockWatch Focalized_xp5StockWatch;

/* The handoffs of rows stock draws itself (session.c): OK on such a row,
 * the answers of FM_StockMenuTree_openStockAt (1 handed, 0 refused, BUSY),
 * the last row asked and the row stock's cursor stands on, and the restores
 * of stock's position at the app's next opening. */
struct Focalized_Xp5HandoffState {
    uint32_t asked, handed, refused, busy;
    uint32_t restored, restore_busy, restore_refused;
    uint32_t last_row, last_at;
    int32_t last_answer;
};
extern struct Focalized_Xp5HandoffState Focalized_xp5HandoffState;

#endif
