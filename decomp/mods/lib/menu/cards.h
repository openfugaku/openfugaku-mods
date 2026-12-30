/* Internal card-screen selection boundary; see README research. */
#ifndef X70_MENU_CARDS_H
#define X70_MENU_CARDS_H

#include "include/x70_menu.h"
#include "menu_scenes_target.h"

enum x70_menu_card_screen {
    X70_MENU_CARD_SELECTION_INDEX = FUJIMOD_MENU_CARD_SELECTION_INDEX,
    X70_MENU_CARD_SCREEN = FUJIMOD_SCENE_CARD,
    X70_MENU_CARD_COMMAND = FUJIMOD_SCENE_CARD_COMMAND,
    X70_MENU_CARD_SELECT_EVENT = 0x816,
};

/* Only the presentation lookup sees the stock selection index. The cursor,
 * reports, roots, settings and history retain the mod page's own index. */
int x70_menu_cards_initial_value(int phase,unsigned int menu_key,int setting,unsigned int *value);
struct item_019c;
void x70_menu_cards_row_palette(int selected,int status,struct item_019c *item);
int x70_menu_cards_index(void);
int x70_menu_cards_select_index(void);
unsigned int x70_menu_cards_closed_scene(unsigned int scene);
void x70_menu_cards_draw(void);
void x70_menu_cards_request(void);
int x70_menu_cards_value_resource(int index, int setting, int key, int word);
int x70_menu_list_value_resource(int index, int setting, int key, int word);
struct ov48u_selection_value_request;
unsigned int x70_menu_cards_value_caption(struct ov48u_selection_value_request *request);
int x70_menu_snapshot_report_destination(void);

/* Generic stock card plus the existing title adapter, owned by cards.c. */
void x70_menu_card_render(int index, int variant);

void x70_menu_cards_stock_title(int column, int row, int resource);

#endif
