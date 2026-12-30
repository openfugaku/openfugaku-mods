struct fm_menu_node;
extern struct fm_menu_node *volatile menu_cursor;
void menu_submit_action(int action, int reason);
