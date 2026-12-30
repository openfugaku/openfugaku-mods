/* Stock's placeholder rows (no caption word, "__DUMMY__" in the value word) are not listed, and an
 * empty slot (no caption and no value word, an empty MY MENU slot) is. */
#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include <stdio.h>
#include <string.h>

#define ROW_END 0x7ffffffeu
enum { TAB_KEY = 0x40, DUMMY_VALUE = 0x5000, OTHER_VALUE = 0x5001 };

static unsigned int failures;
#define CHECK(condition) do { if (!(condition)) { ++failures; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

/* Rows: captioned, placeholder, empty slot, captioned, caption-less with another string. */
static const struct menu_row rows[] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {ROW_END, 0}};
static const struct menu_resource resources[] = {
    {{0, 0x2000, 0}}, {{0, 0, DUMMY_VALUE}}, {{0, 0, 0}}, {{0, 0x2001, 0}}, {{0, 0, OTHER_VALUE}},
};
static const struct menu_table table = {1, rows, resources};

static int text(unsigned int resource, char *out, unsigned int capacity)
{
    return snprintf(out, capacity, resource == DUMMY_VALUE ? "__DUMMY__" : "%x", resource) > 0;
}

static const struct Focalized_XppMenuModel model = {
    .first_tab_key = TAB_KEY, .tabs = 1, .max_rows = 8, .caption_word = 1, .value_word = 2,
    .text = text,
};

int main(void)
{
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 0));
    CHECK(Focalized_xppPlaceholderRow(&model, &table, 1));
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 2)); /* an empty MY MENU slot */
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 3));
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 4)); /* another string */
    if (failures) fprintf(stderr, "%u failed\n", failures);
    return failures != 0;
}
