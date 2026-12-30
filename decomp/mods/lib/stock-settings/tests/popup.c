#include "fm_stock_settings_exr2_popup.h"
#include <assert.h>
#include <limits.h>

struct Child { int key; const void *node; };
struct Record { unsigned int word[8]; };

int main(void)
{
    struct Child children[] = {{1, 0}, {2, 0}, {INT_MAX - 1, 0}};
    struct Child q_children[] = {{2, 0}, {1, 0}, {INT_MAX - 1, 0}};
    struct Record records[] = {{{10, 11}}, {{20, 0}}};
    struct Record q_records[] = {{{200, 201}}, {{100, 101}}};
    struct FM_StockSettingsExr2PopupChoice choices[2];
    assert(FM_StockSettingsExr2_popupCount(children, records, q_children, q_records) == 2);
    assert(FM_StockSettingsExr2_popupRead(children, records, q_children, q_records, choices, 1) ==
        FM_STOCK_SETTINGS_EXR2_POPUP_CAPACITY);
    assert(FM_StockSettingsExr2_popupRead(children, records, q_children, q_records, choices, 2) == 2);
    assert(choices[0].key == 1 && choices[0].caption == 11 && choices[0].primary == 100 &&
        choices[0].secondary == 101);
    assert(choices[1].key == 2 && choices[1].caption == 20 && choices[1].primary == 200 &&
        choices[1].secondary == 201);
    children[1].key = 3;
    assert(FM_StockSettingsExr2_popupReadAt(children, records, q_children, q_records, 1, &choices[1]) == 1);
    assert(choices[1].key == 3 && !choices[1].primary && !choices[1].secondary);
    children[2].node = children;
    assert(FM_StockSettingsExr2_popupCount(children, records, 0, 0) == FM_STOCK_SETTINGS_EXR2_POPUP_INVALID);
    return 0;
}
