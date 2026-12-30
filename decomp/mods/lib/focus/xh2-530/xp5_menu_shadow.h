#ifndef FM_FOCUS_XP5_MENU_SHADOW_H
#define FM_FOCUS_XP5_MENU_SHADOW_H

#include <stddef.h>
#include <stdint.h>

#define XP5_MENU_END_KEY      0x7ffffffe
#define XP5_MENU_RECORD_BYTES 0x60u
#define XP5_MENU_MAX_ROWS     64u
#define XP5_MENU_SHADOW_MAX   4u

struct xp5_menu_row;
struct xp5_menu_node {
    int32_t index;
    int32_t kind;
    int32_t setting;
    int32_t rows_per_page;
    int32_t flags;
    int32_t reserved;
    struct xp5_menu_node *parent;
    struct xp5_menu_row *children;
    uint8_t *records;
    uint16_t ordinal;
};
struct xp5_menu_row {
    int32_t key;
    int32_t reserved;
    struct xp5_menu_node *child;
};
_Static_assert(sizeof(struct xp5_menu_node) == 0x38, "LP64 menu node size");
_Static_assert(sizeof(struct xp5_menu_row) == 16, "LP64 menu row size");

struct xp5_menu_shadow {
    uint8_t *arena;
    size_t capacity;
    size_t used;
    uint32_t levels;
    struct xp5_menu_node *stock[XP5_MENU_SHADOW_MAX];
    struct xp5_menu_node *copy[XP5_MENU_SHADOW_MAX];
};

struct xp5_menu_page_layout {
    int32_t tab_key;
    int32_t page_key;
    int32_t row_key;
    int32_t template_index;
};

struct xp5_menu_shadow_page {
    struct xp5_menu_node node;
    struct xp5_menu_row rows[2];
    uint32_t records[2][XP5_MENU_RECORD_BYTES / 4u];
};

struct xp5_menu_shadow_choice {
    struct xp5_menu_node node;
    uint32_t count;
    uint32_t context;
    int (*current)(uint32_t context);
    int (*apply)(uint32_t context, uint32_t value);
};

void xp5_menu_copy(void *to, const void *from, size_t size);
int xp5_menu_attach_page(struct xp5_menu_shadow *shadow, struct xp5_menu_shadow_page *page,
                         struct xp5_menu_node *root, const struct xp5_menu_node *layout,
                         const struct xp5_menu_page_layout *attachment,
                         uint32_t title, uint32_t caption);
int xp5_menu_build_choice(struct xp5_menu_shadow_choice *choice,
                          const struct xp5_menu_node *layout, struct xp5_menu_node *parent,
                          int32_t setting, uint32_t title, const uint32_t *labels,
                          struct xp5_menu_row *rows, uint32_t (*records)[XP5_MENU_RECORD_BYTES / 4u]);
int xp5_menu_choice_commit(const struct xp5_menu_shadow_choice *choice, uint32_t value);
struct xp5_menu_node *xp5_menu_shadow_map(const struct xp5_menu_shadow *shadow, struct xp5_menu_node *node);
int xp5_menu_shadow_owns(const struct xp5_menu_shadow *shadow, const void *ptr);

#endif
