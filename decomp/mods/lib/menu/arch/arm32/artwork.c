/* Semantic setting/option artwork, emitted by assets.json and linked once. */
#include "internal.h"
#include <string.h>
extern const struct x70_menu_artwork __x70_menu_artwork_start[];
extern const unsigned int __x70_menu_artwork_index[], __x70_menu_artwork_entries[];
#define OFF(type, field) __builtin_offsetof(struct type, field)
const unsigned int x70_menu_artwork_contract[]
__attribute__((used, aligned(4), section(".x70mod.menu_artwork_layout"))) = {
    X70_MENU_ARTWORK_LAYOUT_MAGIC, 3, sizeof(struct x70_menu_item), sizeof(struct x70_menu_artwork),
    OFF(x70_menu_item, q_assignable), OFF(x70_menu_item, option_names),
    OFF(x70_menu_item, qtile_value), OFF(x70_menu_item, choices),
    sizeof(struct x70_setting_choice), OFF(x70_setting_choice, name),
    OFF(x70_menu_artwork, item), OFF(x70_menu_artwork, option),
    OFF(x70_menu_artwork, role), OFF(x70_menu_artwork, resource),
    OFF(x70_menu_item, icon_resource), OFF(x70_menu_item, icon_resource_fn),
    OFF(x70_menu_item, icon)
};
const struct x70_menu_artwork *x70_menu_artwork_find(const struct x70_menu_item *item, int option, unsigned int role)
{
    const struct x70_menu_artwork *art;
    const char *name = 0;
    unsigned int address=(unsigned int)item, first=(unsigned int)__x70_menu_items_start;
    unsigned int ordinal, start, count, i;
    if (!item || address<first || address>=(unsigned int)__x70_menu_items_end ||
        (address-first)%sizeof *item) return 0;
    ordinal=(address-first)/sizeof *item;
    start=__x70_menu_artwork_index[ordinal*2];
    count=__x70_menu_artwork_index[ordinal*2+1];
    if (!count) return 0;
    if (option >= 0) {
        if ((unsigned int)option >= x70_menu_choice_capacity(item)) return 0;
        name = item->option_names ? item->option_names[option] :
               item->choices ? item->choices[option].name : 0;
        if (!name) return 0;
    }
    for (i=0;i<count;++i) {
        art=(const struct x70_menu_artwork *)((const unsigned char *)__x70_menu_artwork_start+
            __x70_menu_artwork_entries[start+i]);
        if (art->role == role &&
            ((!name && !art->option) || (name && art->option && !strcmp(name, art->option))))
            return art;
    }
    return 0;
}
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option, unsigned int role)
{
    const struct x70_menu_artwork *art=x70_menu_artwork_find(item,option,role);
    return art ? art->resource : 0;
}
void x70_menu_qtile_value(const struct x70_menu_item *item, unsigned int index,
                          struct x70_menu_qtile_value *value)
{
    value->primary = value->secondary = 0;
    if (!item || !item->q_assignable || index >= x70_menu_choice_capacity(item)) return;
    if (item->qtile_value) item->qtile_value(item, index, value);
    else value->primary = x70_menu_artwork_icon(item, index, X70_QTILE_ICON);
}
void x70_menu_qtile_choice_text(const struct x70_menu_item *item, unsigned int index,
                                struct x70_menu_qtile_value *value)
{
    value->primary = x70_menu_choice_resource(item, index);
    value->secondary = 0;
}

unsigned int x70_menu_artwork_caption(const struct x70_menu_item *item, unsigned int role)
{
    const struct x70_menu_artwork *art=x70_menu_artwork_find(item,-1,role);
    return art ? art->caption : 0;
}
const char *x70_menu_artwork_caption_text(const struct x70_text_resource *resource)
{
    return ((const struct x70_menu_artwork_caption *)resource)->item->label;
}
