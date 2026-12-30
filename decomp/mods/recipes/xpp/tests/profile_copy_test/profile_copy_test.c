/* Test observer for slot recall ordering: sample the native stock getter on the next UI event. */
#include "fm_event.h"
#include "x70_menu.h"
#include "x70mod.h"
#include "xpp_menu_stock.h"

#define FILM_SIMULATION 0x1d4u

X70_SHARED volatile unsigned int profile_copy_test_stock = 0xffffffffu;
X70_SHARED volatile unsigned int profile_copy_test_samples;
X70_SHARED volatile unsigned int profile_copy_test_post_result = 0xffffffffu;
X70_SHARED volatile unsigned int profile_copy_test_register_result = 0xffffffffu;

static void sample_stock(void)
{
    profile_copy_test_stock = x70_settings_current_stock(FILM_SIMULATION);
    ++profile_copy_test_samples;
}

static void copied(unsigned int source, unsigned int destination, unsigned int kind)
{
    if (kind != 0 || source >= 7 || destination != 8) return;
    profile_copy_test_post_result = (unsigned int)x70_menu_post(sample_stock);
}

static void init(void)
{
    profile_copy_test_register_result =
        (unsigned int)xpp_menu_stock_profile_copy_observe(copied);
}
FM_ON(FM_BootScreenOn, init);
