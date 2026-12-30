/* Stock-choice preview context from the located menu cursor: 1 when the open
 * node is the setting's ordinary picker, 2 when the open Q grid's selected
 * tile is the setting. A body whose Q root is not proved has no Q context. */
#include "x70_settings_preview.h"
#include "fm_settings_gates.h"
#include "fm_settings_preview_facts.h"

/* The generator writes the facts for translate-form bodies; entry-form
 * bodies keep their per-body preview library until they migrate. */
#ifdef FM_SETTINGS_PREVIEW_CURSOR_ACTIVE_OFFSET

extern unsigned char menu_cursor[];

#define WORD(base, offset) (*(const volatile unsigned int *)((const unsigned char *)(base) + (offset)))

static const unsigned char *open_node(void)
{
    if (!WORD(menu_cursor, FM_SETTINGS_PREVIEW_CURSOR_ACTIVE_OFFSET)) return 0;
    return (const unsigned char *)WORD(menu_cursor, FM_SETTINGS_PREVIEW_CURSOR_NODE_OFFSET);
}

static int quick(const unsigned char *node)
{
#ifdef FM_SETTINGS_PREVIEW_QUICK_KIND
    return WORD(node, FM_SETTINGS_PREVIEW_NODE_KIND_OFFSET) == FM_SETTINGS_PREVIEW_QUICK_KIND;
#else
    (void)node;
    return 0;
#endif
}

static unsigned int setting(const unsigned char *node)
{
    return WORD(node, FM_SETTINGS_PREVIEW_NODE_SETTING_OFFSET);
}

int x70_settings_preview_is_ordinary(unsigned int id)
{
    const unsigned char *node = open_node();
    return node && !quick(node) && setting(node) == id;
}

int x70_settings_preview_context(unsigned int id)
{
    const unsigned char *node = open_node(), *children, *child;

    if (!node) return fm_settings_live_preview_context(id);
    if (!quick(node)) return setting(node) == id;
    children = (const unsigned char *)WORD(node, FM_SETTINGS_PREVIEW_NODE_CHILDREN_OFFSET);
    if (!children) return 0;
    /* {key, node} rows */
    child = (const unsigned char *)WORD(children, 8u * WORD(menu_cursor, FM_SETTINGS_PREVIEW_CURSOR_START_OFFSET) + 4u);
    return child && setting(child) == id ? 2 : 0;
}

#ifdef FM_SETTINGS_PREVIEW_QUICK_KIND
const unsigned int x70_settings_preview_quick_kind = FM_SETTINGS_PREVIEW_QUICK_KIND;
#else
/* No proved Q root: no menu index matches. */
const unsigned int x70_settings_preview_quick_kind = 0xffffffffu;
#endif

#endif
