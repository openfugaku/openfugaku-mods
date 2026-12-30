/* The menu's navigation stack: nodes of the menu tree, the top one shown. */
#include "MenuStack.h"
#include "playback_operation.h"
#include "raw_conversion.h"
#include "network_operation.h"
#include "focus_area.h"
#include "xt20_lut_ui.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "my_menu_views.h"
#endif
#include "fm_menu_back.h"
#include "fm_menu_shown.h"

#include "fm_action.h"
#include "focal_components.h"
#include "focal_navigation.h"
#include "focal_presentation.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "film_editor_presentation.h"
#include "input_profile.h"
#include "menu_observation.h"
#include "menu_recipe_editor.h"
#include "menu_tabs.h"
#include <stddef.h>

#define DEPTH 8
#define WITHIN 5
#define REQUESTS 4

static int raw_page(FM_MenuId id)
{
    return Focalized_rawMenuRow && id == Focalized_rawMenuRow();
}

/* The editor mods are optional: an image without them resolves their views
 * to 0. A host check cannot leave a weak import undefined, so it compiles
 * with FOCALIZED_UI_EDITOR_MODS_ABSENT and the same 0s. */
#ifdef FOCALIZED_UI_EDITOR_MODS_ABSENT
#define Focalized_filmEditorMenu ((FM_MenuViewFunction *)0)
#define Focalized_menuRecipeEditor ((FM_MenuViewFunction *)0)
#define Focalized_filmEditorPresentation \
    ((void (*)(const struct Focalized_FilmEditorPresentation *))0)
#else
extern FM_MenuViewFunction FilmEditorMenu __attribute__((weak));
#define Focalized_filmEditorMenu FilmEditorMenu
#define Focalized_menuRecipeEditor MenuRecipeEditor
#define Focalized_filmEditorPresentation Focalized_FilmEditorPresentation
#endif
extern void Focalized_editorDeclaredView(struct FM_MenuNode *) __attribute__((weak));
/* Bodies without frame screens (X-T20) do not link MenuFrames. */
extern FM_MenuViewFunction MenuFrames __attribute__((weak));

/* The editor mods are optional: their view is 0 when the mod is absent, and
 * 0 is also a page's "no view", so only a defined hook names one. */
static int Focalized_MenuStack_isView(FM_MenuViewFunction *view,
                                      FM_MenuViewFunction *hook)
{
    return hook && view == hook;
}

static int Focalized_MenuStack_isPlaybackView(FM_MenuViewFunction *view)
{
    return Focalized_MenuStack_isView(view, MenuCrop) ||
        Focalized_MenuStack_isView(view, MenuRotate) ||
        Focalized_MenuStack_isView(view, MenuResize) ||
        Focalized_MenuStack_isView(view, MenuSlideShow) ||
        Focalized_MenuStack_isView(view, MenuPrintOrder) ||
        Focalized_MenuStack_isView(view, MenuDateSearch) ||
        Focalized_MenuStack_isView(view, MenuImageSearchFilter) ||
        Focalized_MenuStack_isView(view, MenuPhotobook);
}

/* One node on the stack, and what its page reported. */
struct menu_level {
    FM_MenuId node;             /* as it was opened: a link stays the link */
    FM_MenuId opened;           /* the node it shows: a link's target, else node */
    FM_MenuId focused;          /* the page's focused row */
    FM_MenuId within[WITHIN];   /* the nodes of the page focus is inside, entered */
    uint32_t cell;              /* the element the focused row is drawn in */
    uint32_t anchor;            /* the element it was opened from */
    uint32_t option;            /* this picker's focused option */
    unsigned char within_count, index, saved_book_preview;
    unsigned char levels;       /* native levels the page opened */
};

enum menu_request_kind { MENU_REQUEST_BACK = 1, MENU_REQUEST_BACK_TO, MENU_REQUEST_CLOSE, MENU_REQUEST_OPEN };
struct menu_request {
    unsigned char kind;
    struct FM_MenuRef row;      /* MENU_REQUEST_OPEN: the row the page on top opens */
};

/* An overlay that is moving out. It is no longer on the stack: the page it
 * covered is on top and takes every key while the overlay's exit motion runs
 * from `leaving`. A row of that page tapped meanwhile opens once it has gone. */
enum menu_exit_kind { MENU_EXIT_NONE, MENU_EXIT_PLAIN, MENU_EXIT_THEN_OPEN };
struct menu_exit {
    unsigned char kind;
    struct menu_level leaving;
    struct FM_MenuRef row;      /* MENU_EXIT_THEN_OPEN */
    uint32_t anchor;
};

/* A question asked by a page of operations, from the element the page opened
 * in. Dismissing the question returns to the page, which opens on the
 * operation that asked until it leaves or opens another node. */
enum menu_question_phase { MENU_QUESTION_NONE, MENU_QUESTION_ASKED, MENU_QUESTION_RETURNED };
struct menu_question {
    unsigned char phase;
    FM_MenuId page, operation;
    uint32_t anchor;
};

enum menu_exit_event {
    MENU_EXIT_START,        /* the overlay `level`, presented by `view`, starts to leave */
    MENU_EXIT_ROW,          /* `row` of the page beneath opens from `anchor` once it has gone */
    MENU_EXIT_BACK,         /* BACK drops the row waiting for it */
    MENU_EXIT_PAGE_LEFT,    /* the page beneath left: the motion ends with it */
    MENU_EXIT_GONE,         /* the motion ended */
    MENU_EXIT_REPLACED,     /* the overlay on top gave way to `row`; `page` when it asked a question */
    MENU_EXIT_RESET,        /* the stack opened afresh */
};
struct menu_exit_change {
    unsigned char event;
    const struct menu_level *level;
    FM_MenuViewFunction *view;
    struct FM_MenuRef row;
    uint32_t anchor;
    FM_MenuId page;
};

struct menu_stack {
    struct MenuStackProps props;
    struct menu_level levels[DEPTH];
    int depth;
    FM_MenuId first;               /* the root's page to show first */
    unsigned char rail;            /* focus is on the root's rail */
    FM_MenuId rail_row;            /* the row focused before the rail */
    /* Changed only by Focalized_MenuStack_exitChange. */
    struct menu_exit exit;
    struct menu_question question;
    /* What something outside the stack's input asked for, in the order it
     * asked: handled by the stack's work, before the next layout. */
    struct menu_request requests[REQUESTS];
    unsigned char request_count;
    /* The slot the node on top was opened from, when it was a slot. Its box
     * on the screen anchors the window a value's view draws. */
    unsigned char slot_opening, slot_known;
    unsigned char through;      /* the next page to leave takes its options along */
    struct FM_MenuRect slot;
    uint32_t navigation;           /* the element of its navigation, once laid out */
};

/* A level is an element of its stack's array and knows its index. */
static struct menu_stack *Focalized_MenuStack_of(const struct menu_level *level)
{
    return (struct menu_stack *)((unsigned char *)level -
        offsetof(struct menu_stack, levels) - level->index * sizeof(struct menu_level));
}

/* The overlay moving out, or 0. */
static const struct menu_level *Focalized_MenuStack_exiting(const struct menu_stack *stack)
{
    return stack->exit.kind != MENU_EXIT_NONE ? &stack->exit.leaving : 0;
}

/* The operation a page of operations being presented opens on. */
static FM_MenuId Focalized_MenuStack_overlayFocus(const struct menu_stack *stack)
{
    return stack->question.phase == MENU_QUESTION_RETURNED ?
        stack->question.operation : FM_MENU_NONE;
}

static void Focalized_MenuStack_exitChange(struct menu_stack *stack,
                                           const struct menu_exit_change *change)
{
    struct menu_exit *exit = &stack->exit;
    struct menu_question *question = &stack->question;
    switch (change->event) {
    case MENU_EXIT_START:
        *exit = (struct menu_exit){.kind = MENU_EXIT_PLAIN, .leaving = *change->level};
        if ((change->view == MenuActions || change->view == MenuChecklist) &&
            question->phase == MENU_QUESTION_RETURNED)
            *question = (struct menu_question){0};
        break;
    case MENU_EXIT_ROW:
        exit->kind = change->row.id != FM_MENU_NONE ? MENU_EXIT_THEN_OPEN : MENU_EXIT_PLAIN;
        exit->row = change->row;
        exit->anchor = change->anchor;
        break;
    case MENU_EXIT_BACK:
        if (exit->kind == MENU_EXIT_THEN_OPEN) exit->kind = MENU_EXIT_PLAIN;
        break;
    case MENU_EXIT_PAGE_LEFT:
        if (exit->kind == MENU_EXIT_NONE) break;
        /* fall through */
    case MENU_EXIT_RESET:
        *exit = (struct menu_exit){0};
        *question = (struct menu_question){0};
        break;
    case MENU_EXIT_GONE:
        /* A row waiting for the overlay wins over returning to the page of
         * operations that asked. */
        if (exit->kind == MENU_EXIT_NONE) break;
        if (question->phase == MENU_QUESTION_ASKED) {
            if (exit->kind != MENU_EXIT_THEN_OPEN && stack->depth)
                question->phase = MENU_QUESTION_RETURNED;
            else
                *question = (struct menu_question){0};
        }
        *exit = (struct menu_exit){0};
        break;
    case MENU_EXIT_REPLACED:
        *exit = (struct menu_exit){0};
        *question = change->page != FM_MENU_NONE ?
            (struct menu_question){MENU_QUESTION_ASKED, change->page, change->row.id, change->anchor} :
            (struct menu_question){0};
        break;
    }
}

/* The stack being shown, for a request from outside the menu. */
static struct menu_stack *Focalized_shownStack;
/* The overlay being declared, for the view the stack presents. */
static const struct MenuOverlay *Focalized_menuOverlay;

const struct MenuOverlay *Focalized_MenuStack_overlay(void)
{
    return Focalized_menuOverlay;
}

void Focalized_MenuStack_editPhotobook(void)
{
    struct menu_stack *stack = Focalized_shownStack;
    if (!stack || stack->depth <= 1) return;
    stack->levels[stack->depth - 1].saved_book_preview = 0;
    FM_FocalHost_changed();
    FM_FocalHost_schedule();
}

FM_MenuId Focalized_MenuStack_photobookFilterOwner(FM_MenuId filter)
{
    const struct menu_stack *stack = Focalized_shownStack;
    if (!stack || stack->depth < 3) return FM_MENU_NONE;
    const struct menu_level *top = &stack->levels[stack->depth - 1];
    struct FM_MenuNode node;
    if (!Focalized_resolveNode(top->node, &node) || node.id != filter ||
        !Focalized_photobookSearchContext((top - 1)->node)) return FM_MENU_NONE;
    return (top - 2)->node;
}

int Focalized_MenuStack_depth(void)
{
    return Focalized_shownStack ? Focalized_shownStack->depth : 0;
}

int Focalized_MenuStack_place(FM_MenuId *path, int capacity, FM_MenuId *focused)
{
    const struct menu_stack *stack = Focalized_shownStack;
    int level;
    if (!stack || !stack->depth || stack->depth > capacity) return 0;
    path[0] = stack->levels[0].within_count ? stack->levels[0].within[0] : stack->first;
    for (level = 1; level < stack->depth; ++level) path[level] = stack->levels[level].node;
    *focused = stack->levels[stack->depth - 1].focused;
    return path[0] == FM_MENU_NONE ? 0 : stack->depth;
}

/* Whether the stack has asked to leave its top node or close. */
static int Focalized_MenuStack_leaving(const struct menu_stack *stack)
{
    unsigned int index;
    for (index = 0; index < stack->request_count; ++index)
        if (stack->requests[index].kind != MENU_REQUEST_OPEN) return 1;
    return 0;
}

FM_MenuId Focalized_MenuStack_detail(void)
{
    const struct menu_stack *stack = Focalized_shownStack;
    return stack && stack->depth > 1 && !Focalized_MenuStack_leaving(stack) ?
        stack->levels[stack->depth - 1].node : FM_MENU_NONE;
}

uint32_t Focalized_MenuStack_focusedCell(void)
{
    const struct menu_stack *stack = Focalized_shownStack;
    int level;
    /* An overlay on top has no rows of its own: the page beneath has. */
    for (level = stack ? stack->depth - 1 : -1; level >= 0; --level)
        if (stack->levels[level].cell) return stack->levels[level].cell;
    return 0;
}

uint32_t Focalized_MenuStack_navigation(void)
{
    return Focalized_shownStack ? Focalized_shownStack->navigation : 0;
}

enum { FOCALIZED_CHANGE_MENU = FM_FOCAL_CHANGE_APP };

void Focalized_MenuStack_changed(void)
{
    FM_FocalHost_signal(FOCALIZED_CHANGE_MENU);
    FM_FocalHost_changed();
    FM_FocalHost_schedule();
}

static void Focalized_MenuStack_back(void *context);
static void Focalized_MenuStack_open(void *context, struct FM_MenuRef row, uint32_t anchor);
static void Focalized_MenuStack_backTo(struct menu_stack *stack, FM_MenuId node);

/* Requests come from views while they lay out and from the session's input,
 * so they wait in order for the stack's work. A close ends the menu: what
 * was asked after it has nothing left to act on. */
static void Focalized_MenuStack_request(struct menu_request request)
{
    struct menu_stack *stack = Focalized_shownStack;
    if (!stack || stack->request_count >= REQUESTS) return;
    stack->requests[stack->request_count++] = request;
    Focalized_MenuStack_changed();
}

static void Focalized_MenuStack_close(struct menu_stack *stack)
{
    stack->request_count = 0;
    if (!stack->props.closed) return;
    /* The menu is gone before the next frame draws it: nothing it showed is
     * published any more. */
    Focalized_MenuObservation_clear();
    stack->props.closed(stack->props.context);
}

/* The stack may be inside a memoized warm menu. Invalidate its layout
 * before its rows read the changed tree or take another navigation request. */
static int Focalized_MenuStack_relayout(void *state)
{
    struct menu_stack *stack = state;
    unsigned int index;
    Focal_relayout(state);
    if (stack->props.suspended) return 1;
    for (index = 0; index < stack->request_count; ++index) {
        const struct menu_request request = stack->requests[index];
        if (request.kind == MENU_REQUEST_CLOSE ||
            (request.kind == MENU_REQUEST_BACK && stack->depth == 1)) {
            /* A view's FM_Menu_back and a stock key passed back to the menu
             * leave what BACK leaves: the first node closes the menu. */
            Focalized_MenuStack_close(stack);
            return 1;
        }
        if (request.kind == MENU_REQUEST_BACK) Focalized_MenuStack_back(stack);
        else if (request.kind == MENU_REQUEST_BACK_TO) Focalized_MenuStack_backTo(stack, request.row.id);
        else if (stack->depth) {
            /* The row opens from the page on top, where it has focus. */
            struct menu_level *top = &stack->levels[stack->depth - 1];
            Focalized_MenuStack_open(top, request.row, top->cell);
        }
    }
    stack->request_count = 0;
    return 1;
}

void Focalized_MenuStack_openingSlot(const struct FM_MenuRect *slot)
{
    if (!Focalized_shownStack || !slot) return;
    Focalized_shownStack->slot = *slot;
    Focalized_shownStack->slot_opening = 1;
}

void Focalized_MenuStack_backThrough(void)
{
    if (Focalized_shownStack) Focalized_shownStack->through = 1;
}

void Focalized_MenuStack_requestBack(void)
{
    Focalized_MenuStack_request((struct menu_request){.kind = MENU_REQUEST_BACK});
}

void Focalized_MenuStack_requestBackTo(FM_MenuId node)
{
    Focalized_MenuStack_request((struct menu_request){.kind = MENU_REQUEST_BACK_TO,
        .row = {.id = node}});
}

void Focalized_MenuStack_requestClose(void)
{
    Focalized_MenuStack_request((struct menu_request){.kind = MENU_REQUEST_CLOSE});
}

void Focalized_MenuStack_requestOpen(FM_MenuId row)
{
    Focalized_MenuStack_request((struct menu_request){
        .kind = MENU_REQUEST_OPEN, .row = {row, FM_Menu_revision()}});
}

void Focalized_MenuStack_refreshAppliedOpen(FM_MenuRevision before)
{
    struct menu_stack *stack = Focalized_shownStack;
    unsigned int index;
    const FM_MenuRevision after = FM_Menu_revision();
    if (!stack || after == before) return;
    for (index = 0; index < stack->request_count; ++index)
        if (stack->requests[index].kind == MENU_REQUEST_OPEN &&
            stack->requests[index].row.revision == before)
            stack->requests[index].row.revision = after;
}

int Focalized_resolveNode(FM_MenuId id, struct FM_MenuNode *out)
{
    if (FM_Menu_readRowNow(id, out) != FM_MenuRead_OK)
        return 0;
    if (Focalized_editorDeclaredView) Focalized_editorDeclaredView(out);
    return 1;
}

/* Focus moves into a node's subtree: through a link, into the link and
 * then its target, outermost first. */
static void Focalized_MenuStack_enter(FM_MenuId id)
{
    struct FM_MenuNode node;
    int hops;
    for (hops = 0; hops < FM_MENU_LINK_PATH; ++hops) {
        FM_Menu_enter(id);
        if (FM_Menu_getNode(id, &node) != FM_Result_DONE || node.kind != FM_MenuKind_LINK)
            return;
        id = node.target;
    }
}

static void Focalized_MenuStack_leave(FM_MenuId id)
{
    struct FM_MenuNode node;
    FM_MenuId chain[FM_MENU_LINK_PATH];
    int hops = 0;
    while (hops < FM_MENU_LINK_PATH) {
        chain[hops++] = id;
        if (FM_Menu_getNode(id, &node) != FM_Result_DONE || node.kind != FM_MenuKind_LINK)
            break;
        id = node.target;
    }
    while (hops) FM_Menu_leave(chain[--hops]);
}

/* Leave the top node and what its page had entered, innermost first. */
static void Focalized_MenuStack_pop(struct menu_stack *stack)
{
    struct menu_level *level = &stack->levels[--stack->depth];
    if (Focalized_shownStack == stack && raw_page(level->node)) Focalized_rawMenuAbandon();
    while (level->within_count) FM_Menu_leave(level->within[--level->within_count]);
    Focalized_MenuStack_leave(level->node);
}

/* Tell whoever follows the menu's selection which row of the page on top
 * has focus. Each follower keeps only the latest, so telling it the same
 * row again changes nothing. */
static void Focalized_MenuStack_select(struct menu_stack *stack, FM_MenuId row,
                                       uint32_t option, int rail)
{
    if (stack->props.selected)
        stack->props.selected(stack->props.context, row, option, rail);
}

/* The rail selects the row it left, or its page when no row was focused:
 * stock's cursor returns to the rail above that row. */
static void Focalized_MenuStack_selectRail(struct menu_stack *stack)
{
    const struct menu_level *level = &stack->levels[0];
    const FM_MenuId page = level->within_count ? level->within[0] : stack->first;
    Focalized_MenuStack_select(stack,
        stack->rail_row != FM_MENU_NONE ? stack->rail_row : page,
        FM_ACTION_NONE, 1);
}

/* A page came back on top: its focused row is the selection again. */
static void Focalized_MenuStack_reselect(struct menu_stack *stack)
{
    if (!stack->depth) return;
    stack->rail = 0;
    const struct menu_level *top = &stack->levels[stack->depth - 1];
    Focalized_MenuStack_select(stack, top->option != FM_ACTION_NONE && stack->depth > 1 ?
        stack->levels[stack->depth - 2].focused : top->focused, top->option, 0);
}

static void Focalized_MenuStack_backTo(struct menu_stack *stack, FM_MenuId node)
{
    unsigned int depth = stack->depth;
    while (depth && stack->levels[depth - 1].node != node) --depth;
    if (!depth || depth == stack->depth) return;
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){.event = MENU_EXIT_BACK});
    while (stack->depth > depth) {
        const struct menu_level leaving = stack->levels[stack->depth - 1];
        Focalized_MenuStack_pop(stack);
        if (stack->props.pop_page)
            stack->props.pop_page(stack->props.context, leaving.node, leaving.opened, leaving.levels);
    }
    Focalized_MenuStack_reselect(stack);
    Focal_relayout(stack);
}

struct menu_opening {
    struct menu_stack *stack;
    uint32_t anchor;
    unsigned char slot;
};

static void Focalized_MenuStack_present(const struct FM_MenuSelection *selected, void *context)
{
    const struct menu_opening *opening = context;
    struct menu_stack *stack = opening->stack;
    struct FM_MenuNode node = selected->node;
    /* A row the active LUT locks asks its notice instead of opening. */
    if (Focalized_xt20LutRowLocked && Focalized_xt20LutRowLocked(node.label.utf8)) {
        Focalized_xt20LutNoticeRequest();
        return;
    }
    if (Focalized_editorDeclaredView) Focalized_editorDeclaredView(&node);
    const struct menu_level *from = &stack->levels[stack->depth - 1];
    const int preview = Focalized_photobookPreviewBegin ?
        Focalized_photobookPreviewBegin(selected->ref.id) : 0;
    if (preview < 0) return;
    FM_MenuViewFunction *view = FM_MenuView_function(node.detail_view);
    if (!preview) {
        if (Focalized_MenuStack_isView(view, MenuCrop) &&
            !Focalized_playbackOperationBegin(FOCALIZED_OPERATION_CROP, node.id)) return;
        if (Focalized_MenuStack_isView(view, MenuRotate) &&
            !Focalized_playbackOperationBegin(FOCALIZED_OPERATION_ROTATE, node.id)) return;
        if (Focalized_MenuStack_isView(view, MenuResize) &&
            !Focalized_playbackOperationBegin(FOCALIZED_OPERATION_RESIZE, node.id)) return;
        if (Focalized_MenuStack_isView(view, MenuSlideShow) &&
            !Focalized_playbackOperationBegin(FOCALIZED_OPERATION_SLIDE_SHOW, node.id)) return;
        if (Focalized_MenuStack_isView(view, MenuPrintOrder) &&
            !Focalized_playbackOperationBegin(FOCALIZED_OPERATION_PRINT_ORDER, node.id)) return;
        if (Focalized_MenuStack_isView(view, MenuDateSearch) &&
            !Focalized_dateSearchBegin(from->node,
                from->index ? stack->levels[from->index - 1].node : FM_MENU_NONE)) return;
        if (Focalized_MenuStack_isView(view, MenuPhotobook) &&
            !Focalized_photobookBegin(from->node)) return;
    }
    if (!preview && view == StockScreen) {
        /* Stock's own screen takes over the display without pushing a page. */
        StockScreen(&(struct FM_MenuView){node.id, &node, true});
        return;
    }

    FM_MenuId focused = FM_MENU_NONE;
    int opened = 0;
    if (node.kind == FM_MenuKind_PAGE && stack->props.push_page) {
        opened = stack->props.push_page(stack->props.context, selected->path[0], node.id, &focused);
        if (opened < 0) return;
    }
    if (raw_page(selected->ref.id) && !Focalized_rawMenuBegin()) {
        if (opened && stack->props.pop_page)
            stack->props.pop_page(stack->props.context, selected->path[0], node.id, opened);
        return;
    }
    for (unsigned int index = 0; index < selected->path_count; ++index)
        FM_Menu_enter(selected->path[index]);
    stack->levels[stack->depth] = (struct menu_level){
        .node = selected->path[0], .opened = node.id, .focused = focused, .anchor = opening->anchor,
        .option = FM_ACTION_NONE, .index = (unsigned char)stack->depth, .levels = (unsigned char)opened,
        .saved_book_preview = (unsigned char)preview,
    };
    ++stack->depth;
    stack->slot_known = opening->slot;
    Focal_relayout(stack);
}

static void Focalized_MenuStack_open(void *context, struct FM_MenuRef row, uint32_t anchor)
{
    struct menu_level *from = context;
    struct menu_stack *stack = Focalized_MenuStack_of(from);
    struct menu_opening opening = {stack, anchor, stack->slot_opening};
    stack->slot_opening = 0;
    /* Only the top page opens rows. A row waiting for an overlay carries
     * its original revision through to dispatch. */
    if (stack->depth >= DEPTH || from->index != stack->depth - 1) return;
    if (Focalized_MenuStack_exiting(stack)) {
        Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){
            .event = MENU_EXIT_ROW, .row = row, .anchor = anchor});
        return;
    }
    FM_Menu_dispatch(row, Focalized_MenuStack_present, &opening);
}

/* Other presenters still provide an ID from the current tree. */
static void Focalized_MenuStack_openCurrent(void *context, FM_MenuId row, uint32_t anchor)
{
    Focalized_MenuStack_open(context, (struct FM_MenuRef){row, FM_Menu_revision()}, anchor);
}

static int Focalized_MenuStack_topIsPicker(const struct menu_stack *stack);

/* A page reports its focus: leave the nodes focus moved out of, innermost
 * first, and enter the ones it moved into, outermost first. */
static void Focalized_MenuStack_focus(void *context, FM_MenuId row, const FM_MenuId *within,
                                      int count, uint32_t cell)
{
    struct menu_level *level = context;
    struct menu_stack *stack = Focalized_MenuStack_of(level);
    int same = 0;
    const FM_MenuId before = level->within_count ? level->within[0] : FM_MENU_NONE;
    level->focused = row;
    level->cell = cell;
    if (count > WITHIN) count = WITHIN;
    while (same < level->within_count && same < count && level->within[same] == within[same])
        ++same;
    while (level->within_count > same) FM_Menu_leave(level->within[--level->within_count]);
    while (level->within_count < count) {
        FM_Menu_enter(within[level->within_count]);
        level->within[level->within_count] = within[level->within_count];
        ++level->within_count;
    }
    if (level->index == stack->depth - 1) {
        /* On the rail, the chosen page is the selection, not a row of it. */
        if (stack->rail && level->index == 0) {
            /* Another tab's rows are not the row the rail returns to. */
            if (level->within_count && before != level->within[0])
                stack->rail_row = FM_MENU_NONE;
            Focalized_MenuStack_selectRail(stack);
        }
        else Focalized_MenuStack_select(stack, row, FM_ACTION_NONE, 0);
    } else if (level->index + 1 == stack->depth - 1 &&
               Focalized_MenuStack_topIsPicker(stack)) {
        /* The picker on top keeps its option as the selection. */
        Focalized_MenuStack_select(stack, row, stack->levels[stack->depth - 1].option, 0);
    }
}

/* The root's page reports that focus entered or left its rail. */
static void Focalized_MenuStack_railFocused(void *context, int focused)
{
    struct menu_level *level = context;
    struct menu_stack *stack = Focalized_MenuStack_of(level);
    stack->rail = (unsigned char)(focused != 0);
    if (stack->rail) {
        if (level->focused != FM_MENU_NONE) stack->rail_row = level->focused;
        Focalized_MenuStack_selectRail(stack);
    } else {
        stack->rail_row = FM_MENU_NONE;
        /* A rail exit can focus the already remembered row. Publish the
         * change even when MenuRows has no new row to report. */
        Focalized_MenuStack_select(stack, level->focused, FM_ACTION_NONE, 0);
    }
}

/* The picker on top reports the option it moved to. */
static void Focalized_MenuStack_pickerFocused(void *context, uint32_t key)
{
    struct menu_stack *stack = context;
    stack->levels[stack->depth - 1].option = key;
    if (stack->depth > 1)
        Focalized_MenuStack_select(stack, stack->levels[stack->depth - 2].focused, key, 0);
}

/* A picker remains on the stack while its option's page is open. */
static void Focalized_MenuStack_pickerOpen(void *context, FM_MenuId page)
{
    struct menu_stack *stack = context;
    if (stack->depth)
        Focalized_MenuStack_openCurrent(&stack->levels[stack->depth - 1], page, 0);
}

static int Focalized_MenuStack_isRange(const struct FM_MenuNode *node)
{
    struct FM_Action action;
    return FM_Action_get(node->action, &action) == FM_Result_DONE &&
        action.kind == FM_ActionKind_RANGE;
}

/* How a level of the stack is shown, found from one read of its node. */
struct menu_shown {
    FM_MenuViewFunction *view;   /* the view that draws its page, or 0 */
    FM_MenuViewFunction *over;   /* the view presented over the page beneath, or 0 */
    unsigned char value, range;  /* a value shown the standard way; its action is a range */
    unsigned char window;        /* a value whose view is a window over its row */
    unsigned char film_editor;   /* the film editor over the recipe editor */
    unsigned char picture;       /* drawn over the live image or the played photo */
};

static int Focalized_MenuStack_overRecipe(const struct menu_stack *stack,
                                          const struct menu_level *level,
                                          FM_MenuViewFunction *detail)
{
    struct FM_MenuNode underneath = {0};
    return level->index && Focalized_MenuStack_isView(detail, Focalized_filmEditorMenu) &&
        Focalized_resolveNode(stack->levels[level->index - 1u].node, &underneath) &&
        Focalized_MenuStack_isView(FM_MenuView_function(underneath.detail_view), Focalized_menuRecipeEditor);
}

/* The detail views the menu presents over the page beneath: a row's
 * question, a page of operations or check boxes. */
static int Focalized_MenuStack_isOverlayView(FM_MenuViewFunction *view)
{
#ifdef FM_VIEW_MyMenuIcon
    if (view == MyMenuIcon) return 1;
#endif
    return view == MenuConfirmation || view == MenuActions ||
        view == MenuChecklist || view == MenuFnAssignment;
}

/* Read the level's node, and how it is shown. */
static struct menu_shown Focalized_MenuStack_read(const struct menu_stack *stack,
                                                  const struct menu_level *level,
                                                  struct FM_MenuNode *node)
{
    struct menu_shown shown = {0};
    *node = (struct FM_MenuNode){0};
    if (!Focalized_resolveNode(level->node, node)) return shown;
    FM_MenuViewFunction *const detail = FM_MenuView_function(node->detail_view);
    shown.value = node->kind == FM_MenuKind_VALUE && !detail;
    shown.range = shown.value && Focalized_MenuStack_isRange(node);
    /* An ordinary choice opened as the root has no presenting row. Its wheel
     * is the page. Only choices pushed from a page are overlays. */
    shown.view = shown.value && !shown.range && !level->index ? MenuLivePicker : detail;
    shown.window = Focalized_MenuStack_valueHasWindow(node) != 0;
    shown.film_editor = Focalized_MenuStack_overRecipe(stack, level, detail) != 0;
    shown.picture = level->saved_book_preview ||
        (node->kind == FM_MenuKind_VALUE && shown.view == MenuLivePicker) ||
        Focalized_MenuStack_isView(shown.view, MenuFrames) ||
        Focalized_MenuStack_isPlaybackView(shown.view) ||
        Focalized_MenuStack_isView(shown.view, Focalized_menuRecipeEditor) ||
        Focalized_MenuStack_isView(shown.view, Focalized_filmEditorMenu);
    if (level->index && (shown.film_editor || Focalized_MenuStack_isOverlayView(detail)))
        shown.over = detail;
    return shown;
}

/* A value that shows its action's options over the page beneath. A range is
 * a page of its own: a slider. */
static int Focalized_MenuStack_isPicker(const struct menu_level *level,
                                        const struct menu_shown *shown)
{
    return level->index && shown->value && !shown->range;
}

/* The level is presented over the page beneath. */
static int Focalized_MenuStack_isOverlay(const struct menu_level *level,
                                         const struct menu_shown *shown)
{
    return Focalized_MenuStack_isPicker(level, shown) ||
        (level->index && shown->window) || shown->over;
}

/* How the level on top is shown; the stack has one. */
static struct menu_shown Focalized_MenuStack_readTop(const struct menu_stack *stack)
{
    struct FM_MenuNode node;
    return Focalized_MenuStack_read(stack, &stack->levels[stack->depth - 1], &node);
}

static int Focalized_MenuStack_topIsPicker(const struct menu_stack *stack)
{
    if (stack->depth <= 1) return 0;
    const struct menu_shown top = Focalized_MenuStack_readTop(stack);
    return Focalized_MenuStack_isPicker(&stack->levels[stack->depth - 1], &top);
}

static int Focalized_MenuStack_filmEditorOverRecipe(
    const struct menu_stack *stack, const struct menu_level *level)
{
    struct FM_MenuNode node;
    return Focalized_MenuStack_read(stack, level, &node).film_editor;
}

int Focalized_MenuStack_filmEditorActive(void)
{
    const struct menu_stack *stack = Focalized_shownStack;
    if (!stack) return 0;
    const struct menu_level *const leaving = Focalized_MenuStack_exiting(stack);
    if (leaving) return Focalized_MenuStack_filmEditorOverRecipe(stack, leaving);
    return stack->depth > 1u && Focalized_MenuStack_filmEditorOverRecipe(
        stack, &stack->levels[stack->depth - 1u]);
}

/* A value whose detail view is presented over the row it was opened from:
 * the window a small editor draws. The interface's own value views are its
 * picker, its live preview, its editor page and the windows it presents
 * itself. */
int Focalized_MenuStack_valueHasWindow(const struct FM_MenuNode *node)
{
    FM_MenuViewFunction *view = FM_MenuView_function(node->detail_view);
#ifdef FM_VIEW_MenuDialSetting
    /* Its number, not its function: the page's code is loaded after start. */
    if (node->detail_view == FM_VIEW_MenuDialSetting) return 0;
#endif
    return node->kind == FM_MenuKind_VALUE && view && view != MenuLivePicker &&
        view != MenuEditor && !Focalized_MenuStack_isView(view, Focalized_menuRecipeEditor) &&
        view != StockScreen && view != MenuConfirmation &&
        view != MenuActions && view != MenuChecklist && view != MenuFnAssignment;
}

/* An overlay starts to leave. It leaves the stack at once, so the page it
 * covered is on top and takes every key from now on, while the presentation
 * keeps running its exit motion from `leaving`. */
static void Focalized_MenuStack_startDismiss(struct menu_stack *stack)
{
    if (Focalized_MenuStack_exiting(stack) || stack->depth <= 1) return;
    const struct menu_shown top = Focalized_MenuStack_readTop(stack);
    if (!Focalized_MenuStack_isOverlay(&stack->levels[stack->depth - 1], &top)) return;
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){
        .event = MENU_EXIT_START, .level = &stack->levels[stack->depth - 1],
        .view = top.over});
    Focalized_MenuStack_pop(stack);
    /* A page the body opened the window for leaves with it. */
    if (stack->props.pop_page)
        stack->props.pop_page(stack->props.context, stack->exit.leaving.node,
                              stack->exit.leaving.opened, stack->exit.leaving.levels);
    Focalized_MenuStack_reselect(stack);
    Focal_relayout(stack);
}

static void Focalized_MenuStack_back(void *context)
{
    struct menu_stack *stack = context;
    if (Focalized_playbackOperationActive && Focalized_playbackOperationActive() &&
        Focalized_playbackOperationBack()) return;
    if (!stack->depth) return;
    if (raw_page(stack->levels[stack->depth - 1].node)) {
        const struct Focal_Event back = {.kind = FOCAL_BACK};
        if (Focalized_rawMenuKey(&back)) return;
    }
    /* BACK drops a row that was waiting for the overlay to leave. */
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){.event = MENU_EXIT_BACK});
    if (stack->depth == 1) {
        /* BACK at the first node closes the menu, which leaves it. */
        if (stack->props.closed) stack->props.closed(stack->props.context);
        return;
    }
    const struct menu_shown top = Focalized_MenuStack_readTop(stack);
    if (Focalized_MenuStack_isOverlay(&stack->levels[stack->depth - 1], &top)) {
        /* The options move out first; their exit motion runs on its own. */
        Focalized_MenuStack_startDismiss(stack);
    } else {
        /* The page on top leaves, and an overlay still moving out from over
         * it has nothing left to move over. */
        const struct menu_level leaving = stack->levels[stack->depth - 1];
        Focalized_MenuStack_pop(stack);
        if (stack->props.pop_page)
            stack->props.pop_page(stack->props.context, leaving.node,
                                  leaving.opened, leaving.levels);
        if (stack->through && stack->depth > 1) {
            /* The page answered the options it opened from. They were not
             * on show, so they leave without a motion. */
            const struct menu_level answered = stack->levels[stack->depth - 1];
            const struct menu_shown shown = Focalized_MenuStack_readTop(stack);
            if (Focalized_MenuStack_isOverlay(&answered, &shown)) {
                Focalized_MenuStack_pop(stack);
                if (stack->props.pop_page)
                    stack->props.pop_page(stack->props.context, answered.node,
                                          answered.opened, answered.levels);
            }
        }
        stack->through = 0;
        Focalized_MenuStack_reselect(stack);
        Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){
            .event = MENU_EXIT_PAGE_LEFT});
    }
    Focal_relayout(stack);
}

/* A page asks to be left: only the one on top can be. */
static void Focalized_MenuStack_pageBack(void *context)
{
    struct menu_level *level = context;
    struct menu_stack *stack = Focalized_MenuStack_of(level);
    if (level->index == stack->depth - 1) Focalized_MenuStack_back(stack);
}

static void Focalized_MenuStack_overlayDismiss(void *context)
{
    Focalized_MenuStack_startDismiss(context);
}

/* The overlay on top gives way to `row`, opened where the overlay was. A
 * question asked by a page of operations is remembered: dismissing it
 * presents the operations again on the operation that asked. A screen takes
 * the operations' place and returns to the page beneath, as stock does. */
static void Focalized_MenuStack_overlayOpen(void *context, FM_MenuId row)
{
    struct menu_stack *stack = context;
    struct FM_MenuNode node = {0};
    uint32_t anchor;
    if (stack->depth <= 1) return;
    const struct menu_shown top = Focalized_MenuStack_readTop(stack);
    if (!Focalized_MenuStack_isOverlay(&stack->levels[stack->depth - 1], &top)) return;
    anchor = stack->levels[stack->depth - 1].anchor;
    const int question = top.over == MenuActions &&
        Focalized_resolveNode(row, &node) &&
        FM_MenuView_function(node.detail_view) == MenuConfirmation;
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){
        .event = MENU_EXIT_REPLACED, .row = {.id = row}, .anchor = anchor,
        .page = question ? stack->levels[stack->depth - 1].node : FM_MENU_NONE});
    Focalized_MenuStack_pop(stack);
    Focalized_MenuStack_openCurrent(&stack->levels[stack->depth - 1], row, anchor);
    Focal_relayout(stack);
}

/* The overlay has moved out: its row from the page beneath, or the page of
 * operations a dismissed question returns to, opens now. */
static void Focalized_MenuStack_overlayDismissed(void *context)
{
    struct menu_stack *stack = context;
    const struct menu_exit exit = stack->exit;
    const struct menu_question question = stack->question;
    if (exit.kind == MENU_EXIT_NONE) return;
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){.event = MENU_EXIT_GONE});
    if (stack->props.close_picker && stack->depth == 1 && stack->props.closed) {
        stack->props.closed(stack->props.context);
        return;
    }
    if (exit.kind == MENU_EXIT_THEN_OPEN && stack->depth)
        Focalized_MenuStack_open(&stack->levels[stack->depth - 1], exit.row, exit.anchor);
    else if (question.phase == MENU_QUESTION_ASKED && stack->depth) {
        /* The question was dismissed: present the operations again, where
         * they were, on the operation that asked. */
        Focalized_MenuStack_openCurrent(&stack->levels[stack->depth - 1],
                                        question.page, question.anchor);
    }
    Focal_relayout(stack);
}

/* The last responder in every chain. The menu takes every key it uses,
 * because stock's own menu stays open underneath and would act on it. */
static int Focalized_MenuStack_respond(void *state, uint16_t layer, const struct Focal_Event *event)
{
    struct menu_stack *stack = state;
    (void)layer;
    if (stack->depth && raw_page(stack->levels[stack->depth - 1].node) &&
        Focalized_rawMenuKey(event)) return 1;
    switch (event->kind) {
    case FOCAL_KEY: {
        const struct menu_level *top = Focalized_MenuStack_exiting(stack);
        if (!top && stack->depth) top = &stack->levels[stack->depth - 1];
        struct FM_MenuNode node = {0};
        if (event->key == FOCALIZED_KEY_MENU_STYLE && top &&
            Focalized_resolveNode(top->node, &node) &&
            Focalized_MenuStack_isView(FM_MenuView_function(node.detail_view), Focalized_filmEditorMenu)) return 1;
        return stack->props.app_key ? stack->props.app_key(stack->props.context, event->key) : 0;
    }
    case FOCAL_BACK:
        Focalized_MenuStack_back(stack);
        break;
    case FOCAL_MOVE:
        /* LEFT that a page's lists and groups left goes back. */
        if (event->direction == FOCAL_LEFT && stack->depth > 1) Focalized_MenuStack_back(stack);
        break;
    default:
        break;
    }
    return 1;
}

/* The menu went away with nodes still entered: leave them, innermost first,
 * and close the native levels their pages opened. */
static void Focalized_MenuStack_cleanup(void *state)
{
    struct menu_stack *stack = state;
    /* A replacement stack adopts the native path when it mounts. */
    const int owns_native_path = Focalized_shownStack == stack;
    while (stack->depth) {
        const struct menu_level leaving = stack->levels[stack->depth - 1];
        Focalized_MenuStack_pop(stack);
        if (owns_native_path && stack->props.pop_page && leaving.levels)
            stack->props.pop_page(stack->props.context, leaving.node,
                                  leaving.opened, leaving.levels);
    }
    /* A stack replaced by a new one (a keyed remount) leaves the
     * publication to the stack now shown; clearing here would wipe the
     * frame the new instance just published. */
    if (Focalized_shownStack != stack) return;
    Focalized_shownStack = 0;
    FM_Menu_shown(FM_MenuPresenter_FOCAL, FM_MENU_NONE);
    Focalized_MenuObservation_clear();
}

/* After each frame step: the page now up, for whoever follows the menu, and
 * the body's own publication for its tools. */
static void Focalized_MenuStack_observe(void *state)
{
    const struct menu_stack *stack = state;
    if (Focalized_shownStack == stack && stack->depth) {
        const struct menu_level *top = &stack->levels[stack->depth - 1];
        FM_Menu_shown(FM_MenuPresenter_FOCAL,
            top->index == 0 && top->within_count ? top->within[0] : top->node);
    }
    Focalized_MenuObservation_publish();
}

/* Open at a place: the root, the page of it to show, each page opened
 * inside the last, and the row to focus. Each page remembers the row that
 * opened the next, so BACK returns to it. */
static void Focalized_MenuStack_openAt(struct menu_stack *stack, const struct MenuStackProps *props)
{
    struct menu_level *level = &stack->levels[0];
    int index;
    FM_Menu_enter(props->root);
    *level = (struct menu_level){.node = props->root, .focused = FM_MENU_NONE,
                                 .option = FM_ACTION_NONE};
    stack->depth = 1;
    stack->first = FM_MENU_NONE;
    Focalized_MenuStack_exitChange(stack, &(struct menu_exit_change){.event = MENU_EXIT_RESET});
    stack->rail = (unsigned char)(props->rail != 0);
    stack->rail_row = FM_MENU_NONE;
    index = 0;
    if (props->path_count > 0 && props->root == FM_Menu_getRootId()) {
        /* The tree's root shows its pages as tabs: the first page of the
         * path is the tab focus is in, not a level of its own. */
        stack->first = props->path[0];
        FM_Menu_enter(props->path[0]);
        level->within[level->within_count++] = props->path[0];
        index = 1;
    }
    for (; index < props->path_count && stack->depth < DEPTH; ++index) {
        const FM_MenuId node = props->path[index];
        struct FM_MenuNode shown = {0};
        level->focused = node;
        Focalized_MenuStack_enter(node);
        Focalized_resolveNode(node, &shown);
        level = &stack->levels[stack->depth];
        *level = (struct menu_level){.node = node, .opened = shown.id,
                                     .focused = FM_MENU_NONE,
                                     .option = FM_ACTION_NONE,
                                     .index = (unsigned char)stack->depth,
                                     .levels = props->path_levels ? props->path_levels[index] : 0};
        ++stack->depth;
    }
    level->focused = props->focused;
    /* Stock's cursor in a value's options opens the picker on that option,
     * over the page the value is listed in. */
    if (props->focused != FM_MENU_NONE && props->option != FM_ACTION_NONE &&
        stack->depth < DEPTH) {
        const struct menu_level options = {.node = props->focused, .focused = FM_MENU_NONE,
                                           .option = props->option,
                                           .index = (unsigned char)stack->depth};
        struct FM_MenuNode node;
        const struct menu_shown shown = Focalized_MenuStack_read(stack, &options, &node);
        if (!Focalized_MenuStack_isPicker(&options, &shown)) return;
        Focalized_MenuStack_enter(props->focused);
        stack->levels[stack->depth++] = options;
    }
}

/* It is up to the node how it is presented. */
static void Focalized_MenuStack_page(struct menu_stack *stack, struct menu_level *level)
{
    struct FM_MenuNode node;
    const struct menu_shown shown = Focalized_MenuStack_read(stack, level, &node);
    FM_MenuViewFunction *view = shown.view;
    if (level->saved_book_preview) {
        view = MenuPhotobook;
        node.child_count = 0;
    }
    struct MenuPageProps page = {
        .id = node.id, .first = level->within_count ? level->within[0] : stack->first,
        .focused = level->focused, .open = Focalized_MenuStack_open,
        .focus = Focalized_MenuStack_focus, .back = Focalized_MenuStack_pageBack,
        .context = level,
        .rail = level->index == 0 && stack->rail,
        .rail_focused = Focalized_MenuStack_railFocused,
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
        .no_step_from_none = stack->props.no_step_from_none,
        .no_prefetch = stack->props.no_prefetch,
#endif
    };
    if (raw_page(level->node) && Focalized_rawMenuView() != FOCALIZED_RAW_LIST) {
        Focalized_MenuObservation_tabs(0, 0, 0, 0);
        Focalized_MenuObservation_beginRows(node.id, 0, 0);
        Focalized_MenuObservation_endRows(FM_MENU_NONE, -1);
        Focalized_MenuObservation_columns(0);
        Focalized_MenuObservation_title(FM_MenuNode_title(&node));
        Focalized_rawMenuChrome(FM_MenuNode_title(&node));
    } else if (view && (!node.child_count || node.kind == FM_MenuKind_VALUE ||
                 Focalized_MenuStack_isView(view, Focalized_menuRecipeEditor) ||
                 Focalized_MenuStack_isPlaybackView(view))) {
        /* A view that draws its node whole and takes its own input. */
        Focalized_MenuObservation_tabs(0, 0, 0, 0);
        Focalized_MenuObservation_beginRows(node.id, 0, 0);
        Focalized_MenuObservation_endRows(FM_MENU_NONE, -1);
        Focalized_MenuObservation_columns(0);
        Focalized_MenuObservation_title(FM_MenuNode_title(&node));
        view(&(struct FM_MenuView){node.id, &node, true});
    } else if (shown.value) {
        /* Only a range reaches here: a list of options is not a page. */
        MenuSlider(page);
    } else if (node.id == FM_Menu_getRootId() && !view) {
        MenuTabsPage(page);
    } else {
        /* The opening link can name this occurrence of a shared page. */
        page.id = level->node;
        const struct menu_level *root = &stack->levels[0];
        const int accent = Focalized_pageAccent(root->within_count ?
                                               root->within[0] : stack->first);
        if (accent >= 0) page.accent = (unsigned char)accent;
        MenuListPage(page);
    }
}

/* The row a picker opened without one was opened from: the cell the page
 * beneath last reported for its focused row. The session restores stock's
 * cursor into a value's options, which pushes the value before a row has
 * handed the stack its element. */
static uint32_t Focalized_MenuStack_pickerAnchor(const struct menu_level *top,
                                                 const struct menu_level *beneath)
{
    if (top->anchor) return top->anchor;
    return beneath ? beneath->cell : 0;
}

/* The row a presented view is drawn over, for FM_Menu_anchor while it runs:
 * the row's element, or the box of a slot, which has none. */
static uint32_t Focalized_presentedAnchor;
static const struct FM_MenuRect *Focalized_presentedSlot;

FM_ON(FM_MenuBack, Focalized_MenuStack_requestBack);

int FM_Menu_anchor(struct FM_MenuRect *out)
{
    Clay_BoundingBox row;
    if (!out) return 0;
    *out = (struct FM_MenuRect){0};
    if (Focalized_presentedAnchor && Focal_Layer_bounds(Focalized_presentedAnchor, &row))
        *out = (struct FM_MenuRect){row.x, row.y, row.width, row.height};
    else if (Focalized_presentedSlot)
        *out = *Focalized_presentedSlot;
    else
        return 0;
    return 1;
}

/* A value's detail view over the row it was opened from: a window the row's
 * width, hanging from its top, as tall as the view's content. */
static void Focalized_MenuStack_valueWindow(const struct MenuOverlay *overlay,
                                            const struct FM_MenuRect *slot,
                                            const struct FM_MenuNode *node,
                                            FM_MenuViewFunction *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Dimensions screen = Focal_screenSize();
    const Clay_ElementId window = FOCAL_ID("value-window");
    const Clay_FloatingAttachPoints root_top_left = {
        .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP};
    const float border = (float)theme->popup_border_width;
    const struct Focal_PresentationStyle style = {
        .push = {theme->popup_scrim.a / 255.0f, 1.0f, 0.0f},
        .scrim_color = {0, 0, 0, 255},
        .shadow = &theme->window_shadow,
        .duration_ms = theme->popup_motion_duration_ms,
        .z = FOCAL_POPUP_OUTSIDE_Z,
    };
    Clay_BoundingBox row = {0}, panel = {0};
    int anchored = overlay->anchor && Focal_Layer_bounds(overlay->anchor, &row);
    float width, x, y;
    if (!anchored && slot) {
        row = (Clay_BoundingBox){slot->x, slot->y, slot->width, slot->height};
        anchored = 1;
    }
    width = anchored ? row.width : (float)theme->popup_min_width;
    if (width > screen.width - 2.0f * border) width = screen.width - 2.0f * border;
    if (width < (float)theme->popup_min_width) width = (float)theme->popup_min_width;
    x = anchored ? row.x + row.width - width : (screen.width - width) / 2.0f;
    if (x < 0) x = 0;
    y = anchored ? row.y : screen.height / 3.0f;
    /* Its height is its content's, so only the laid-out panel has it: keep
     * the window on the screen once that is known. */
    if (!Focal_Layer_bounds(Focal_Presentation_panelID(window.id), &panel))
        Focal_invalidateCurrent();
    else if (y + panel.height > screen.height)
        y = screen.height - panel.height > 0 ? screen.height - panel.height : 0;
    Focalized_presentedAnchor = overlay->anchor;
    Focalized_presentedSlot = slot;
    FOCAL_PRESENTATION("value-window", &style,
        .presented = overlay->presented,
        .attach_to_root = 1,
        .attach = root_top_left,
        .panel_offset = {x, y},
        .panel_size = {width, 0},
        .panel_padding = {border, border, border, border},
        .panel_background = theme->popup_background,
        .panel_border = {.color = theme->popup_border,
            .width = CLAY_BORDER_ALL(border)},
        .closed_offset = width,
        .underneath_id = overlay->underneath,
        .focus_id = Focal_Presentation_panelID(window.id),
        .dismiss_direction = 0xff,
        .on_dismiss = overlay->dismiss,
        .on_dismissed = overlay->dismissed,
        .context = overlay->context,
        .observation_kind = FOCAL_PUSH_POPUP) {
        view(&(struct FM_MenuView){node->id, node, true});
    }
    Focalized_presentedAnchor = 0;
    Focalized_presentedSlot = 0;
}

/* Present `level` over the page beneath: its own view, a window, or a
 * value's picker. `beneath` is that page, which a sheet's picker points at
 * when the row it opened from gave no element. */
#ifdef FM_FOCAL_LOOK
/* A list opened from a tab's rows is ticked in that tab's accent. */
static unsigned char Focalized_MenuStack_accent(const struct menu_stack *stack)
{
    const struct menu_level *root = &stack->levels[0];
    const int accent = Focalized_pageAccent(root->within_count ? root->within[0] : stack->first);
    return accent >= 0 ? (unsigned char)accent : FOCAL_ACCENT_BLUE;
}
#endif

static void Focalized_MenuStack_presentOverlay(struct menu_stack *stack,
                                               const struct menu_level *level,
                                               const struct menu_level *beneath,
                                               uint32_t underneath, int presented)
{
    const struct MenuOverlay presentation = {
        .anchor = level->anchor,
        .underneath = underneath,
        .presented = (unsigned char)presented,
        .focused = Focalized_MenuStack_overlayFocus(stack),
        .dismiss = Focalized_MenuStack_overlayDismiss,
        .dismissed = Focalized_MenuStack_overlayDismissed,
        .open = Focalized_MenuStack_overlayOpen,
        .context = stack,
    };
    struct FM_MenuNode node;
    const struct menu_shown shown = Focalized_MenuStack_read(stack, level, &node);
    if (shown.over) {
        Focalized_menuOverlay = &presentation;
        FOCAL_KEYED(level->node) {
            if (Focalized_MenuStack_isView(shown.over, Focalized_filmEditorMenu) &&
                Focalized_filmEditorPresentation) {
                Focalized_filmEditorPresentation(
                    &(struct Focalized_FilmEditorPresentation){
                        .view = shown.over,
                        .menu_view = {node.id, &node, true},
                        .underneath = underneath,
                        .presented = presentation.presented,
                        .dismiss = presentation.dismiss,
                        .dismissed = presentation.dismissed,
                        .context = presentation.context,
                    });
            } else shown.over(&(struct FM_MenuView){node.id, &node, true});
        }
        Focalized_menuOverlay = 0;
    } else if (shown.window) {
        /* A window opened from a slot of its page's view anchors on the
         * slot. While the window moves out, the slot still describes it:
         * only an open rewrites it, and opens wait for the motion. */
        FOCAL_KEYED(level->node)
            Focalized_MenuStack_valueWindow(&presentation,
                stack->slot_known ? &stack->slot : 0, &node, shown.view);
    } else {
        FOCAL_KEYED(level->node)
            MENU_PICKER(.id = level->node,
                         .anchor = Focalized_MenuStack_pickerAnchor(level, beneath),
                         .underneath = presentation.underneath,
                         .presented = presentation.presented,
                         .focused_key = level->option,
                         .open = Focalized_MenuStack_pickerOpen,
                         .focused = Focalized_MenuStack_pickerFocused,
                         .dismiss = presentation.dismiss,
                         .dismissed = presentation.dismissed,
#ifdef FM_FOCAL_LOOK
                         .accent = Focalized_MenuStack_accent(stack),
#endif
                         .context = stack);
    }
}

void MenuStack(struct MenuStackProps props)
{
    FOCAL_COMPONENT(MenuStack) {
        struct menu_stack *stack = FOCAL_STATE(struct menu_stack);
        FM_MenuId open[DEPTH], opened_from[DEPTH];
        int pages, page_index, index;
        if (!stack) return;
        stack->props = props;
        if (!stack->depth) {
            Focalized_MenuStack_openAt(stack, &props);
            Focal_onCleanup(stack, Focalized_MenuStack_cleanup);
            Focal_observe(stack, FOCAL_OBSERVE_SUMMARY, Focalized_MenuStack_observe);
            Focal_workOnSignal(stack, FOCALIZED_CHANGE_MENU, Focalized_MenuStack_relayout);
        }
        Focalized_shownStack = stack;
        if (props.suspended) return;
        for (index = 0; index < stack->depth; ++index) {
            open[index] = stack->levels[index].node;
            opened_from[index] = index ? stack->levels[index - 1].focused : FM_MENU_NONE;
        }
        Focal_ownRoot(Focalized_MenuStack_respond, stack);

        const struct Focal_Theme *theme = Focal_theme();
        const Clay_ElementId menu = FOCAL_ID("menu");
        stack->navigation = menu.id;
        const struct menu_level *const top = &stack->levels[stack->depth - 1];
        const struct menu_shown top_shown = Focalized_MenuStack_readTop(stack);
        const int overlay = Focalized_MenuStack_isOverlay(top, &top_shown);
        const struct menu_level *const leaving = Focalized_MenuStack_exiting(stack);
        const int value = top->index && top_shown.value;
        /* A slider, the live picker, the recipe editor and a frame screen
         * cover the menu at once over the live image or the played photo:
         * they do not slide in, and no back pan competes with their input. */
        const int raw_preview = raw_page(top->node) &&
            Focalized_rawMenuView() == FOCALIZED_RAW_PREVIEW;
        const int cover = raw_preview || (value && top_shown.range) || top_shown.picture;
        const struct Focal_NavigationStyle style = {
            .push = {theme->push_sheet_scrim.a / 255.0f, 1.0f, 0.0f},
            .shadow = &theme->window_shadow,
            .page_background = cover ? (Clay_Color){0} : theme->group.page,
            .kind = cover ? FOCAL_NAVIGATION_COVER : FOCAL_NAVIGATION_STACK,
        };
        /* An overlay that is moving out has left the stack, and the page it
         * covered takes the keys. It stays reported until it has gone, as
         * leaving: a tool reads that page once it is at rest and the
         * overlay's preview has ended, and sends no key meant for the
         * overlay. The Fn sheet alone is reported gone once BACK leaves it. */
        {
            FM_MenuViewFunction *shown_over = top_shown.over;
            int shown_value = value, shown = stack->depth;
            if (leaving) {
                struct FM_MenuNode node;
                const struct menu_shown leaving_shown = Focalized_MenuStack_read(stack, leaving, &node);
                shown_over = leaving_shown.over;
                shown_value = leaving_shown.value;
                if (shown_over != MenuFnAssignment && shown < DEPTH) {
                    opened_from[shown] = stack->levels[stack->depth - 1].focused;
                    open[shown++] = leaving->node;
                }
            }
            Focalized_MenuObservation_stack(open, opened_from, shown,
                shown > 1 && (shown_value || shown_over == MenuActions ||
                              shown_over == MenuChecklist ||
                              (shown_over == MenuFnAssignment && !leaving)),
                shown > stack->depth, menu.id);
        }
        if (Focalized_focusAreaActive() && Focalized_focusAreaDraw) {
            Focalized_focusAreaDraw();
            return;
        }
        if (Focalized_networkOperationView && Focalized_networkOperationPanel) {
            const struct Focalized_NetworkPanel *panel = Focalized_networkOperationView();
            if (panel) {
                Focalized_MenuObservation_beginRows(panel->parent, 0, 0);
                Focalized_MenuObservation_endRows(FM_MENU_NONE, -1);
                Focalized_networkOperationPanel(panel);
                return;
            }
        }
        /* An overlay is not a page: the page beneath stays on top of the
         * navigation stack while it is presented over it. */
        page_index = stack->depth - 1 - (overlay ? 1 : 0);
        /* A picker can open a page without leaving. Such covered pickers
         * stay in the menu history, but are not navigation pages. */
        pages = 0;
        for (index = 0; index <= page_index; ++index) {
            struct FM_MenuNode node;
            const struct menu_level *const level = &stack->levels[index];
            const struct menu_shown shown = level == top ? top_shown : index ?
                Focalized_MenuStack_read(stack, level, &node) : (struct menu_shown){0};
            if (!Focalized_MenuStack_isPicker(level, &shown)) ++pages;
        }
        FOCAL_NAVIGATION("menu", &style, .depth = (uint32_t)pages,
                         .page_key = stack->levels[page_index].node,
                         .on_back = cover ? 0 : Focalized_MenuStack_back,
                         .context = stack) {
            FOCAL_KEYED(stack->levels[page_index].node)
                Focalized_MenuStack_page(stack, &stack->levels[page_index]);
        }
        if (leaving) {
            /* The overlay has left the stack; only its exit motion remains,
             * over the page that now takes the keys. */
            Focalized_MenuStack_presentOverlay(stack, leaving,
                stack->depth ? &stack->levels[stack->depth - 1] : 0,
                Focal_Navigation_pageID(menu.id), 0);
        } else if (overlay) {
            Focalized_MenuStack_presentOverlay(stack, top,
                stack->depth > 1 ? &stack->levels[stack->depth - 2] : 0,
                Focal_Navigation_pageID(menu.id), 1);
        }
        /* A page's library opens its dialog or keyboard from a row or from
         * an option, so it covers whatever the stack shows. */
        MENU_MODAL(.anchor = stack->levels[page_index].cell,
                   .underneath = Focal_Navigation_pageID(menu.id),
                   .accent = FOCAL_ACCENT_BLUE);
    }
}
