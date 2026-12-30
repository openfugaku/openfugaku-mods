/* The slice of the X-Processor 4 menu API that xp4/screen_cache_mode.c declares a row with. */
#ifndef HOST_X70_MENU_H
#define HOST_X70_MENU_H
struct x70_menu_item;
struct x70_menu_choices {
    unsigned int (*count)(const struct x70_menu_item *item);
    const char *(*label)(const struct x70_menu_item *item, unsigned int index);
    int (*current)(const struct x70_menu_item *item);
    void (*apply)(const struct x70_menu_item *item, unsigned int index);
};
struct x70_menu_item {
    const struct x70_menu_item *parent_item;
    int key;
    const char *label;
    const struct x70_menu_choices *dynamic_choices;
    unsigned int choice_capacity;
};
#define X70_MENU_ITEM(name, kind) extern const struct x70_menu_item name; const struct x70_menu_item name
void x70_menu_redraw(void);
#endif
