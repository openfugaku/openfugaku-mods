#include "fm_stock_settings_exr2_popup.h"
#include <assert.h>
#include <limits.h>

struct Child { int key; const void *node; };
struct Record { unsigned int word[5]; };

int main(void)
{
    struct Child children[] = {{1, 0}, {2, 0}, {INT_MAX - 1, 0}};
    struct Record records[] = {{{10, 11}}, {{20, 21}}};
    struct FM_StockSettingsExr2PopupChoice choice;
    assert(FM_StockSettingsExr2_popupReadAt(children, records, 0, 0, 1, &choice) == 1);
    assert(choice.key == 2 && choice.caption == 21);
    return 0;
}
