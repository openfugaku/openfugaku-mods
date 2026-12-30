#include "api.h"
#include "fm_event.h"
#include "fm_film_rows.h"
#include "../../../../include/fm_stock_row_status.h"

/* Provided by stock-settings/xp5, which encloses this library and so cannot be
 * named in "libs": its film list preferences for the setting of a stock list,
 * with scalars only. It is always linked with this library. */
extern bool FM_StockSettingsXp5FilmList(int setting, int *scope, uint32_t *hidden, uint32_t *protected,
                                        bool *resolved) __attribute__((weak));

/* Stock asks the row availability test (menu_choice_availability) at five
 * places that decide what a list shows. Each is a bl with `setting` in w0 and
 * the row's choice key in w1, and each stores the answer for its caller:
 *   0  menu_rebuild_visible_rows + 0xe0      cache the stepper reads
 *   1  menu_row_descriptor_get + 0x90        row of the current list
 *   2  menu_node_row_descriptor_get + 0xb8   row of the node itself
 *   3  menu_node_row_descriptor_get + 0x154  row of a child node
 *   4  menu_node_row_descriptor_get + 0x1cc  row of a grandchild node */
FM_EVENT_DEFINE(FM_StockRowStatus);

/* The film preferences answer first, then every subscriber of the row. */
static unsigned int film_row(unsigned int setting, unsigned int key)
{
    unsigned int status = menu_choice_availability(setting, key);
    int scope;
    struct FM_FilmRows rows;
    if (FM_StockSettingsXp5FilmList &&
        FM_StockSettingsXp5FilmList((int)setting, &scope, &rows.hidden, &rows.protected, &rows.resolved))
        status = FM_FilmRowStatus(&rows, (enum FM_FilmRowScope)scope, key, status);
    FM_StockRowStatus_emit(&(struct FM_StockRowStatus){setting, key, &status});
    return status;
}

unsigned int FM_StockSettingsXp5FilmRows_row(unsigned int setting, unsigned int key)
{
    return film_row(setting, key);
}

unsigned int FM_StockSettingsXp5FilmRows_describe(unsigned int setting, unsigned int key)
{
    return film_row(setting, key);
}

unsigned int FM_StockSettingsXp5FilmRows_nodeRow(unsigned int setting, unsigned int key)
{
    return film_row(setting, key);
}

unsigned int FM_StockSettingsXp5FilmRows_childRow(unsigned int setting, unsigned int key)
{
    return film_row(setting, key);
}

unsigned int FM_StockSettingsXp5FilmRows_subRow(unsigned int setting, unsigned int key)
{
    return film_row(setting, key);
}
