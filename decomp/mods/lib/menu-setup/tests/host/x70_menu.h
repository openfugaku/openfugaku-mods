/* The menu declarations preferences.c fills in; the row itself is not drawn here. */
struct x70_menu_node { int unused; };
struct x70_menu_item;
struct x70_menu_choices {
    unsigned int (*count)(const struct x70_menu_item *);
    const char *(*label)(const struct x70_menu_item *, unsigned int);
    int (*current)(const struct x70_menu_item *);
    void (*apply)(const struct x70_menu_item *, unsigned int);
};
struct x70_menu_item {
    struct x70_menu_node *parent;
    unsigned int key, choice_capacity;
    const char *label, *choice_description;
    struct x70_settings_file *file;
    volatile int *value;
    const struct x70_menu_choices *dynamic_choices;
    int (*visible)(const struct x70_menu_item *);
    const char *(*choice_name)(const struct x70_menu_item *, unsigned int);
    void (*choice_icon)(const struct x70_menu_item *, unsigned int, int, int, int);
    const void *choice_bitmaps;
};
#define X70_MENU_ITEM(name, kind) static const struct x70_menu_item name
#define X70_MENU_LINKED_CHOICE(name, slot, provider, label) extern int host_linked_choice
#define X70_MENU_LINKED_EXCLUSIVE_CHOICE(name, slot, provider, label) extern int host_linked_choice
#define X70_BITMAP_SWATCHES(count, size) 0
void x70_menu_redraw(void);
