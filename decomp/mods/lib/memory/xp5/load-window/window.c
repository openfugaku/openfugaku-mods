#include "fm_xp5_load_window.h"
#include "memory_xp5_load_window_target.generated.h"

_Static_assert(MEMORY_XP5_LOAD_WINDOW_STOCK_PAGE_BYTES == FM_XE5_PAGE_SIZE,
               "The SD card loader checks whole translation table pages");

const FM_Xe5Window FM_Xp5Load_window = {
    MEMORY_XP5_LOAD_WINDOW_MOD_LOAD_WINDOW_FIRST,
    MEMORY_XP5_LOAD_WINDOW_MOD_LOAD_WINDOW_END,
    MEMORY_XP5_LOAD_WINDOW_STOCK_PAGE_POOL,
    MEMORY_XP5_LOAD_WINDOW_STOCK_PAGE_BYTES,
    MEMORY_XP5_LOAD_WINDOW_STOCK_PAGE_LIMIT,
    MEMORY_XP5_LOAD_WINDOW_MOD_LOAD_MARGIN_PAGES,
};

uint32_t FM_Xp5Load_pageCount(void)
{
    return *(const volatile uint32_t *)MEMORY_XP5_LOAD_WINDOW_STOCK_PAGE_COUNT;
}
