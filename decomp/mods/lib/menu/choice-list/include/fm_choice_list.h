#ifndef FM_CHOICE_LIST_H
#define FM_CHOICE_LIST_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_menu_shadow_choices.h"
#include "fm_menu_xp5.h"

/* One row of a list: its caption and the options its detail lists. The
 * captions are permanent UTF-16 strings; a string used by several rows or
 * options (SHOW, HIDE) is published once, by its address. */
struct fm_choice_row {
    const uint16_t *label;
    unsigned int count;                   /* nonempty slice of the option pool */
    const uint16_t *const *options;       /* count captions */
    unsigned int context;
    int (*current)(unsigned int context); /* the index of the current option */
    int (*apply)(unsigned int context, unsigned int index); /* nonzero: applied */
    /* A row that opens a list of its own (a page inside a page): the group's place in the groups handed to
     * FM_ChoiceList_attachGroups plus one, a group after the one the row is in. Such a row has no options,
     * value or apply, and the group it opens is not a row of the FUJIMOD page. */
    unsigned int opens;
};

/* A list under the FUJIMOD page, or under a row of another list: the caption of its row on the page and the
 * rows it lists. A list is nested when a row of an earlier list opens it. */
struct fm_choice_group {
    const uint16_t *label;
    const struct fm_choice_row *rows;
    unsigned int count;
};

/* A list with rows that open others, as stock reads it to draw (FM_MenuStock_setListView). */
#define FM_CHOICE_VIEW_ROWS 10
struct fm_choice_view {
    struct fm_menu_node node;
    struct fm_menu_row rows[FM_CHOICE_VIEW_ROWS + 1];
};

/* The memory a list is built in, sized by its caller for the rows, total options
 * across all rows and lists it will hold: a caller that shows one list of two-option rows
 * does not pay for a caller that shows three lists of four. Define one with
 * FM_CHOICE_LIST_STORAGE. */
struct fm_choice_list_storage {
    unsigned int rows, option_capacity, groups, view_capacity;
    /* Its captions have IDs of their own or the lists are refused: the caller changes them itself, or nests lists.
     * Otherwise lists that do not fit share a pool of IDs (list.c). */
    bool permanent;
    const uint16_t **captions;
    unsigned int *indexes;
    uint32_t *labels;
    struct fm_menu_node *lists;
    struct fm_menu_row *list_rows;
    uint32_t (*list_records)[FM_MENU_RECORD_BYTES / 4];
    struct fm_menu_shadow_choice *choices;
    struct fm_menu_row *option_rows;
    uint32_t (*option_records)[FM_MENU_RECORD_BYTES / 4];
    struct fm_choice_view *views;
};

#define FM_CHOICE_LIST_FIXED 2 /* the page title and its version */
/* The settings of a list's rows are the target's setting ids: the most rows one list shows. */

/* No list has a row that opens another. */
#define FM_CHOICE_LIST_STORAGE(name, R, O, G) FM_CHOICE_LIST_STORAGE_(name, R, O, G, 0, false)
/* V lists at most have rows that open others; the captions are permanent. */
#define FM_CHOICE_LIST_STORAGE_NESTED(name, R, O, G, V) FM_CHOICE_LIST_STORAGE_(name, R, O, G, V, true)
#define FM_CHOICE_LIST_STORAGE_(name, R, O, G, V, P)                                         \
    static struct fm_choice_view name##_views[V];                                               \
    static const uint16_t *name##_captions[FM_CHOICE_LIST_FIXED + (G) + (O) + (R)];             \
    static unsigned int name##_indexes[(G) + (O) + (R)];                                        \
    static uint32_t name##_labels[(O)];                                                         \
    static struct fm_menu_node name##_lists[G];                                                 \
    static struct fm_menu_row name##_list_rows[(R) + (G)];                                      \
    static uint32_t name##_list_records[(R) + (G)][FM_MENU_RECORD_BYTES / 4];                   \
    static struct fm_menu_shadow_choice name##_choices[R];                                      \
    static struct fm_menu_row name##_option_rows[(R) + (O)];                                    \
    static uint32_t name##_option_records[(R) + (O)][FM_MENU_RECORD_BYTES / 4];                 \
    static const struct fm_choice_list_storage name = {                                         \
        (R), (O), (G), (V), (P), name##_captions, name##_indexes, name##_labels, name##_lists,  \
        name##_list_rows, name##_list_records, name##_choices, name##_option_rows,              \
        name##_option_records, name##_views}

/* The rows the target can show in each list: its setting ids, at
 * most `limit`. */
unsigned int FM_ChoiceList_capacity(unsigned int limit);

/* Publish the captions, attach the FUJIMOD page and one list row per group
 * with its list, and build one detail node per row in `storage`. Returns 0, or
 * -1 when a group or row does not fit the storage or the target's setting ids,
 * or a stock piece is missing. The page's own rows are replaced only when every
 * list was built: after a failure the page shows its stock rows. */
int FM_ChoiceList_attachGroups(const struct fm_choice_list_storage *storage,
                               const struct fm_choice_group *groups, unsigned int count);

/* A computed list: position i of storage row `row` now shows the option the
 * row described at slots[i], for count positions, at most the row's count. */
void FM_ChoiceList_setOptions(const struct fm_choice_list_storage *storage, unsigned int row,
                              const unsigned int *slots, unsigned int count);

/* The same for one list labelled `list_label`. */
int FM_ChoiceList_attach(const struct fm_choice_list_storage *storage, const uint16_t *list_label,
                         const struct fm_choice_row *rows, unsigned int count);

#endif
