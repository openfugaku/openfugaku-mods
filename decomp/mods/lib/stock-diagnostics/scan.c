/* The portable half of stock-diagnostics: a bounded, read-only search of a
 * memory window for bytes that are not zero, and the deepest use of a
 * stack the kernel filled. Both only load. */
#include "include/fm_stock_diagnostics.h"

typedef const volatile unsigned char *bytes_t;
typedef const volatile unsigned long long *words_t;

enum { WORD = sizeof(unsigned long long) };

void FM_StockDiagnostics_scanStart(struct FM_StockDiagnosticsScan *scan, bytes_t start, bytes_t end)
{
    *scan = (struct FM_StockDiagnosticsScan){0};
    scan->start = start;
    scan->end = end > start ? end : start;
    scan->next = scan->start;
}

static void note(struct FM_StockDiagnosticsScan *scan, bytes_t at)
{
    if (!scan->found)
        scan->first = at;
    ++scan->found;
}

unsigned int FM_StockDiagnostics_scanStep(struct FM_StockDiagnosticsScan *scan, unsigned int budget)
{
    bytes_t at = scan->next, stop;
    unsigned int read;
    if (scan->end == scan->start)
        return 0;
    if (budget < WORD)
        budget = WORD;
    stop = (unsigned int)(scan->end - at) > budget ? at + budget : scan->end;
    read = (unsigned int)(stop - at);
    /* Bytes up to a word boundary, whole words, then the bytes left. */
    while (at < stop && ((__UINTPTR_TYPE__)at & (WORD - 1u))) {
        if (*at)
            note(scan, at);
        ++at;
    }
    while ((unsigned int)(stop - at) >= WORD) {
        const unsigned long long word = *(words_t)at;
        if (word) {
            unsigned int byte;
            for (byte = 0; byte < WORD; ++byte)
                if (word >> (8u * byte) & 0xffu)
                    note(scan, at + byte);
        }
        at += WORD;
    }
    while (at < stop) {
        if (*at)
            note(scan, at);
        ++at;
    }
    scan->next = at;
    if (at == scan->end) {
        ++scan->passes;
        scan->last_found = scan->found;
        scan->last_first = scan->first;
        scan->found = 0;
        scan->first = 0;
        scan->next = scan->start;
    }
    return read;
}

unsigned int FM_StockDiagnostics_stackUsed(const struct FM_StockDiagnosticsStack *stack)
{
    bytes_t at = stack->low, end = stack->low + stack->bytes;
    const unsigned char fill = (unsigned char)stack->fill;
    const unsigned long long fills = 0x0101010101010101ull * fill;
    /* From the lowest byte up to the first that is not the fill. */
    while (at < end && ((__UINTPTR_TYPE__)at & (WORD - 1u)) && *at == fill)
        ++at;
    if (at < end && !((__UINTPTR_TYPE__)at & (WORD - 1u)))
        while ((unsigned int)(end - at) >= WORD && *(words_t)at == fills)
            at += WORD;
    while (at < end && *at == fill)
        ++at;
    return (unsigned int)(end - at);
}
