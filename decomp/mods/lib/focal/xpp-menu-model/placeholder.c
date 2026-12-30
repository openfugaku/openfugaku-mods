#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include <string.h>

/* Stock's placeholder row: no caption word, and a value word that is the string stock names its
 * dummy entries with (the X-T3 Fn list's row between T-Fn1 and T-Fn2). Stock's list never lets the
 * cursor reach it. A slot with no caption and no value word (an empty MY MENU slot) is not one. */
int Focalized_xppPlaceholderRow(const struct Focalized_XppMenuModel *model,
                                const struct menu_table *table, unsigned int raw)
{
    char text[16];
    const unsigned int *words;
    if (!table->resources) return 0;
    words = table->resources[raw].words;
    return !words[model->caption_word] && words[model->value_word] &&
           model->text(words[model->value_word], text, sizeof text) &&
           !strcmp(text, "__DUMMY__");
}
