#ifndef CHOOSER_STUBS_X70_MENU_H
#define CHOOSER_STUBS_X70_MENU_H

#include <stdint.h>

struct x70_menu_node { int dummy; };
struct x70_menu_item;

struct x70_menu_choices {
    unsigned int (*count)(const struct x70_menu_item *item);
    const char *(*label)(const struct x70_menu_item *item, unsigned int index);
    int (*current)(const struct x70_menu_item *item);
    void (*apply)(const struct x70_menu_item *item, unsigned int index);
    int (*allowed)(const struct x70_menu_item *item, unsigned int index);
    void (*checkpoint)(const struct x70_menu_item *item);
    void (*restore)(const struct x70_menu_item *item);
    void (*commit)(const struct x70_menu_item *item, unsigned int index);
    int (*keep_open)(const struct x70_menu_item *item, unsigned int index);
};

struct x70_menu_item {
    struct x70_menu_node *parent;
    int key;
    const char *label;
    const struct x70_menu_choices *dynamic_choices;
    unsigned int choice_capacity;
    unsigned int (*value_resource_fn)(const struct x70_menu_item *item);
};

struct xpp_menu_text {
    unsigned int magic;
    const char *text;
};
enum { XPP_MENU_TEXT_MAGIC = 0x54787058 };
#define XPP_MENU_TEXT(name, string) \
    __attribute__((used, aligned(4))) \
    const struct xpp_menu_text name = { XPP_MENU_TEXT_MAGIC, string }
#define XPP_MENU_TEXT_WORD(name) ((unsigned int)(uintptr_t)&(name))

#define X70_MENU_ITEM(name, kind) const struct x70_menu_item name
/* Unloaded walkthrough metadata; the host check has no section to keep it in. */
#define X70_MENU_CHOICE_KEYS(item, ...) _Static_assert(1, #item)

int x70_menu_refresh_choices(const struct x70_menu_item *item);
void x70_menu_redraw(void);
void x70_menu_refresh_checkpoint(void);
int x70_menu_post(void (*callback)(void));
int xpp_menu_post_pending(void (*callback)(void));

#endif