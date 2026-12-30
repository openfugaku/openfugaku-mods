#ifndef FOCAL_LAZY_LIST_H
#define FOCAL_LAZY_LIST_H

/* Lazy list: React's
 * virtualized list, SwiftUI's LazyVStack (or LazyHStack in a horizontal
 * scroll view: rows then run left to right and the d-pad moves along them).
 * Inside a scroll view it lays out
 * only rows in the scroll window, each row a cell: a layer hosted on the
 * list's layer, laid out alone and kept while its key and size hold. Moving
 * the window adds and removes cells; it lays out every missing visible cell
 * and, starting in the next frame, one offscreen cell per frame out to about
 * a screen beyond the visible rows on each side, toward where the motion is
 * headed first. The list
 * owns focus by index, also for rows not yet built, and a focus decoration
 * layer it positions under the focused row, or under the row a finger
 * presses. A tap on a row focuses and selects it. Nothing here knows about
 * menus. */

#include "focal_ui.h"
#include "focal_scroll_view.h"

enum Focal_LazyRowFocus {
    FOCAL_LAZY_ROW_UNSELECTED,
    FOCAL_LAZY_ROW_INACTIVE,
    FOCAL_LAZY_ROW_ACTIVE,
};

/* What a row component receives as props. */
struct Focal_LazyRow {
    const void *context;
    uint32_t index;
    float width, height;
};

/* What a placement found: [visible_first, visible_end) on screen now, and
 * [resting_first, resting_end) on screen once the scroll comes to rest
 * (where a reveal or a fling is headed, or where a drag holds it). */
struct Focal_LazyRows {
    uint32_t visible_first, visible_end, resting_first, resting_end;
    uint8_t resting_changed;
    uint8_t panned; /* a finger moved the rows since focus last did or a key left them */
};

/* Asks a list to focus row `index`. The list applies it when `serial` differs
 * from the last one it applied. A list can outlive the state that asks (a page
 * shown again keeps its list and builds its rows anew), so state that asks
 * more than once takes each serial from Focal_FocusRequest_nextSerial and
 * never counts its own. */
struct Focal_FocusRequest {
    uint32_t index, serial;
    /* Rows reveal_first..reveal_end - 1 show instead of the focused row and
     * its margin: all of them when they fit, otherwise from the first. */
    uint32_t reveal_first, reveal_end;
    /* Move the viewport by the same distance as a retained row before reveal. */
    float scroll_shift;
};

/* A serial no earlier request had, and never 0. */
uint32_t Focal_FocusRequest_nextSerial(void);

/* How every list moves (no property changes it): the highlight is on the row
 * that takes focus in the next frame, and the rows scroll there with the
 * scroll view's 200 ms glide, which a new step turns from where it is shown.
 * With reduced motion the rows land at once too. */
struct Focal_LazyListProps {
    uint32_t count;
    /* The row extent along the list's axis. Without row_offset, the list
     * reads this once at index 0 and uses it for every row. */
    float (*row_length)(const void *context, uint32_t index);
    /* Lays out one row; props are a struct Focal_LazyRow. Rows are drawn
     * over the focus decoration, so they leave their background clear. */
    Focal_LayerComponent row;
    /* The row's content identity: a cell whose key and size are unchanged is
     * not laid out again. 0 for none (a cell is laid out once). */
    uint32_t (*row_key)(const void *context, uint32_t index);
    /* What the rows' keys, extents and focusability depend on. Declared
     * again with the same nonzero revision and count, the list keeps its
     * cells instead of asking for every visible row's key; 0 asks on each
     * declaration. */
    uint32_t revision;
    /* The focus decoration, laid out at a row's size and moved by its frame;
     * 0 for none. Props are a struct Focal_LazyDecoration; it is laid out
     * again when the list gains or loses focus or its revision changes. */
    Focal_LayerComponent focus_decoration;
    /* Identity of the decoration's content, independent of its position. */
    uint32_t focus_decoration_revision;
    /* Whether row `index` can take focus; 0 means every row can. Moves skip
     * rows that cannot. */
    int (*can_focus)(const void *context, uint32_t index);
    /* A component may inspect an event before the list handles it. Returning
     * nonzero handles the event; otherwise the list keeps its normal focus
     * and selection behavior. */
    Focal_Responder event_first;
    /* OK on the focused row, or a tap on a row (on the focused row only,
     * with tap_focuses_first). */
    void (*on_select)(void *context, uint32_t index);
    /* Focus moved to `index` (keys, the dial, a tap, or a picker's pan). */
    void (*on_focus)(void *context, uint32_t index);
    /* The rows on screen, or those on screen once the scroll comes to rest,
     * changed. */
    void (*on_rows)(void *context, const struct Focal_LazyRows *rows);
    /* The app's model; it outlives the list. */
    void *context;
    /* Keep the focused row at the viewport's center (a picker wheel): the
     * decoration stays at the center and panning changes the focused row. */
    uint8_t centered_focus;
    /* Commit the center reached by a pan only after momentum ends. */
    uint8_t settle_pan;
    /* Center the opening row on the first placement only. */
    uint8_t center_opening;
    /* Pixels kept visible around the focused row when it moves. */
    float focus_margin;
    /* Reveal the focused row in whole rows: every reveal leaves the offset
     * on a row boundary, so the row at the viewport's top edge is never cut
     * (a sheet's list under its title band). A row already on screen stays. */
    uint8_t row_reveal;
    /* Moving past either end wraps to the other. */
    uint8_t wraps;
    /* Focal_listPaging shows whole pages of rows, as a camera's button-driven menus do: the
     * view stands still while focus moves within a page and glides
     * to the next page; the neighboring pages are built ahead. A page never ends on rows that cannot take
     * focus, so a
     * heading opens the page of its rows. Replaces focus_margin and the
     * reveal requests. Absent: the list scrolls. */
    const struct Focal_ListPaging *paging;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    /* Keep only visible and active-motion rows; skip speculative offscreen prefetch. */
    uint8_t no_prefetch;
    /* Ignore arrow and dial steps while focus is out of range (e.g.
     * FOCAL_LAZY_NO_FOCUS) instead of casting `from` to -1 and jumping to an
     * end row. */
    uint8_t no_step_from_none;
#endif
    /* The first key after a finger scrolled the focused row off screen moves
     * focus to the nearest row wholly on screen. Absent: focus steps from its
     * old row and the list scrolls back to it, as UIKit's does. */
    uint8_t keys_resume_on_screen;
    /* A tap on a row that does not have focus only focuses it. */
    uint8_t tap_focuses_first;
    /* The opening row is placed without motion. A changed serial asks the
     * existing list to move focus after its next layout. */
    struct Focal_FocusRequest focus;
    /* Optional row starts, including the end of the list at count.
     * Callers with different row heights supply monotonically increasing
     * starts so window lookup and focus reveal share the same geometry. */
    float (*row_offset)(const void *context, uint32_t index);
    /* The first row to reveal along with the focused row, if it precedes it. */
    uint32_t (*reveal_first)(const void *context, uint32_t index);
    /* A paged list's pages where the caller says they are: nonzero when a
     * page starts at row `index` (asked for index > 0), as a body counts its
     * screens. Absent: pages hold the whole rows that fit the viewport. */
    int (*page_break)(const void *context, uint32_t index);
    /* Update the retained highlight layers of a row that paints its own
     * focus. Called after placement, including when the row is recycled. */
    void (*row_focus)(const void *context, uint32_t cell, enum Focal_LazyRowFocus focus);
};

/* Whole pages (props.paging). Only a caller that names it links it. */
extern const struct Focal_ListPaging Focal_listPaging;

/* No row has focus: no row can take it. */
#define FOCAL_LAZY_NO_FOCUS UINT32_MAX

/* What the focus decoration receives as props. */
struct Focal_LazyDecoration {
    const struct Focal_LazyListProps *list;
    uint8_t focused; /* the list has the toolkit's focus */
};

/* The list's FOCAL_STATE record. */
struct Focal_LazyList {
    struct Focal_LazyListProps props;
    struct Focal_ScrollView *view; /* the enclosing scroll view, or 0 */
    uint32_t id;
    uint32_t focused, highlighted;
    uint32_t first_cell, cell_count; /* the rows that have cells, in order */
    float row_length, placed_breadth, placed_length;
    struct Focal_LazyRows rows; /* what the last placement found */
    uint8_t rekey; /* key checks: 0 complete, 1 visible first, 2 remaining cells */
    /* Declared again unchanged: the next placement checks the kept keys
     * while Focal_LazyList_checkKeys is set. */
    uint8_t revalidate;
    uint32_t focus_serial;
    uint8_t reveal_initial; /* show the initial focus at the first placement */
    uint16_t pressed; /* 1 + the row a finger presses, or 0 */
    float paged_viewport; /* the viewport a paged list's length was declared for */
    float turned_viewport; /* the viewport its page was last shown at the top of */
    /* The last page a paged list found: rows page_first..page_end - 1 for
     * page_viewport, until the list is declared again (page_end 0: none). */
    uint32_t page_first, page_end;
    float page_viewport;
    float paged_length; /* a paged list's length, through its last page */
#ifndef __arm__
    /* The first page's length, when paged_length came from page breaks
     * without a viewport (list_paging.c); 0 otherwise. */
    float paged_first;
#endif
    /* The page shown, and the one shown before it: rows first..end - 1. */
    uint32_t shown_first, shown_end, left_first, left_end;
    uint8_t decorated; /* the focus decoration has a layer */
    uint8_t turned; /* the page shown is new since the last placement */
    uint8_t fading; /* cells fade with a page's glide */
    /* The theme context current where the list was declared: its cells and
     * decoration lay out with it when placed, outside the declaring pass. */
    const void *environment;
    struct Focal_LazyList *next; /* in the toolkit's list of lazy lists */
};

/* A check of `revision`: while Focal_LazyList_checkKeys is set, a list
 * declared again unchanged asks each kept visible row's key anyway and counts
 * those that differ from the key its cell was laid out with. */
extern volatile unsigned int Focal_LazyList_checkKeys, Focal_LazyList_staleKeys;

/* Declare a lazy list, inside a scroll view for scrolling. `props` is copied.
 * The list takes focus when nothing has it. Returns 0 when state allocation is
 * available; the element is still configured. */
struct Focal_LazyList *Focal_LazyList(Clay_ElementId id,
                                          const struct Focal_LazyListProps *props);

/* Focus and reveal row index, or clear focus for an out-of-range index.
 * Returns 0 when the list has no record yet. */
int Focal_LazyList_focus(uint32_t id, uint32_t index, uint32_t now_ms);
/* The focused row of the list declared as element `id`,
 * FOCAL_LAZY_NO_FOCUS when no row has focus, or `absent` when the list has
 * no record yet. */
uint32_t Focal_LazyList_focused(uint32_t id, uint32_t absent);
/* 1 while the list declared as element `id` has not yet taken the focus
 * request with `serial`, or has no record yet: a list takes a request at
 * its next layout. */
int Focal_LazyList_focusPending(uint32_t id, uint32_t serial);

/* Read the visible and resting ranges by element id. Returns 0 before the
 * list exists; `rows` is zeroed in that case. */
int Focal_LazyList_rows(uint32_t id,
                          struct Focal_LazyRows *rows);
/* Trim a retained list without keeping its state record in the app. */
void Focal_LazyList_trim(uint32_t id);

/* The element id of row `index`'s cell layer, and of the focus decoration. */
static inline uint32_t Focal_LazyList_cellID(uint32_t rows, uint32_t index)
{
    return Focal_childID(rows, index + 1u);
}
static inline uint32_t Focal_LazyList_highlightID(uint32_t cell)
{
    return Focal_childID(cell, 1u);
}
static inline uint32_t Focal_LazyList_decorationID(uint32_t rows)
{
    return Focal_childID(rows, 0);
}

#endif
