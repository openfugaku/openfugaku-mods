#include "x70_menu.h"
#include "xpp_menu_stock_custom_editor.h"

extern const struct menu_table csave_film_slots[], csave_film_slots_my[], csave_film_editor[];
extern const char csave_film_menu_end[];
extern volatile unsigned char menu_open;
extern char menu_node[];

/* Both selectors share these stock roots. Their deepest child is three parent
 * links below the editor. menu_node retains the last table after closing. */
int xpp_menu_stock_custom_editor(void)
{
    if (!READ(menu_open)) return 0;
    const struct menu_table *table = *(const struct menu_table *volatile *)menu_node;
    for (unsigned int depth = 0;
         table != csave_film_slots && table != csave_film_slots_my && table != csave_film_editor;
         ++depth) {
        unsigned int address = (unsigned int)table;
        if (depth == 3 || address < (unsigned int)csave_film_slots || (address & 3u) ||
            address > (unsigned int)csave_film_menu_end - sizeof *table)
            return 0;
        table = (const struct menu_table *)table->parent;
    }
    return 1;
}
