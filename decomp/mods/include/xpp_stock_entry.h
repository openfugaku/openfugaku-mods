#ifndef XPP_STOCK_ENTRY_H
#define XPP_STOCK_ENTRY_H

/* Convert a mod function pointer at a stock registration boundary. The linker
 * emits one immutable ARM entry per distinct Thumb function, ordered by its
 * tagged address. Keep the original pointer for mod-owned dispatch. */
#ifdef XPP_THUMB_MODS
struct FM_StockVeneer {
    unsigned long instruction;
    unsigned long target;
};

static inline unsigned long FM_stock_entry(unsigned long target)
{
    extern const struct FM_StockVeneer __xpp_stock_veneers_start[];
    extern const struct FM_StockVeneer __xpp_stock_veneers_end[];
    const struct FM_StockVeneer *base = __xpp_stock_veneers_start;
    unsigned long low = 0, high = __xpp_stock_veneers_end - base;

    if (!(target & 1u)) return target;
    while (low < high) {
        unsigned long mid = low + (high - low) / 2u;
        if (base[mid].target < target)
            low = mid + 1u;
        else if (base[mid].target > target)
            high = mid;
        else
            return (unsigned long)&base[mid];
    }
    return 0;
}

#define XPP_STOCK_ENTRY(pointer) ((__typeof__(pointer))FM_stock_entry((unsigned long)(pointer)))
/* After the definition of a timer, task or UI-post callback whose source may
 * link as data text or cold text: gives it an entry. Ordinary text needs none. */
#define XPP_STOCK_CALLBACK(function) \
    static __typeof__(function) xpp_stock_callback_##function __attribute__((alias(#function), used))
#else
#define XPP_STOCK_ENTRY(pointer) (pointer)
#define XPP_STOCK_CALLBACK(function) extern int xpp_stock_callback_unused
#endif

#endif
