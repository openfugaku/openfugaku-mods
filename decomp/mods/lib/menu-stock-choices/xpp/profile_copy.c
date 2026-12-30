/* Observe native custom-profile copies after stock has copied the native fields. */
#include "fm_hook.h"
#include "xpp_menu_stock.h"

typedef int custom_profile_copy_fn(unsigned int, unsigned int, unsigned int);

void xpp_menu_stock_profile_copy_complete(unsigned int source, unsigned int destination, unsigned int kind);

int xpp_stock_profile_copy_hook(unsigned int *args)
{
    (void)args;
    return 0;
}

FM_HOOK_ENTRY_ARGS_CHAIN(custom_profile_copy, xpp_stock_profile_copy_hook, 0xe92d48f0,
                    xpp_stock_profile_copy_chain);

int xpp_stock_profile_copy_chain(unsigned int source, unsigned int destination, unsigned int kind)
{
    int result = FM_ENTRY_ARGS_STOCK(xpp_stock_profile_copy_hook, custom_profile_copy_fn)(source, destination, kind);
    xpp_menu_stock_profile_copy_complete(source, destination, kind);
    return result;
}
