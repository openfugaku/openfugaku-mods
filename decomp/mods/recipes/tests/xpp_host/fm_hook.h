/* fm_hook.h leaves its ARM32 entry hooks out when the host is AArch64. The XPP recipe code
 * calls the stock function through this macro, so give the host checks a plain call. */
#include_next <fm_hook.h>
#ifndef FM_ENTRY_ARGS_STOCK
#define FM_ENTRY_ARGS_STOCK(handler, type) ((__typeof__(type) *)handler##_stock)
#endif
