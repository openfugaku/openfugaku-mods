/* X-Processor 5 records for stock-diagnostics. Every function only loads.
 *
 * Pages: the kernel's allocator of translation-table pages hands out pages
 * of STOCK_PAGE_BYTES from a pool at STOCK_PAGE_POOL in ascending order and
 * counts them in a 32-bit cell (STOCK_PAGE_COUNT); it takes a page from its
 * free list first and a new one only when the list is empty, up to
 * STOCK_PAGE_LIMIT, so the count is the pool's high-water mark.
 *
 * Stacks: the record of task n is entry n - 1 of STOCK_TASK_TABLE,
 * STOCK_TASK_ENTRY_BYTES each, with the stack's lowest and highest byte at
 * STOCK_TASK_STACK_BOUNDS and its size (32 bits) at STOCK_TASK_STACK_SIZE;
 * the kernel fills a new task's stack with STOCK_TASK_STACK_FILL. A mod
 * that runs a task on a stack of its own writes that stack's bounds into
 * the record while it does (tasks/xp5/stock), so bounds that do not span
 * the recorded size are not the task's own.
 *
 * The loader: the SD card loader keeps its status (lib/xe5-card-bundle's
 * three words) at CARD_LOADER_STATUS, in a page stock clears at start-up,
 * its times (FM_Xe5Times, four words) right behind it, and the page-table
 * guard (FM_Xe5Guard) right behind those. The guard reader loads that
 * record only; it does not load the page-count cell.
 *
 * The UI: the state word of stock's shooting screen (16 bits at
 * STOCK_SETTING_SCREEN_STATE, the one the stock settings part asks) and the
 * UI loop's wait mark (the byte at UI_LOOP_WAITING, the one the input part
 * reads), each a load.
 *
 * The image: from the link's region symbols; the loader places images
 * below MOD_LOAD_WINDOW_END, the hook island. */
#include "../include/fm_stock_diagnostics.h"
#include "stock_diagnostics_xp5_target.generated.h"

typedef __UINTPTR_TYPE__ address_t;

int FM_StockDiagnostics_pages(const void *image_start, struct FM_StockDiagnosticsPages *out)
{
    const address_t pool = STOCK_DIAGNOSTICS_XP5_STOCK_PAGE_POOL;
    const address_t image = (address_t)image_start;
    const address_t page = STOCK_DIAGNOSTICS_XP5_STOCK_PAGE_BYTES;
    const unsigned int limit = STOCK_DIAGNOSTICS_XP5_STOCK_PAGE_LIMIT;
    out->count = (const volatile unsigned int *)(address_t)STOCK_DIAGNOSTICS_XP5_STOCK_PAGE_COUNT;
    out->limit = limit;
    out->image_page = image >= pool && image < pool + limit * page
        ? (unsigned int)((image - pool) / page) : limit;
    return 1;
}

int FM_StockDiagnostics_taskStack(unsigned int task, struct FM_StockDiagnosticsStack *out)
{
    const volatile unsigned char *record;
    address_t low, high;
    unsigned int bytes;
    if (!task)
        return 0;
    record = (const volatile unsigned char *)(address_t)STOCK_DIAGNOSTICS_XP5_STOCK_TASK_TABLE +
             (address_t)(task - 1u) * STOCK_DIAGNOSTICS_XP5_STOCK_TASK_ENTRY_BYTES;
    low = *(const volatile address_t *)(record + STOCK_DIAGNOSTICS_XP5_STOCK_TASK_STACK_BOUNDS);
    high = *(const volatile address_t *)(record + STOCK_DIAGNOSTICS_XP5_STOCK_TASK_STACK_BOUNDS + 8u);
    bytes = *(const volatile unsigned int *)(record + STOCK_DIAGNOSTICS_XP5_STOCK_TASK_STACK_SIZE);
    if (!low || !bytes || high < low || high - low + 1u != bytes)
        return 0;
    out->low = (const volatile unsigned char *)low;
    out->bytes = bytes;
    out->fill = STOCK_DIAGNOSTICS_XP5_STOCK_TASK_STACK_FILL;
    return 1;
}

int FM_StockDiagnostics_loader(struct FM_StockDiagnosticsLoader *out)
{
    const volatile unsigned int *status =
        (const volatile unsigned int *)(address_t)STOCK_DIAGNOSTICS_XP5_CARD_LOADER_STATUS;
    out->attempted = status[0];
    out->step = status[1];
    out->detail = status[2];
    out->held = status[3];
    out->held_tick = status[4];
    out->open_tick = status[5];
    out->read_tick = status[6];
    return 1;
}

int FM_StockDiagnostics_guard(struct FM_StockDiagnosticsGuard *out)
{
    const volatile unsigned int *status =
        (const volatile unsigned int *)(address_t)STOCK_DIAGNOSTICS_XP5_CARD_LOADER_STATUS;
    const volatile unsigned int *guard = status + 7;
    out->state = guard[0];
    out->first_page = guard[1];
    out->soft = guard[2];
    out->hard = guard[3];
    out->polls = guard[4];
    out->peak = guard[5];
    out->last = guard[6];
    return 1;
}

int FM_StockDiagnostics_retreat(struct FM_StockDiagnosticsRetreat *out)
{
    const volatile unsigned int *status =
        (const volatile unsigned int *)(address_t)STOCK_DIAGNOSTICS_XP5_CARD_LOADER_STATUS;
    const volatile unsigned int *guard = status + 7;
    out->max_step = guard[7];
    out->start_count = guard[8];
    out->start_tick = guard[9];
    out->done_count = guard[10];
    out->done_tick = guard[11];
    out->drains = guard[12];
    out->forced = guard[13];
    return 1;
}

int FM_StockDiagnostics_ui(struct FM_StockDiagnosticsUi *out)
{
    out->screen = *(const volatile unsigned short *)(address_t)STOCK_DIAGNOSTICS_XP5_STOCK_SETTING_SCREEN_STATE;
    out->waiting = *(const volatile unsigned char *)(address_t)STOCK_DIAGNOSTICS_XP5_UI_LOOP_WAITING;
    return 1;
}
