/* The declarations compile on the host, and a mode that offers its own
 * DRIVE choice needs no value names, tile values or stock requests. */
#include "x70_drive_modes.h"

static int selected(void) { return 0; }
static void stock_selected(void) {}
static void activate(void) {}

int main(void)
{
    static const char *const labels[] = {"FOCUS BKT"};
    const struct x70_drive_mode mode = {.icon = 1, .label = "FOCUS BKT", .after = 5, .setting = 1,
        .first_key = 1, .count = 1, .plain = 1, .labels = labels, .selected = selected,
        .stock_selected = stock_selected, .activate = activate, .own_action = 1};
    return mode.value_names || mode.tile_value || mode.request_stock || X70_DRIVE_VIRTUAL_KEY != 32u;
}
