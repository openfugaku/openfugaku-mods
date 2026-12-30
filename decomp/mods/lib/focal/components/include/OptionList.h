#ifndef FOCAL_OPTION_LIST_H
#define FOCAL_OPTION_LIST_H

/* A reusable option list: a popover beside its anchor or a full-height sheet. */

#include <stdint.h>

#include "focal_footer.h"
#include "focal_list_page.h"
#include "focal_lazy_list.h"

/* The rows, read on demand while the list lays them out. */
struct Focal_OptionListSource {
    int (*row)(const void *context, unsigned int index, struct Focal_Row *out);
    /* Changes when any row's measured label or icon may change. Without a
     * revision the list measures rows on every declaration. */
    uint32_t (*revision)(const void *context);
    int (*allowed)(const void *context, uint32_t index);
    /* The saved option index, or -1 for the parent's live value. */
    int (*current)(const void *context);
};

struct Focal_OptionListDelegate {
    void (*focused)(void *context, unsigned int index);
    void (*chosen)(void *context, unsigned int index);
    int (*input)(void *context, unsigned int index, const struct Focal_Event *event);
    /* Visible rows or rows on screen once scrolling comes to rest changed. */
    void (*rows)(void *context, const struct Focal_LazyRows *rows);
    /* The user dismissed the list, or it finished moving out. */
    void (*dismissed)(void *context);
    void (*moved_out)(void *context);
};

struct Focal_OptionListProps {
    uint32_t id;                    /* the caller's name for this list, or 0 */
    const struct Focal_OptionListSource *source;
    const struct Focal_OptionListDelegate *delegate;
    void *context;
    unsigned int count;
    int current;                    /* the saved option, or -1 */
    struct Focal_FocusRequest focus;/* index and serial; applied when serial changes */
    const struct Focal_Row *title;  /* a sheet's title, or null */
    /* A strip a sheet keeps between its title and its rows, such as tabs. */
    void (*band)(void *context);
    unsigned short band_height;
    /* The widest icon column, for artwork with an empty margin on its right:
     * the margin then runs under the gap before the label. 0 fits the widest
     * artwork. */
    unsigned short icon_column;
    /* The page a sheet with tabs shows: each has its own rows and scroll position. */
    unsigned short page;
    const char *description;
    const struct Focal_FooterHint *hints;
    unsigned int hint_count;
    uint32_t anchor;                /* popover attachment element; 0: sheet */
    uint32_t underneath;            /* the layer a sheet scales, or 0 */
    unsigned char presented, accent;
};

void Focal_OptionList(struct Focal_OptionListProps props);
#define FOCAL_OPTION_LIST(...) Focal_OptionList((struct Focal_OptionListProps){__VA_ARGS__})

/* Queries are addressed by the caller's list id. */
unsigned int Focal_OptionList_focused(uint32_t list);
int Focal_OptionList_rows(uint32_t list, struct Focal_LazyRows *out);
void Focal_OptionList_scrollMetrics(uint32_t list,
                                     struct Focal_ScrollMetrics *out);
int Focal_OptionList_scrollTo(uint32_t list, float offset, int immediate,
                               uint32_t now_ms);
uint32_t Focal_OptionList_panelID(uint32_t list);

#endif
