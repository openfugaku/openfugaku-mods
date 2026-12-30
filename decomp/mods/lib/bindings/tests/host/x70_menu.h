/* Host stand-in for lib/menu: the key phases and the menu entry/item types the shared backend touches. */
#ifndef TEST_XP4_X70_MENU_H
#define TEST_XP4_X70_MENU_H

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

struct xpp_menu_item;
struct xpp_menu_choices {
    unsigned int (*count)(const struct xpp_menu_item *);
    int (*current)(const struct xpp_menu_item *);
    void (*apply)(const struct xpp_menu_item *, unsigned int);
    int (*allowed)(const struct xpp_menu_item *, unsigned int);
    void (*commit)(const struct xpp_menu_item *, unsigned int);
};
struct xpp_menu_item {
    const char *label;
    const struct xpp_menu_choices *dynamic_choices;
};

enum {
    X70_MENU_KEY_PRESS = 0,
    X70_MENU_KEY_REPEAT = 0x40,
    X70_MENU_KEY_RELEASE = 0x80,
};

#endif
