#include <assert.h>

#include "navigation.h"
#include "fm_menu_stock_choices.h"
#include "position.h"

struct fm_menu_node *volatile menu_cursor;

const struct menu_registry_row {
    int index;
    int reserved;
    struct fm_menu_node *node;
} menu_registry[] = {{0}};

int FM_MenuStock_configure(void)
{
    return 0;
}

int FM_MenuPosition_hold(void)
{
    return 1;
}

void menu_submit_action(int action, int reason)
{
    (void)action;
    (void)reason;
}

static unsigned int visits;

static bool decline(const struct fm_menu_node *node, int *transport)
{
    (void)node;
    (void)transport;
    ++visits;
    return false;
}

static bool accept(const struct fm_menu_node *node, int *transport)
{
    (void)node;
    assert(visits == 7);
    *transport = 8;
    return true;
}

/* The address check answers as a compare with every row's node does. */
static void a_choice_row_is_known_by_its_address(void)
{
    static struct fm_menu_shadow_choice rows[5];
    static struct fm_menu_node other;
    const unsigned char *bytes = (const unsigned char *)rows;
    for (unsigned int count = 0; count <= 5; ++count)
        for (unsigned int at = 0; at < sizeof rows + 8; at += 4) {
            /* On every row, between two rows, past the end. */
            const struct fm_menu_node *node = (const struct fm_menu_node *)(const void *)(bytes + at);
            bool expected = false;
            for (unsigned int row = 0; row < count; ++row)
                expected |= node == &rows[row].node;
            assert(FM_MenuStock_isChoiceRow(rows, count, node) == expected);
        }
    assert(!FM_MenuStock_isChoiceRow(rows, 5, &other));
    assert(!FM_MenuStock_isChoiceRow(0, 0, &other));
    assert(!FM_MenuStock_isChoiceRow(0, 3, 0));
    assert(FM_MenuStock_isChoiceRow(rows, 5, &rows[4].node));
    assert(!FM_MenuStock_isChoiceRow(rows, 4, &rows[4].node));
}

static unsigned int kept, dropped;
static const struct fm_menu_node *left;

static void note_left(const struct fm_menu_node *list, bool confirmed)
{
    left = list;
    ++*(confirmed ? &kept : &dropped);
}

/* Every extension that asks hears which list is left, and how. */
static void a_left_list_reaches_every_extension(void)
{
    static const struct fm_menu_node list;
    FM_MenuStock_listLeft(&list, true);
    assert(left == &list && kept == 2 && dropped == 0);
    FM_MenuStock_listLeft(&list, false);
    assert(kept == 2 && dropped == 2);
}

int main(void)
{
    a_choice_row_is_known_by_its_address();
    static const struct FM_MenuStockExtension extensions[] = {
        {.print_route = decline, .list_left = note_left},
        {.print_route = decline},
        {.print_route = decline},
        {.print_route = decline},
        {.print_route = decline},
        {.print_route = decline},
        {.print_route = decline},
        {.print_route = accept, .list_left = note_left},
        {.print_route = decline},
    };
    for (unsigned int i = 0; i < 8; ++i)
        assert(FM_MenuStock_extend(&extensions[i]));
    assert(!FM_MenuStock_extend(&extensions[8]));
    int transport = 0;
    assert(FM_MenuStock_printRoute(NULL, &transport));
    assert(transport == 8);
    a_left_list_reaches_every_extension();
}
