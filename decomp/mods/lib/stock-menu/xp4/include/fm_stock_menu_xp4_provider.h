#ifndef FM_STOCK_MENU_XP4_H
#define FM_STOCK_MENU_XP4_H

#include <stdint.h>
#include "fm_stock_menu_xp4_facts.h"
#include "../../include/fm_stock_menu.h"

#define FM_STOCK_MENU_XP4_ROW_LIMIT 1024u
#define FM_STOCK_MENU_XP4_KEY_LIMIT 4096u
#define FM_STOCK_MENU_XP4_PAGE_LIMIT 256u
#define FM_STOCK_MENU_XP4_DEPTH_LIMIT 16u
#define FM_STOCK_MENU_XP4_RECORD_WORDS 12u

struct FM_StockMenuXp4Table;

struct FM_StockMenuXp4Row {
    uint32_t key;
    const struct FM_StockMenuXp4Table *child;
};

struct FM_StockMenuXp4Record {
    uint32_t word[FM_STOCK_MENU_XP4_RECORD_WORDS];
};

struct FM_StockMenuXp4Table {
    uint16_t index;
    uint8_t kind;
    uint8_t flags;
    uint16_t property;
    uint16_t reserved;
    uint32_t rows_per_page;
    uint32_t zero;
    const struct FM_StockMenuXp4Table *parent;
    const struct FM_StockMenuXp4Row *rows;
    const struct FM_StockMenuXp4Record *resources;
    uint32_t id;
};

struct FM_StockMenuXp4KeyEntry {
    uint16_t key;
    uint16_t reserved;
    const struct FM_StockMenuXp4Table *table;
};

#if defined(__arm__)
_Static_assert(sizeof(struct FM_StockMenuXp4Row) == 8, "XP4 menu row layout");
_Static_assert(sizeof(struct FM_StockMenuXp4Record) == 0x30, "XP4 menu record layout");
_Static_assert(sizeof(struct FM_StockMenuXp4Table) == 0x20, "XP4 menu table header layout");
_Static_assert(sizeof(struct FM_StockMenuXp4KeyEntry) == 8, "XP4 key list entry layout");
#endif

/* Stock row status routine (target symbol). */
int menucom_request(unsigned int property, unsigned int item);

/* Overridable table root list, UI mode and row status hooks for host tests. */
#ifndef FM_STOCK_MENU_XP4_KEY_ENTRIES
#define FM_STOCK_MENU_XP4_KEY_ENTRIES() \
    ((const struct FM_StockMenuXp4KeyEntry *)(uintptr_t)FM_STOCK_MENU_XP4_KEY_LIST)
#endif
#ifndef FM_STOCK_MENU_XP4_MODE
#define FM_STOCK_MENU_XP4_MODE() \
    (*(const volatile unsigned char *)(uintptr_t)FM_STOCK_MENU_XP4_MODE_ADDRESS)
#endif
#ifndef FM_STOCK_MENU_XP4_AVAILABILITY
#define FM_STOCK_MENU_XP4_AVAILABILITY(property, key) \
    menucom_request((property), (key))
#endif

#ifdef FM_STOCK_MENU_XP4_TEST_RESET
void FM_StockMenuXp4_reset(void);
#endif

#endif
