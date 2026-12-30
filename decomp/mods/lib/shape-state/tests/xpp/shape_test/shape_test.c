/* Test mod for lib/shape-state and the framing over live view on the X-T20 2.11 (test_shape_xt20.py):
 * SURROUND VIEW declared as a row of shape-state's
 * SHAPE & ASPECT page.
 * The page is on the I.Q. page, so the engine makes it flat. Its FM_BootSettings enrollment runs
 * from lib/xpp-settings' late start; shape_test_enrolled counts it. */
#include "fm_event.h"
#include "x70_settings.h"
#include "shape_framing.h"
#include "x70_menu.h"

/* The record the build writes for SHAPE & ASPECT. */
extern const struct x70_menu_item shape_item;

static const struct x70_setting_choice surrounds[] = {
    {"black", SHAPE_BLACK}, {"semi_transparent", SHAPE_SEMI_TRANSPARENT},
    {"line", SHAPE_LINE}, {0, 0}
};
static const char *const surround_labels[] = {"BLACK", "SEMI-TRANSPARENT", "LINE"};

X70_MENU_ITEM(shape_test_surround_item, VALUE) = {
    .parent_item = &shape_item, .key = 3, .label = "SURROUND VIEW", .short_label = "SURROUND",
    .file = &shape_settings, .value = &shape_surround_view,
    .choices = surrounds, .choice_labels = surround_labels,
    .q_context_free = 1, .q_assignable = 1
};

volatile unsigned int shape_test_enrolled;
static void enroll(void)
{
    shape_register(SHAPE_SURROUND);
    ++shape_test_enrolled;
}
FM_ON(FM_BootSettings, enroll);

static void answer(const struct FM_StockDisplayFramingQuery *query) { shape_answer_framing(query); }
FM_ON(FM_StockDisplayFramingQuery, answer);
