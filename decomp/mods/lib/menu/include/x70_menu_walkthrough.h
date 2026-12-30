#ifndef X70_MENU_WALKTHROUGH_H
#define X70_MENU_WALKTHROUGH_H
#include "x70_menu.h"

/* Require a captured native parent menu to report this replacement row
 * as hidden. This metadata is unloaded and never changes guest behavior. */
#define X70_MENU_HIDDEN_ROW(item) \
    static const struct x70_menu_item *const walkthrough_hidden_##item \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_hidden_rows"))) = &(item)

/* A normalized setting replacing a stock popup, rather than an appended
 * X70_MENU_ITEM. Unloaded metadata names the view; native transaction identity
 * comes from the copied node before its private setting ID is installed. */
#define X70_MENU_STOCK_SETTING(binding,node,parent,key,capacity,source) \
    ({ static const unsigned int walkthrough_setting[5] \
        __attribute__((used, aligned(4), section(".x70mod.walkthrough_settings"))) = \
        { (unsigned int)&(node), (unsigned int)&(binding), (parent), (key), (capacity) }; \
       struct x70_mod_setting_source walkthrough_source = *(source); \
       walkthrough_source.choice_capacity = (capacity); \
       if (walkthrough_source.native_transaction.owner == X70_MOD_SETTING_WRAPPED_STOCK || \
           walkthrough_source.native_transaction.owner == X70_MOD_SETTING_STAGED_STOCK) \
           walkthrough_source.native_transaction.setting.value = (node).id_8; \
       x70_mod_setting_build(&(binding), &(node), (parent), (key), &walkthrough_source); })

/* Semantic keys of a bounded choice projection. The compiler retains this
 * unloaded inventory independently of runtime availability and menu order.
 * A backend header that already defines the same macro (xpp/xp4's x70_menu.h,
 * whose section has this name) keeps its own copy. */
#ifndef X70_MENU_CHOICE_KEYS
#define X70_MENU_CHOICE_KEYS(item, ...) \
    static const unsigned int walkthrough_choice_keys_##item[] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_choice_keys"))) = { \
        (unsigned int)&(item), sizeof((unsigned int[]){__VA_ARGS__}) / sizeof(unsigned int), __VA_ARGS__ }
#endif

#endif
