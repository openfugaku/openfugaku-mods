#ifndef FM_STOCK_SETTINGS_NATIVE_H
#define FM_STOCK_SETTINGS_NATIVE_H

/* A change of one of stock's own settings named by stock's own numbers: the
 * setting number and the choice's key of the body's stock menu catalog
 * (fm_stock_menu.h: `setting` of the page of choices, FM_StockMenu_pageSetting,
 * and `key` of the choice's row). For a caller that presents stock's menu as
 * the catalog reads it and has no neutral name for a setting.
 *
 * Only a body whose stock settings part changes settings this way defines
 * these functions; a mod for another body that calls them does not link.
 *
 * Both run on stock's UI task. A change is handed to stock while stock's
 * shooting display is at rest and stock works on no other change; stock
 * then works on it over its next UI messages, so the caller returns to
 * stock's loop and asks for the outcome later, when a UI message of stock's
 * own arrives. It does not post messages to the UI task to wait: a stream
 * of them keeps the camera side's reply from stock.
 *
 * The caller passes only what stock's menu would offer now: a setting of
 * the menu stock shows in the camera's current mode (not a movie menu's
 * setting while the camera takes stills), whose row stock does not dim, and
 * the key of a choice itself (for a choice that stands for a list of its
 * own, the inner list's setting and key). */

enum FM_StockSettingsNativeAnswer {
    /* Stock has the change; `*token` names it for the outcome. */
    FM_STOCK_SETTINGS_NATIVE_ACCEPTED = 1,
    /* Not now: stock's shooting display is not at rest, or stock works on
     * a change. Nothing was done. */
    FM_STOCK_SETTINGS_NATIVE_BUSY = 0,
    /* Not by this call: stock dims or leaves out the choice, or the setting
     * is not one the body lists as changed by taking a choice alone.
     * Nothing was done. */
    FM_STOCK_SETTINGS_NATIVE_REFUSED = -1
};

enum FM_StockSettingsNativeOutcome {
    /* Stock still works on the change. */
    FM_STOCK_SETTINGS_NATIVE_PENDING = 0,
    /* Stock is at rest again and shows the choice: stock stored it as it
     * stores a choice taken in its own menu. */
    FM_STOCK_SETTINGS_NATIVE_COMMITTED = 1,
    /* Stock is at rest again and shows another choice. */
    FM_STOCK_SETTINGS_NATIVE_FAILED = -1,
    /* No change has this token (a token is kept for the latest changes
     * only). */
    FM_STOCK_SETTINGS_NATIVE_UNKNOWN = -2
};

int FM_StockSettingsNative_apply(unsigned int setting, unsigned int key, unsigned int *token);
/* 1 when `setting` is one the body changes by this call (apply refuses every
 * other one), 0 otherwise: for a caller that shows which rows it can change
 * before a choice is taken. It says nothing about the state stock is in. */
int FM_StockSettingsNative_changes(unsigned int setting);
int FM_StockSettingsNative_outcome(unsigned int token);
/* A number that advances whenever a change made through this call is decided
 * (committed or failed), for a caller that shows stock's values and has to
 * read them again then. It decides the changes stock is done with when it is
 * asked. A change stock makes on its own (a dial, stock's own menu) does not
 * advance it. */
unsigned int FM_StockSettingsNative_revision(void);

#endif
