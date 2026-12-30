/* The X-T3's stock string decoder, which Focalized_xt3ResourceText applies to a stock string
 * pointer, lets Focalized_xppPlaceholderRow hide stock's "__DUMMY__" row, and still decodes number
 * strings and nothing else. */
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "xpp_menu_lists.h"
#include <stdio.h>
#include <string.h>

#define ROW_END 0x7ffffffeu
enum { DUMMY_WORD = 0x5000, OTHER_WORD = 0x5001, NUMBER_WORD = 0x5002, WORD_TEXT_COUNT = 3 };

static unsigned int failures;
#define CHECK(condition) do { if (!(condition)) { ++failures; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

/* The host's words stand for stock string pointers, which are 32-bit addresses on the camera. */
static const char *const word_text[WORD_TEXT_COUNT] = {"__DUMMY__", "_DUMMY_", " -1.5"};

static int text(unsigned int resource, char *out, unsigned int capacity)
{
    return Focalized_xt3StockStringText(word_text[resource - DUMMY_WORD], out, capacity);
}

int main(void)
{
    char out[16];
    struct menu_row rows[] = {{0, 0}, {ROW_END, 0}};
    struct menu_resource resources[1] = {{{0, 0, 0}}};
    struct menu_table table = {1, rows, resources};
    struct Focalized_XppMenuModel model = {
        .first_tab_key = 0x40, .tabs = 1, .max_rows = 8, .caption_word = 1, .value_word = 2,
        .text = text,
    };

    CHECK(Focalized_xt3StockStringText("__DUMMY__", out, sizeof out) && !strcmp(out, "__DUMMY__"));
    CHECK(!Focalized_xt3StockStringText("__DUMMY__", out, 9)); /* no room for the NUL */
    CHECK(!Focalized_xt3StockStringText("__DUMMY___", out, sizeof out));
    CHECK(!Focalized_xt3StockStringText("FILM", out, sizeof out));
    CHECK(Focalized_xt3StockStringText(" -1.5", out, sizeof out) && !strcmp(out, "-1.5"));
    CHECK(Focalized_xt3StockStringText("+2", out, sizeof out) && !strcmp(out, "+2"));
    CHECK(!Focalized_xt3StockStringText("+", out, sizeof out));

    resources[0].words[2] = DUMMY_WORD;
    CHECK(Focalized_xppPlaceholderRow(&model, &table, 0));
    resources[0].words[2] = OTHER_WORD;
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 0));
    resources[0].words[2] = NUMBER_WORD;
    CHECK(!Focalized_xppPlaceholderRow(&model, &table, 0));
    return failures ? 1 : 0;
}
