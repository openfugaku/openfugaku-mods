#ifndef FM_TEXT_ENTRY_STOCK_H
#define FM_TEXT_ENTRY_STOCK_H

#include "fm_text_entry.h"

/* Private backend for the X-E2's stock cards. Focalized UI's presenter
 * takes precedence on any page it hosts. */
struct FM_TextEntryStockKeyboard {
    int (*begin)(const struct FM_TextEntryRequest *);
    int (*active)(void);
    void (*end)(void);
};
extern const struct FM_TextEntryStockKeyboard FM_TextEntry__stockKeyboard;

void FM_TextEntry__stockKey(enum FM_TextEntryKeyKind kind, char character);

#endif
