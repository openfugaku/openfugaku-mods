/* X70 1.10: a stock choice's Q menu artwork. Q's own renderer draws record
 * words 0 and 1 of the setting's tile (focalized-ui/q_menu_x70_110.c), so
 * read the same records here. The stock popup tables store captions in
 * those words for settings such as DYNAMIC RANGE, which is why the action
 * provider needs this separate artwork. */
#include "../include/fm_stock_action.h"
#include "../include/fm_stock_action_resources.h"

#define X70_Q_MENU_ROOT 0xad
#define X70_Q_ARTWORK_WORDS 2

extern int ui_menu_read_child_record_word(int root_index, int entry_id, int child_key,
                                          int word_index);

unsigned int FM_StockAction_qChoiceArtwork(unsigned int setting, unsigned int key)
{
    unsigned int word;
    for (word = 0; word < X70_Q_ARTWORK_WORDS; ++word) {
        unsigned int artwork = FM_StockAction_stockArtwork(
            (unsigned int)ui_menu_read_child_record_word(X70_Q_MENU_ROOT, (int)setting,
                                                         (int)key, (int)word));
        if (artwork) return artwork;
    }
    return 0;
}
