/* The rows of a page of the menu tree. The standard layout is the toolkit's
 * lazy list of standard rows; a page that names a detail view lays its
 * children out itself in slots, which are members of a focus group. Either
 * way the toolkit owns focus. */
#include "MenuStack.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "my_menu_views.h"
#endif
#include "appearance_style.h"

#include "Group.h"
#include "assets.h"
#include "fm_action.h"
#include "focal_components.h"
#include "focal_focus.h"
#include "focal_layer_layout.h"
#include "focal_lazy_list.h"
#include "fm_focal_host_renderer.h"
#include "focal_scroll_view.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "menu_labels.h"
#include "menu_observation.h"
#include "custom_settings_x70_110.h"
#include "menu_rows.h"
#include "xt20_lut_ui.h"
#include "menu_tabs.h"
#ifndef FM_XPP_NATIVE_FOCAL_MENU
#include "fm_menu_declare.h"
#ifndef FOCALIZED_STOCK_FACTS_ABSENT
#include "resources.h"
#endif
#endif
#include "x70_action_resources.h"
#include "x70_glyphs.h"
#include <string.h>


/* The recipe editor mod's optional declaration hook. */
extern void Focalized_editorDeclaredView(struct FM_MenuNode *) __attribute__((weak));

#define GROUPS 4
#define MENU_SECTIONS 32
/* How much of the page around a focused slot a move keeps in view. */
#define REVEAL_GAP 12.0f

/* One row: a child of the page or of a group shown in its place, or a
 * group's heading. */
struct menu_row {
    FM_MenuId id;               /* the child as its parent lists it; a heading: its group */
    struct FM_MenuNode node;    /* what it shows: a link's target */
    FM_MenuId groups[GROUPS];   /* the groups it is in, outermost first */
    unsigned char group_count, heading;
};

struct menu_frame {
    FM_MenuId parent;
    int next, count;
};

/* A position records where to resume after the row at index. */
struct menu_position {
    FM_MenuId supplement;
    struct menu_frame at[GROUPS + 1];
    int depth;                  /* frames in use; 0 past the last row */
    int index;                  /* the row just read, or -1 */
};

struct menu_cursor {
    struct menu_position position;
    struct menu_row row;
};

/* Keep positions without retaining localized row contents. Reading a row anew starts after the
 * nearest kept position before it, and each row passed on the way is read from the camera's own
 * menu: on an X-Processor 4 body a row asks stock about every option of its setting, so the place
 * after each row is kept and moving focus reads one row. */
#if defined(XP4_TARGET) || !defined(__arm__)
#define MENU_POSITIONS 64
#define MENU_POSITION_STRIDE 1
#else
#define MENU_POSITIONS 4
#define MENU_POSITION_STRIDE 8
#endif

/* The rows whose shown value is kept: more than the list lays out at once,
 * which is the screen and about a screen ahead on each side. A value longer
 * than is kept reads as empty until its cell is filled under focus. */
#define MENU_ROWS_SHOWN 32
/* Rows whose focusability the last walk of every row recorded. */
#define MENU_FOCUS_ROWS 256
#define MENU_ROW_SHOWN_BYTES 64

struct menu_rows {
    struct MenuRowsProps props;
    struct menu_cursor cursor;
    struct menu_position positions[MENU_POSITIONS];
    struct Focal_Row scratch;
    struct Focal_FocusRequest focus;
    FM_MenuId focused;          /* the focused row, by node id */
    FM_MenuId reported;         /* the row last reported to the stack */
    int focused_index, count;
    uint32_t focusable_rows[MENU_FOCUS_ROWS / 32];
#ifndef __arm__
    /* Where the body's screen changes (Focalized_MenuRows_pageBreak), for
     * the rows the last complete walk read: the list's pages ask each row,
     * and a new tab's first frame asks them all (list_paging.c). */
    uint32_t screen_breaks[MENU_FOCUS_ROWS / 32];
    unsigned char breaks_known;
#endif
    float pitch;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    struct { uint16_t index, first_focus; FM_MenuId id; } headings[MENU_SECTIONS];
#else
    struct { uint16_t index, first_focus; } headings[MENU_SECTIONS];
#endif
    uint16_t heading_height, group_gap;
    unsigned char heading_count;
    uint32_t scope, list, slots, scroll;
    unsigned int columns;       /* the slots a row of the page's view holds, or 0 */
    unsigned char has_views;    /* a row is drawn by an item view */
    unsigned char opened;
    unsigned char observing;    /* the walk is the one tools are told of */
    FM_MenuRevision revision;   /* the tree revision the displayed rows were read in */
    unsigned int section_serial;         /* the rail's last request that was met */
    /* The part of the page the rail chose: its rows are the ones shown. */
    int section_first, section_end;
    FM_MenuId section_page;
    unsigned char section_set;
    struct Focal_LazyRows window;        /* the rows on screen, as the list last said */
    unsigned char window_known;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    unsigned int initial_top;
    unsigned char initial_scroll;
#endif
    /* The value each row laid out last showed, by its place: when focus
     * moves, tools are told the focused row's from here, and its action is
     * not read a second time. */
    struct {
        FM_MenuId id;
        unsigned char known;
        char value[MENU_ROW_SHOWN_BYTES];
    } shown[MENU_ROWS_SHOWN];
};

/* The rows being laid out by a page's view, for FM_Menu_slot. */
static struct menu_rows *Focalized_slotRows;
/* The slots to a row the view being laid out declared, for FM_Menu_columns. */
static unsigned int Focalized_viewColumns;
/* What the action of the row last filled holds, for tools: the list reads
 * it to show the row, and reads it once. */
static struct {
    unsigned char read, toggle;
    uint32_t current;
} Focalized_rowHeld;

/* ---- Reading rows ------------------------------------------------------ */

__attribute__((weak))
FM_MenuId Focalized_extraRows(FM_MenuId page)
{
    (void)page;
    return FM_MENU_NONE;
}

__attribute__((weak))
int Focalized_extraRow(FM_MenuId row)
{
    (void)row;
    return 0;
}

static void Focalized_MenuRows_rewind(struct menu_rows *rows)
{
    struct menu_position *position = &rows->cursor.position;
    struct FM_MenuNode page;
    position->index = -1;
    position->depth = 0;
    position->supplement = FM_MENU_NONE;
    if (FM_Menu_readNode((struct FM_MenuRef){rows->props.page.id, rows->revision},
                         &page) != FM_MenuRead_OK) return;
    position->at[0] = (struct menu_frame){page.id, 0, page.child_count};
    position->supplement = Focalized_extraRows(page.id);
    position->depth = 1;
}

/* A group whose children are all hidden occupies no space. Follow links
 * before deciding visibility so absent features also leave no heading. */
static int Focalized_MenuRows_hasChildren(const struct FM_MenuNode *group, int depth,
                                         FM_MenuRevision revision)
{
    int index;
    if (depth > GROUPS) return 0;
    for (index = 0; index < group->child_count; ++index) {
        struct FM_MenuNode node;
        const enum FM_MenuRead read = FM_Menu_readChild((struct FM_MenuRef){group->id, revision},
                                                        index, &node);
        if (read == FM_MenuRead_CHANGED) return 0;
        if (read != FM_MenuRead_OK ||
            (node.kind == FM_MenuKind_LINK &&
             FM_Menu_readRow((struct FM_MenuRef){node.id, revision}, &node) != FM_MenuRead_OK) ||
            node.status == FM_MenuStatus_HIDDEN)
            continue;
        if (node.kind != FM_MenuKind_GROUP ||
            Focalized_MenuRows_hasChildren(&node, depth + 1, revision))
            return 1;
    }
    return 0;
}

/* Advance to the next row: 1, or 0 past the last. A hidden child, and a
 * link whose target is hidden, are passed over. */
static int Focalized_MenuRows_next(struct menu_rows *rows)
{
    struct menu_position *position = &rows->cursor.position;
    struct menu_row *row = &rows->cursor.row;
    struct FM_MenuNode node;
    int level;
    while (position->depth) {
        struct menu_frame *frame = &position->at[position->depth - 1];
        if (frame->next >= frame->count) {
            if (position->depth == 1 && position->supplement != FM_MENU_NONE) {
                const FM_MenuId extra = position->supplement;
                position->supplement = FM_MENU_NONE;
                if (FM_Menu_readNode((struct FM_MenuRef){extra, rows->revision},
                                     &node) == FM_MenuRead_OK) {
                    *frame = (struct menu_frame){extra, 0, node.child_count};
                    continue;
                }
            }
            --position->depth;
            continue;
        }
        const enum FM_MenuRead read = FM_Menu_readChild(
            (struct FM_MenuRef){frame->parent, rows->revision}, frame->next++, &node);
        if (read == FM_MenuRead_CHANGED) return 0;
        if (read != FM_MenuRead_OK) continue;
        if (node.status == FM_MenuStatus_HIDDEN) {
            if (rows->observing) Focalized_MenuObservation_hiddenRow(node.id);
            continue;
        }
        row->id = node.id;
        row->group_count = 0;
        for (level = 1; level < position->depth; ++level)
            row->groups[row->group_count++] = position->at[level].parent;
        if (node.kind == FM_MenuKind_LINK &&
            (FM_Menu_readRow((struct FM_MenuRef){node.id, rows->revision}, &node) != FM_MenuRead_OK ||
             node.status == FM_MenuStatus_HIDDEN)) {
            if (rows->observing) Focalized_MenuObservation_hiddenRow(row->id);
            continue;
        }
        if (Focalized_editorDeclaredView) Focalized_editorDeclaredView(&node);
#ifdef FM_MENU_my_menu
        /* Pinned links use list rows even when the target's parent uses tiles. */
        if (FM_Id_number(row->id) == FM_MENU_my_menu__rows) node.item_view = 0;
#endif
        row->node = node;
        row->heading = node.heading;
        if (node.kind == FM_MenuKind_GROUP) {
            if (!Focalized_MenuRows_hasChildren(&node, position->depth, rows->revision)) continue;
            /* A group's rows follow in its place, under its label. */
            if (position->depth <= GROUPS)
                position->at[position->depth++] = (struct menu_frame){node.id, 0, node.child_count};
            if (!node.label.utf8[0]) continue;
            row->heading = 1;
            if (row->group_count < GROUPS) row->groups[row->group_count++] = node.id;
        }
        const unsigned int next = (unsigned int)++position->index + 1u;
        if (next % MENU_POSITION_STRIDE == 0)
            rows->positions[(next / MENU_POSITION_STRIDE - 1u) % MENU_POSITIONS] = *position;
        return 1;
    }
    return 0;
}

static int Focalized_MenuRows_at(struct menu_rows *rows, int index, struct menu_row *out)
{
    struct menu_position *position = &rows->cursor.position;
    const struct menu_position *nearest = 0;
    if (index < 0 || rows->revision != FM_Menu_revision()) return 0;
    const int back = position->index > index || (!position->depth && position->index == index);
    if (back || position->index < index) {
        for (unsigned int i = 0; i < MENU_POSITIONS; ++i) {
            const struct menu_position *candidate = &rows->positions[i];
            if (candidate->depth && candidate->index < index &&
                candidate->index > (nearest ? nearest->index : back ? -1 : position->index))
                nearest = candidate;
        }
        if (nearest) *position = *nearest;
        else if (back) Focalized_MenuRows_rewind(rows);
    }
    while (position->index < index)
        if (!Focalized_MenuRows_next(rows)) return 0;
    if (rows->revision != FM_Menu_revision()) return 0;
    *out = rows->cursor.row;
    return 1;
}

static int Focalized_MenuRows_focusable(const struct menu_row *row)
{
    return !row->heading && row->node.status == FM_MenuStatus_ENABLED &&
        (row->node.kind == FM_MenuKind_PAGE || row->node.kind == FM_MenuKind_VALUE ||
         row->node.kind == FM_MenuKind_COMMAND);
}

/* What tools are told of a listed row: its node's status and kind, whether
 * OK runs it in place, and whether focus can land on it. */
static unsigned int Focalized_MenuRows_status(const struct menu_row *row)
{
    const struct FM_MenuNode *node = &row->node;
    const int runs = !row->heading && (node->kind == FM_MenuKind_COMMAND ||
        (node->kind == FM_MenuKind_PAGE &&
         FM_MenuView_function(node->detail_view) == MenuConfirmation));
    return ((unsigned int)node->status & FOCALIZED_MENU_ROW_STATUS) |
        (((unsigned int)node->kind << FOCALIZED_MENU_ROW_KIND_SHIFT) & FOCALIZED_MENU_ROW_KIND) |
        (runs ? FOCALIZED_MENU_ROW_RUNS : 0u) |
        (Focalized_MenuRows_focusable(row) ? FOCALIZED_MENU_ROW_FOCUS : 0u);
}

/* ---- What a standard row shows ----------------------------------------- */

/* A body that scales no label draws each at its full width. */
__attribute__((weak))
unsigned char Focalized_menuLabelWidth(uint32_t resource)
{
    (void)resource;
    return 0;
}

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* The text that draws stock artwork `artwork` as a value, on a body whose glyph atlas draws stock's
 * own icons (the X-T3, xt3_film_icons.c): 1 when written. Elsewhere the artwork draws as itself. */
__attribute__((weak))
int Focalized_menuArtworkText(unsigned int artwork, char *out, unsigned int capacity)
{
    (void)artwork;
    (void)out;
    (void)capacity;
    return 0;
}
#endif

/* Artwork for a value: the theme's asset for it, or the artwork itself. A
 * stock caption's artwork is the glyph its text begins with (FRAMING
 * GUIDELINE's compact guide), which the value draws as text; the vector
 * atlas has no page for the caption's own id. */
static void Focalized_MenuRows_valueArtwork(struct Focal_Row *out, unsigned int artwork,
                                            enum FM_IconKind kind)
{
    const enum Focal_AssetRole role = Focalized_x70AssetRole(artwork);
    struct Focal_ResolvedAsset asset;
    unsigned int glyph;
    if (!artwork) return;
    if (Focalized_x70AssetResolve(role, &asset)) {
        if (asset.kind == FOCAL_ASSET_KIND_GLYPH) out->value_icon_role = role;
        else out->value_vector_role = role;
        return;
    }
#if defined(FM_XPP_NATIVE_FOCAL_MENU) || !defined(FOCALIZED_ENCODING_GLYPH_FIRST)
    glyph = kind == FM_IconKind_GLYPH ? artwork : 0;
#else
    glyph = kind == FM_IconKind_GLYPH ? artwork :
        artwork < FOCALIZED_ENCODING_GLYPH_FIRST ? x70_action_resource_artwork(artwork) : 0;
#endif
    if (Focalized_menuIconGlyph(glyph)) {
        out->value.utf8[x70_utf8_encode(out->value.utf8, glyph)] = 0;
        return;
    }
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    if (kind == FM_IconKind_ARTWORK &&
        Focalized_menuArtworkText(artwork, out->value.utf8, sizeof out->value.utf8))
        return;
#endif
    out->value_vector = artwork;
}

/* A value row shows its action's current option, or why it is disabled. A
 * range is shown on the live slider, not as a list of options. */
static void Focalized_MenuRows_value(const struct FM_MenuNode *node, struct Focal_Row *out)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    int index;
    out->action_kind = FOCAL_ITEM_CHOICE;
    if (FM_Action_get(node->action, &action) != FM_Result_DONE) return;
    Focalized_rowHeld.read = 1;
    Focalized_rowHeld.toggle = action.kind == FM_ActionKind_TOGGLE;
    Focalized_rowHeld.current = action.current;
    if (action.kind == FM_ActionKind_RANGE) out->action_kind = FOCAL_ITEM_SLIDER;
    out->opens = action.kind != FM_ActionKind_TOGGLE && action.count > 0;
    if (action.kind == FM_ActionKind_TOGGLE &&
        (out->kind == FOCAL_ROW_KIND_CHECKBOX_ON || out->kind == FOCAL_ROW_KIND_CHECKBOX_OFF)) {
        /* A toggle whose icon is a check box is that box, in the state the
         * action holds: no ON or OFF is written beside it. */
        out->kind = action.current != FM_ACTION_NONE && action.current != 0 ?
            FOCAL_ROW_KIND_CHECKBOX_ON : FOCAL_ROW_KIND_CHECKBOX_OFF;
        out->value.utf8[0] = 0;
        return;
    }
    if (!action.enabled &&
        (action.reason.utf8[0] || action.reason_icon.kind != FM_IconKind_NONE)) {
        Focal_textSet(&out->value, action.reason.utf8);
        if (!action.reason.utf8[0])
            Focalized_MenuRows_valueArtwork(out, action.reason_icon.value,
                                            action.reason_icon.kind);
        return;
    }
    /* The row's own value, when its provider gives one: artwork the theme
     * knows, other artwork as itself (FILM SIMULATION's film badges), or
     * the text. */
    if (node->value.resource && node->value.resource != FM_TEXT_EMPTY) {
        const enum Focal_AssetRole role = Focalized_x70AssetRole(node->value.resource);
        struct Focal_ResolvedAsset asset;
        if (Focalized_x70AssetResolve(role, &asset) ||
            (node->value.resource & 0xff000000u) == 0xff000000u) {
            out->value.utf8[0] = 0;
            Focalized_MenuRows_valueArtwork(out, node->value.resource, FM_IconKind_ARTWORK);
            return;
        }
    }
    if (node->value.utf8[0] || node->value.resource == FM_TEXT_EMPTY) return;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    /* The held option's badge, drawn as text (Focalized_MenuRows_fill), stands for its caption. */
    if (node->value_icon.kind == FM_IconKind_ARTWORK && out->value.utf8[0]) return;
#endif
    for (index = 0; index < action.count; ++index) {
        if (FM_Action_getOption(node->action, index, &option) != FM_Result_DONE ||
            option.key != action.current) continue;
        Focal_textSet(&out->value, option.caption.utf8);
        if (!option.caption.utf8[0] && option.artwork.kind != FM_IconKind_NONE)
            Focalized_MenuRows_valueArtwork(out, option.artwork.value, option.artwork.kind);
        return;
    }
}

void Focalized_menuNodeIcon(struct Focal_Row *row, const struct FM_MenuNode *node)
{
    if (node->icon.kind == FM_IconKind_GLYPH) {
        /* A font glyph: the theme's asset for it, or the glyph itself. */
        row->icon_role = Focalized_x70AssetRole(node->icon.value);
        if (row->icon_role == FOCAL_ASSET_NONE) row->icon_glyph = node->icon.value;
    } else if (node->icon.kind == FM_IconKind_ARTWORK) {
        Focalized_menuRowIcon(row, node->icon.value);
    }
}

/* Whether the body's own menus draw row `id`'s arrow: 1 or 0, or -1 when
 * they do not say and the row's kind decides. */
__attribute__((weak))
int Focalized_rowDisclosure(FM_MenuId id)
{
    (void)id;
    return -1;
}

/* Widest a row's text value draws on this body, in pixels, condensed and
 * clipped into its measured cell beyond (Focal_Row's value_max_width); 0
 * where values draw as they measure. */
__attribute__((weak))
unsigned int Focalized_rowValueMaxWidth(void)
{
    return 0;
}

/* A body's last word on a filled row: a shorter name or value where the two would not fit at the
 * list's letter width, and the width the value may take beside this name. */
__attribute__((weak))
void Focalized_rowFit(struct Focal_Row *row)
{
    (void)row;
}

/* 1 where the body draws a row's arrow only while the row has the focus
 * (the X-E5's stock menu in its own font), 0 where every row that opens
 * shows one. */
__attribute__((weak))
int Focalized_rowArrowOnFocusOnly(void)
{
    return 0;
}

/* 0 where the body draws no arrow on a row it dims (the X-E5), 1 where a
 * dimmed row keeps its kind's arrow. */
__attribute__((weak))
int Focalized_dimmedRowArrows(void)
{
    return 1;
}

static void Focalized_MenuRows_fill(const struct menu_row *row, struct Focal_Row *out)
{
    const struct FM_MenuNode *node = &row->node;
    int disclosure;
    memset(out, 0, sizeof *out);
    Focalized_rowHeld.read = 0;
    Focal_textSet(&out->label, node->label.utf8);
    out->label_width = Focalized_menuLabelWidth(node->label.resource);
    /* A row added after a stock SET-UP page's own rows draws no icon, as
     * those rows draw none. */
    if (!Focalized_extraRow(row->id)) Focalized_menuNodeIcon(out, node);
    /* A row focus cannot land on (a heading, a disabled row) reads gray, as
     * stock draws its disabled rows. */
    out->disabled = !Focalized_MenuRows_focusable(row);
    /* A locked I.Q. row keeps its focus (its OK shows the notice) but reads
     * disabled, as the LUT product requires. */
    if (Focalized_xt20LutRowLocked && Focalized_xt20LutRowLocked(out->label.utf8))
        out->disabled = 1;
    if (row->heading) {
        out->action_kind = FOCAL_ITEM_HEADING;
        return;
    }
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    out->custom = (unsigned char)Focalized_treeRowCustom_x70_110(node->id);
    out->value_max_width = (unsigned short)Focalized_rowValueMaxWidth();
#endif
    Focal_textSet(&out->value, node->value.utf8);
#ifndef FOCALIZED_STOCK_FACTS_ABSENT
    /* A build without stock facts (X-Processor 5) has no renderer for
     * stock's value pictures; its rows show the value's words. */
    /* Artwork the body draws as text (the X-T3's stock badges) is the value's text. */
    if (node->value_icon.kind == FM_IconKind_GLYPH) out->value_glyph = node->value_icon.value;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    else if (node->value_icon.kind == FM_IconKind_ARTWORK &&
             !Focalized_menuArtworkText(node->value_icon.value, out->value.utf8, sizeof out->value.utf8))
        out->value_vector = node->value_icon.value;
#else
    else if (node->value_icon.kind == FM_IconKind_ARTWORK) out->value_vector = node->value_icon.value;
#endif
#endif
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* Preserve the body's opener, row style and value column width. */
    out->opens = node->opens;
    out->kind = node->row_kind;
    out->custom = node->custom;
    out->value_max_width = node->value_max_width ? node->value_max_width :
        (unsigned short)Focalized_rowValueMaxWidth();
#endif
    switch (node->kind) {
    case FM_MenuKind_PAGE: {
        /* A page that only asks a question before it runs reads as the
         * command it is, a value editor as the editor it opens, a screen
         * stock draws itself as a handoff, and any other page is somewhere
         * to go. */
        FM_MenuViewFunction *view = FM_MenuView_function(node->detail_view);
        out->action_kind = view == StockScreen ? FOCAL_ITEM_HANDOFF :
            view == MenuConfirmation ? FOCAL_ITEM_COMMAND :
            view == MenuEditor ? FOCAL_ITEM_EDITOR : FOCAL_ITEM_SUBMENU;
        out->opens = 1;
        break;
    }
    case FM_MenuKind_VALUE:
        Focalized_MenuRows_value(node, out);
        /* A value such as ISO can keep its choices and profile editing on
         * stock's screen. Its detail view owns activation, as for a page. */
        if (FM_MenuView_function(node->detail_view) == StockScreen) {
            out->action_kind = FOCAL_ITEM_HANDOFF;
            out->opens = 1;
            break;
        }
        /* A value with an editor of its own opens that, not a list of its
         * options. */
        if (Focalized_MenuStack_valueHasWindow(node)) {
            out->action_kind = FOCAL_ITEM_EDITOR;
            out->opens = 1;
        }
        break;
    case FM_MenuKind_COMMAND:
        out->action_kind = FOCAL_ITEM_COMMAND;
        break;
    default:
        out->action_kind = FOCAL_ITEM_VALUE;
        break;
    }
#ifdef FM_MENU_my_menu
    Focalized_myMenuRow(row->id, out);
#endif
    if (out->disabled && !strcmp(out->label.utf8, out->value.utf8))
        out->value.utf8[0] = 0;
    /* The arrow follows the body's menus where they say where it is. */
    disclosure = Focalized_rowDisclosure(row->id);
    if (disclosure >= 0) out->opens = (unsigned char)disclosure;
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    if (out->disabled && !Focalized_dimmedRowArrows()) out->opens = 0;
#endif
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* The body's chevron is the row's own: a disabled row keeps it, as its
     * screen draws it. */
    if (node->opens) out->opens = 1;
#endif
    Focalized_rowFit(out);
}

/* A listed row by its id, filled as its cell is: a link shows its target,
 * and a group with a label is listed as its heading. */
int Focalized_MenuRows_describe(FM_MenuId row, struct Focal_Row *out)
{
    struct menu_row listed = {.id = row};
    if (!out || !Focalized_resolveNode(row, &listed.node)) return 0;
    listed.heading = listed.node.heading ||
        (listed.node.kind == FM_MenuKind_GROUP && listed.node.label.utf8[0]);
    Focalized_MenuRows_fill(&listed, out);
    return 1;
}

/* ---- Focus and activation ---------------------------------------------- */

static Clay_ElementId Focalized_MenuRows_slotID(const struct menu_rows *rows, FM_MenuId id);

/* The element the focused row is drawn in: the cell of the page's lazy
 * list, or 0 for a page's own view, whose slots are elements rather than
 * layers, so a picker has no cell to point at. */
static uint32_t Focalized_MenuRows_focusCell(const struct menu_rows *rows,
                                             const struct menu_row *row)
{
    struct FM_MenuNode node;
    if (!row || FM_Menu_readNode((struct FM_MenuRef){rows->props.page.id, rows->revision},
                                 &node) != FM_MenuRead_OK) return 0;
    if (FM_MenuView_function(node.detail_view)) return 0;
    return rows->focused_index < 0 ? 0 :
        Focal_LazyList_cellID(rows->list, (uint32_t)rows->focused_index);
}

/* Tell the stack, and tools, where focus is. */
static void Focalized_MenuRows_report(struct menu_rows *rows)
{
    struct menu_row row;
    const struct MenuPageProps *page = &rows->props.page;
    rows->reported = FM_MENU_NONE;
    if (Focalized_MenuRows_at(rows, rows->focused_index, &row)) {
        const uint32_t cell = Focalized_MenuRows_focusCell(rows, &row);
        rows->reported = row.id;
        if (page->focus)
            page->focus(page->context, row.id, row.groups, row.group_count, cell);
        /* A row of the list shows the value its cell was last filled with;
         * a slot of the page's own view shows what its node holds. A page
         * shown again after BACK lays out its kept cells without filling
         * them, so a row not filled since is filled here. */
        const char *value = row.node.value.utf8;
        if (cell) {
            const unsigned int place = (unsigned int)rows->focused_index % MENU_ROWS_SHOWN;
            if (rows->shown[place].known && rows->shown[place].id == row.id) {
                value = rows->shown[place].value;
            } else {
                Focalized_MenuRows_fill(&row, &rows->scratch);
                value = rows->scratch.value.utf8;
            }
        }
        Focalized_MenuObservation_focusedText(row.node.label.utf8, value);
    } else {
        if (page->focus) page->focus(page->context, FM_MENU_NONE, 0, 0, 0);
        Focalized_MenuObservation_focusedText("", "");
    }
    Focalized_MenuObservation_focus(rows->focused, rows->focused_index);
}

/* Tell the rail which row to follow: the focused one while it is on screen
 * or the list is headed to it, and otherwise the top one, so scrolling away
 * from focus moves the rail with the rows. At the end of the list the last
 * row is the one shown, even with rows of the part before it on screen.
 * While the rail has focus it leads, except when a finger moves the rows. */
static void Focalized_MenuRows_follow(struct menu_rows *rows, int finger)
{
    const struct MenuRowsProps *props = &rows->props;
    const struct Focal_LazyRows *window = &rows->window;
    int row = rows->focused_index;
    if (!props->row_shown || (props->rail_focused && !finger)) return;
    if (row < 0 && rows->section_set && rows->section_page == props->page.id) {
        /* No row of the rail's part can take focus: the rail still follows
         * the part it chose, not the page's first row. */
        props->row_shown(props->page.context, rows->section_first);
        return;
    }
    if (rows->window_known) {
        const uint32_t focus = row < 0 ? UINT32_MAX : (uint32_t)row;
        const int focus_shown =
            (focus >= window->visible_first && focus < window->visible_end) ||
            (focus >= window->resting_first && focus < window->resting_end);
        if (!focus_shown) {
            row = (int)window->visible_first;
            if (window->visible_end == (uint32_t)rows->count && window->visible_first)
                row = rows->count - 1;
        }
    }
    if (row >= 0) props->row_shown(props->page.context, row);
}


/* The rail chose a part of the page: focus its first row that can take
 * focus, and show the part whole when it fits. */
static void Focalized_MenuRows_showSection(struct menu_rows *rows, int first, int end)
{
    struct menu_row row;
    int index;
    if (end > rows->count) end = rows->count;
    if (first < 0) first = 0;
    if (end < first) end = first;
    rows->section_first = first;
    rows->section_end = end;
    rows->section_page = rows->props.page.id;
    rows->section_set = 1;
    if (first >= end) {
        /* The part holds no row: its tab is still the chosen one, with no
         * row to focus. */
        rows->focused_index = -1;
        rows->focused = FM_MENU_NONE;
        rows->focus = (struct Focal_FocusRequest){
            .index = FOCAL_LAZY_NO_FOCUS, .serial = Focal_FocusRequest_nextSerial()};
        Focalized_MenuRows_report(rows);
        return;
    }
    for (index = first; index < end; ++index)
        if (Focalized_MenuRows_at(rows, index, &row) && Focalized_MenuRows_focusable(&row)) break;
    rows->focused_index = index < end ? index : -1;
    rows->focused = index < end ? row.id : FM_MENU_NONE;
    rows->focus = (struct Focal_FocusRequest){
        .index = index < end ? (uint32_t)index : FOCAL_LAZY_NO_FOCUS,
        .serial = Focal_FocusRequest_nextSerial(),
        .reveal_first = (uint32_t)first, .reveal_end = (uint32_t)end,
    };
    Focalized_MenuRows_report(rows);
}

static void Focalized_MenuRows_prefetchGlyph(unsigned int glyph, unsigned int size)
{
    if (!glyph) return;
    char text[5];
    Clay_TextElementConfig font = {.fontSize = size};
    Focal_prefetchText((Clay_StringSlice){.chars = text,
        .length = (int32_t)x70_utf8_encode(text, glyph)}, &font);
}

/* Page entry already visits the rows beyond the lazy list. Queue their
 * localized labels, current values, and font icons before a drag reveals
 * them. Use the provider's value without reopening the row's action. */
__attribute__((weak))
void Focalized_prewarmPage(const struct FM_MenuNode *node)
{
    (void)node;
}

static void Focalized_MenuRows_prefetch(struct menu_rows *rows, const struct FM_MenuNode *node)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int heading = node->heading || node->kind == FM_MenuKind_GROUP;
    const unsigned int width = Focalized_menuLabelWidth(node->label.resource);
    Clay_TextElementConfig font = {
        .fontSize = heading ? theme->group.section_size : theme->text_size,
        .fontId = heading ? 0 : X70_FONT_CONDENSED(0, X70_FONT_CONDENSE_PERCENT(width)),
    };
    Focal_prefetchText((Clay_StringSlice){.chars = node->label.utf8,
        .length = (int32_t)strlen(node->label.utf8)}, &font);
    if (heading) return;
    if (node->kind == FM_MenuKind_PAGE) Focalized_prewarmPage(node);

    struct Focal_ResolvedAsset asset = {0};
    struct Focal_Row *row = &rows->scratch;
    row->icon_role = FOCAL_ASSET_NONE;
    row->icon_glyph = 0;
    row->icon_vector = 0;
    Focalized_menuNodeIcon(row, node);
    unsigned int glyph = row->icon_glyph;
    unsigned int vector = row->icon_vector;
    if (theme->assets && theme->assets->resolve && theme->assets->resolve(row->icon_role, &asset)) {
        glyph = asset.kind == FOCAL_ASSET_KIND_GLYPH ? asset.id : 0;
        if (asset.kind == FOCAL_ASSET_KIND_VECTOR || asset.kind == FOCAL_ASSET_KIND_TAB_ICON)
            vector = asset.id;
    }
    Focalized_MenuRows_prefetchGlyph(glyph, theme->icon_size);
    if (vector) FM_FocalRenderer_planVector(vector, theme->icon_vector_height);

#ifndef FOCALIZED_STOCK_FACTS_ABSENT
    /* Value pictograms are stored separately from their captions. */
    if (node->value_icon.kind == FM_IconKind_GLYPH)
        Focalized_MenuRows_prefetchGlyph(node->value_icon.value, theme->text_size);
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    else if (node->value_icon.kind == FM_IconKind_ARTWORK) {
        char badge[8];
        if (Focalized_menuArtworkText(node->value_icon.value, badge, sizeof badge)) {
            font = (Clay_TextElementConfig){.fontSize = theme->text_size};
            Focal_prefetchText((Clay_StringSlice){.chars = badge, .length = (int32_t)strlen(badge)}, &font);
        } else {
            FM_FocalRenderer_planVector(node->value_icon.value, theme->icon_vector_height);
        }
    }
#else
    else if (node->value_icon.kind == FM_IconKind_ARTWORK)
        FM_FocalRenderer_planVector(node->value_icon.value, theme->icon_vector_height);
#endif
#endif
    if (node->kind == FM_MenuKind_VALUE &&
        Focalized_x70AssetResolve(Focalized_x70AssetRole(node->value.resource), &asset)) {
        if (asset.kind == FOCAL_ASSET_KIND_GLYPH)
            Focalized_MenuRows_prefetchGlyph(asset.id, theme->text_size);
    } else {
        font = (Clay_TextElementConfig){.fontSize = theme->text_size};
        Focal_prefetchText((Clay_StringSlice){.chars = node->value.utf8,
            .length = (int32_t)strlen(node->value.utf8)}, &font);
    }
}

static float Focalized_MenuRows_offset(const void *context, uint32_t index);

/* Defined by a body that knows the rows of an earlier opening: while on, the rows read as they were then, and the body
 * looks at them again once the page shows. For the walk of a page that opens, most of whose rows are not on screen. */
extern void Focalized_rowsReadEarlier(int on) __attribute__((weak));

static uint32_t Focalized_MenuRows_revealFirst(const void *context, uint32_t index)
{
    const struct menu_rows *rows = context;
    for (unsigned int i = 0; i < rows->heading_count; ++i) {
        if (rows->headings[i].first_focus == index) return rows->headings[i].index;
    }
    return index;
}

/* Count the rows and keep focus with its row while others come and go.
 * When the row is gone, or none was chosen yet, focus goes to the nearest
 * row that can take it. */
static void Focalized_MenuRows_settle(struct menu_rows *rows, FM_MenuRevision revision)
{
    const int old = rows->focused_index;
    const FM_MenuId old_row = rows->reported;
    const int had_headings = rows->heading_count != 0;
    const float old_offset = old >= 0 ?
        Focalized_MenuRows_offset(rows, (uint32_t)old) : 0.0f;
    int index = 0, found = -1;
    struct menu_cursor focused_cursor;
    struct { int index; FM_MenuId id; } before = {-1, FM_MENU_NONE},
                                       after = {-1, FM_MENU_NONE};
    /* Establishing focus in a part the rail chose stays inside it: a part
     * whose rows cannot take focus leaves the page with none focused. */
    const int sectioned = old < 0 && rows->section_set &&
        rows->section_page == rows->props.page.id;
    rows->has_views = 0;
    rows->heading_count = 0;
    Focalized_MenuObservation_beginRows(rows->props.page.id, rows->scroll, rows->list);
    /* A change to the tree can change what any row's action holds: the
     * values read before it are read again as the list shows their rows. */
    if (rows->revision != revision) Focalized_MenuObservation_forgetValues();
    rows->revision = revision;
    for (unsigned int i = 0; i < MENU_POSITIONS; ++i) rows->positions[i].depth = 0;
    Focalized_MenuRows_rewind(rows);
    /* This walk is the list tools are told of: each row as it reads it, and
     * each child it passes over as hidden, where it passes it. */
    rows->observing = 1;
    memset(rows->focusable_rows, 0, sizeof rows->focusable_rows);
#ifndef __arm__
    unsigned int screen = 0, last_screen = 0;
    int screen_known = 0, last_known = 0;
    memset(rows->screen_breaks, 0, sizeof rows->screen_breaks);
    rows->breaks_known = 0;
#endif
    /* A page that opens reads as they are now the rows up to the one that takes the focus; those after it may be read
     * as they were earlier. */
    int earlier = 0;
    for (;; ++index) {
        if (!earlier && !rows->opened && Focalized_rowsReadEarlier && after.index >= 0 &&
            (rows->focused == FM_MENU_NONE || found >= 0)) {
            earlier = 1;
            Focalized_rowsReadEarlier(1);
        }
        if (!Focalized_MenuRows_next(rows)) break;
        const struct menu_row *at = &rows->cursor.row;
#ifndef __arm__
        /* As Focalized_MenuRows_pageBreak decides: both rows on a known
         * screen, and the screens differ. */
        if (index < MENU_FOCUS_ROWS) {
            screen_known = Focalized_rowScreen(rows->props.page.id, at->id, &screen);
            if (index && last_known && screen_known && screen != last_screen)
                rows->screen_breaks[index / 32] |= 1u << (index % 32);
            last_known = screen_known;
            last_screen = screen;
        }
#endif
        Focalized_MenuObservation_row(at->id, Focalized_MenuRows_status(at));
        if (at->heading && rows->heading_count < MENU_SECTIONS) {
            rows->headings[rows->heading_count].index = (uint16_t)index;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
            rows->headings[rows->heading_count].id = at->id;
#endif
            rows->headings[rows->heading_count++].first_focus = UINT16_MAX;
        }
        if (!rows->opened && !at->node.item_view)
            Focalized_MenuRows_prefetch(rows, &at->node);
        if (!at->heading && at->node.item_view) rows->has_views = 1;
        if (rows->props.preview || !Focalized_MenuRows_focusable(at)) continue;
        if (index < MENU_FOCUS_ROWS) rows->focusable_rows[index / 32] |= 1u << (index % 32);
        if (rows->heading_count && rows->headings[rows->heading_count - 1u].first_focus == UINT16_MAX)
            rows->headings[rows->heading_count - 1u].first_focus = (uint16_t)index;
        if (sectioned && (index < rows->section_first || index >= rows->section_end))
            continue;
        if (rows->focused != FM_MENU_NONE &&
            (at->id == rows->focused || (found < 0 && at->node.id == rows->focused))) {
            found = index;
            focused_cursor = rows->cursor;
        }
        if (index <= old) {
            before.index = index;
            before.id = at->id;
        }
        if (after.index < 0 && index >= old) {
            after.index = index;
            after.id = at->id;
        }
    }
    if (earlier) Focalized_rowsReadEarlier(0);
    rows->observing = 0;
    rows->count = index;
#ifndef __arm__
    rows->breaks_known = revision == FM_Menu_revision();
#endif
    /* A walk the tree changed under ended early (stock leaving a screen
     * changes its menu): the rows it missed still exist, so focus stays with
     * its row until the walk of the new tree. */
    if (revision != FM_Menu_revision()) {
        Focalized_MenuObservation_endRows(rows->focused, rows->focused_index);
        return;
    }
    /* The focus callbacks read this row immediately after the walk. Keep
     * its live result from this pass instead of walking back to it again. */
    if (found >= 0) {
        rows->cursor = focused_cursor;
        rows->focused = rows->cursor.row.id;
    }
    /* The shift keeps the row that had focus where it was when headings
     * come or go above it; a focus move (a stock-followed page settles on
     * every DOWN) is revealed by the list instead, moving within the window. */
    const int retained = rows->opened && found >= 0 && old >= 0 && rows->focused == old_row;
    const float shift = (had_headings || rows->heading_count) && retained ?
        Focalized_MenuRows_offset(rows, (uint32_t)found) - old_offset : 0.0f;
    if (found < 0) {
        if (before.index >= 0 &&
            (after.index < 0 || old - before.index <= after.index - old)) {
            found = before.index;
            rows->focused = before.id;
        } else {
            found = after.index;
            rows->focused = after.id;
        }
    }
    Focalized_MenuObservation_endRows(rows->focused, found);
    /* The list reports its window when that changes. A page shown again has
     * the window it had, so publish the list's last one here: the
     * observation may still name the page that was on top. */
    struct Focal_LazyRows window;
    if (Focal_LazyList_rows(rows->list, &window)) {
        Focalized_MenuObservation_window((int)window.resting_first,
            (int)(window.resting_end - window.resting_first));
    }
    /* A removed row leaves another row at the focused index: report it. */
    const int section_opened = rows->props.section_opened && found >= 0;
    if (found == rows->focused_index && rows->opened && !shift && rows->focused == rows->reported &&
        !section_opened) return;
    rows->focused_index = found;
    rows->focus.index = found < 0 ? FOCAL_LAZY_NO_FOCUS : (uint32_t)found;
    /* Show the focused row itself, without the key margin: a page shown
     * again keeps the scroll it had, and a row already on screen stays. */
    rows->focus.reveal_first = found < 0 ? 0u :
        Focalized_MenuRows_revealFirst(rows, (uint32_t)found);
    rows->focus.reveal_end = found < 0 ? 0u :
        section_opened ? (uint32_t)rows->count : (uint32_t)found + 1u;
    rows->focus.scroll_shift = shift;
    rows->focus.serial = Focal_FocusRequest_nextSerial();
    Focalized_MenuRows_report(rows);
}

/* A value whose action is a toggle: 1, with the key of the option it does
 * not hold, or FM_ACTION_NONE when that option is not allowed now. */
static int Focalized_MenuRows_toggle(const struct FM_MenuNode *node, uint32_t *other)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    int index;
    if (FM_Action_get(node->action, &action) != FM_Result_DONE ||
        action.kind != FM_ActionKind_TOGGLE) return 0;
    *other = FM_ACTION_NONE;
    for (index = 0; index < action.count; ++index)
        if (FM_Action_getOption(node->action, index, &option) == FM_Result_DONE &&
            option.key != action.current) {
            if (option.allowed) *other = option.key;
            break;
        }
    return 1;
}

/* A row whose activation opens something. A list of no options (stock
 * hides every choice) opens nothing, unless its provider says the row opens:
 * X-Processor Pro reads a stock list's options when the row is entered and
 * counts none before. */
static int Focalized_MenuRows_opens(const struct menu_row *row)
{
    struct FM_Action action;
    uint32_t other;
    if (!Focalized_MenuRows_focusable(row) || row->node.kind == FM_MenuKind_COMMAND) return 0;
    if (row->node.kind == FM_MenuKind_PAGE || row->node.detail_view) return 1;
    if (FM_Action_get(row->node.action, &action) == FM_Result_DONE && action.kind == FM_ActionKind_CHOICE &&
        action.count <= 0 && !row->node.opens)
        return 0;
    return !Focalized_MenuRows_toggle(&row->node, &other);
}

/* Apply the selected action without looking up the live row again. */
static void Focalized_MenuRows_apply(const struct FM_MenuSelection *selected, void *context)
{
    struct menu_rows *rows = context;
    const struct FM_MenuNode *node = &selected->node;
    uint32_t key = FM_ACTION_NONE;
    if (node->kind != FM_MenuKind_COMMAND &&
        (node->kind != FM_MenuKind_VALUE || !Focalized_MenuRows_toggle(node, &key) ||
         key == FM_ACTION_NONE)) return;
    if (!FM_Menu_isCurrent(selected->ref.revision)) return;
    const FM_MenuRevision before = FM_Menu_revision();
    if (FM_Action_apply(node->action, key) == FM_Result_DONE) {
        Focalized_MenuObservation_applied(selected->ref.id, node->action, key);
        if (node->kind == FM_MenuKind_COMMAND)
            Focalized_MenuStack_refreshAppliedOpen(before);
    }
    Focal_relayout(rows);
}

/* OK on a row runs a command, flips a toggle, or opens a page or picker. */
static void Focalized_MenuRows_activate(struct menu_rows *rows, const struct menu_row *row,
                                        uint32_t anchor)
{
    const struct MenuPageProps *page = &rows->props.page;
    const struct FM_MenuRef ref = {row->id, rows->revision};
    if (!Focalized_MenuRows_focusable(row)) return;
    if (Focalized_MenuRows_opens(row))
        page->open(page->context, ref, anchor);
    else
        FM_Menu_dispatch(ref, Focalized_MenuRows_apply, rows);
}

/* ---- The standard list -------------------------------------------------- */

static float Focalized_MenuRows_pitch(const void *context, uint32_t index)
{
    (void)index;
    return ((const struct menu_rows *)context)->pitch;
}

static float Focalized_MenuRows_offset(const void *context, uint32_t index)
{
    const struct menu_rows *rows = context;
    unsigned int first = 0, end = rows->heading_count;
    while (first < end) {
        const unsigned int middle = first + (end - first) / 2u;
        if (rows->headings[middle].index < index) first = middle + 1u;
        else end = middle;
    }
    const unsigned int gaps = first && !rows->headings[0].index ? first - 1u : first;
    return (float)index * rows->pitch + first * (rows->heading_height - rows->pitch) +
        gaps * rows->group_gap;
}

/* The body's screen of a row of a page, where it counts screens as its own
 * menu does (X-E5: stock's eight-row screens): 1 and `screen`; 0 where the
 * page's rows page by what fits. */
__attribute__((weak))
int Focalized_rowScreen(FM_MenuId page, FM_MenuId row, unsigned int *screen)
{
    (void)page;
    (void)row;
    (void)screen;
    return 0;
}

/* A page of the list starts where the body's screen changes. */
static int Focalized_MenuRows_pageBreak(const void *context, uint32_t index)
{
    struct menu_rows *rows = (void *)context;
    struct menu_row before, row;
    unsigned int was = 0, is = 0;
#ifndef __arm__
    if (rows->breaks_known && index < MENU_FOCUS_ROWS && (int)index < rows->count &&
        rows->revision == FM_Menu_revision())
        return (rows->screen_breaks[index / 32] >> (index % 32)) & 1u;
#endif
    if (!index || !Focalized_MenuRows_at(rows, (int)index - 1, &before) ||
        !Focalized_rowScreen(rows->props.page.id, before.id, &was) ||
        !Focalized_MenuRows_at(rows, (int)index, &row) ||
        !Focalized_rowScreen(rows->props.page.id, row.id, &is))
        return 0;
    return is != was;
}

/* Whether the page's rows page by the body's screens. */
static int Focalized_MenuRows_screens(struct menu_rows *rows)
{
    struct menu_row first;
    unsigned int screen;
    return rows->count > 0 && Focalized_MenuRows_at(rows, 0, &first) &&
        Focalized_rowScreen(rows->props.page.id, first.id, &screen);
}

/* Previews and host checks without a body's input profile scroll. */
__attribute__((weak)) const struct Focal_ListPaging *Focalized_inputListPaging(void)
{
    return 0;
}

__attribute__((weak))
int Focalized_groupedEditorDisclosure(const struct FM_MenuNode *node)
{
    (void)node;
    return 0;
}

static void Focalized_MenuRows_highlight(const void *context, uint32_t cell,
                                         enum Focal_LazyRowFocus focus)
{
    const struct menu_rows *rows = context;
    const struct Focal_Theme *theme = Focal_theme();
    const int active = focus == FOCAL_LAZY_ROW_ACTIVE;
    const float opacity = focus == FOCAL_LAZY_ROW_UNSELECTED ? 0.0f : active ? 1.0f :
        rows->props.rail_focused ? theme->rail_rows_opacity : theme->focus_unfocused_opacity;
    /* Accent stripes mark the root's rows only; pushed pages show focus alone. */
    const int stripe = active && !rows->props.full_page;
    Focal_GroupRow_highlight(Focal_LazyList_highlightID(cell), opacity, stripe);
}

/* The focused row's ink over the theme's focus bar while the rows have
 * focus (the theme's focus_ink: a stock menu with a light bar draws that
 * row dark); alpha 0 keeps the row's own ink. */
static Clay_Color Focalized_MenuRows_ink(const struct menu_rows *rows, uint32_t index)
{
    const struct Focal_Theme *theme = Focal_theme();
    return theme->focus_ink.a && (int)index == rows->focused_index && !rows->props.rail_focused ?
        theme->focus_ink : (Clay_Color){0};
}

static void Focalized_MenuRows_standardCell(const struct Focal_LazyRow *cell, const struct menu_row *row)
{
    const struct menu_rows *rows = cell->context;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupedMenuStyle *style = &theme->grouped_menu;
    struct Focal_GroupStyle group = rows->props.grouped ? style->group : theme->group;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* The X-T20's list runs from the rail to the screen's edge: its own
     * screen gives rows no card margin. */
    group.margin = 0;
#endif
    if (row->heading) {
        if (rows->props.page.accent == FOCAL_ACCENT_MY_MENU) {
            group.section_size = 18;
            group.section_padding_top = (cell->index ? rows->group_gap : 4) + 3;
            group.section_padding_bottom = 3;
        } else {
            group.section_padding_top += cell->index ? group.group_gap : style->first_heading_inset;
        }
        /* A theme with a band behind its headings; the others need no element for it. */
        if (style->heading_background.a) {
            CLAY(FOCAL_ID("heading-band"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .backgroundColor = style->heading_background,
            }) {
                FOCAL_SECTION("heading", .style = &group, .color = style->heading, .title = row->node.label.utf8);
            }
        } else FOCAL_SECTION("heading", .style = &group, .color = style->heading, .title = row->node.label.utf8);
        return;
    }
    const struct Focal_Row *content = &rows->scratch;
    group.row_height = (unsigned short)cell->height;
    FOCAL_GROUP("card", .style = &group, .fragment = 1) {
        FOCAL_GROUP_ROW("row", .style = &group, .label = content->label.utf8,
            .menu_row = content, .page_row = rows->props.full_page,
            .disabled = content->disabled,
            .opens = Focalized_groupedEditorDisclosure(&row->node),
            .highlight = Focal_LazyList_highlightID(Focal_LazyList_cellID(rows->list, cell->index)),
            .accent = rows->props.page.accent, .disclosure = style->disclosure,
            .ink = Focalized_MenuRows_ink(rows, cell->index));
    }
}

static void Focalized_MenuRows_cell(const void *props)
{
    const struct Focal_LazyRow *cell = props;
    struct menu_rows *rows = (void *)cell->context;
    struct menu_row row;
    FM_MenuViewFunction *view;
    if (!Focalized_MenuRows_at(rows, (int)cell->index, &row)) return;
    view = row.heading ? 0 : FM_MenuView_function(row.node.item_view);
    CLAY(FOCAL_ID("cell"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .interactive = !row.heading,
    }) {
        if (view) {
            const bool focused = (int)cell->index == rows->focused_index;
            view(&(struct FM_MenuView){row.id, &row.node, focused,
                                       focused && !rows->props.full_page});
        } else {
            Focalized_MenuRows_standardCell(cell, &row);
        }
#ifdef FM_MENU_my_menu
        if (!row.heading && FM_Id_number(row.id) != FM_MENU_my_menu__rows &&
            Focalized_myMenuPinned(row.id)) {
            const struct Focal_Theme *theme = Focal_theme();
            const unsigned int size = 2u * theme->focus_stripe_width;
            CLAY(FOCAL_ID("pin-dot"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
                .backgroundColor = row.node.status == FM_MenuStatus_DISABLED ?
                    theme->pin_dot_dimmed : theme->accent_my_menu,
                .cornerRadius = CLAY_CORNER_RADIUS(size / 2),
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 5,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                     .parent = CLAY_ATTACH_POINT_LEFT_CENTER},
                    .offset = {theme->focus_stripe_width * 2.5f, 0}},
            }) {}
        }
#endif
        if (rows->props.focused_row_accessory && (int)cell->index == rows->focused_index)
            rows->props.focused_row_accessory();
    }
}

/* A cell is laid out again when what its row shows changes. */
static uint32_t Focalized_MenuRows_key(const void *context, uint32_t index)
{
    struct menu_rows *rows = (void *)context;
    struct menu_row row;
    struct Focal_Row *shown = &rows->scratch;
    uint32_t content;
    if (!Focalized_MenuRows_at(rows, (int)index, &row)) return 0;
    if (!row.heading && row.node.item_view) {
        content = Focal_LayerLayout_propsHash(&row.node, sizeof row.node) ^
            ((int)index == rows->focused_index);
    } else {
        Focalized_MenuRows_fill(&row, shown);
        /* The arrow only on the focused row: the cell is laid out again when
         * the focus comes or goes, as its key holds the arrow. */
        if (shown->opens && (int)index != rows->focused_index && Focalized_rowArrowOnFocusOnly())
            shown->opens = 0;
        if (Focalized_rowHeld.read)
            Focalized_MenuObservation_rowValue((int)index, row.id, Focalized_rowHeld.current,
                                               Focalized_rowHeld.toggle);
        {
            const size_t length = strlen(shown->value.utf8);
            const unsigned int place = index % MENU_ROWS_SHOWN;
            rows->shown[place].id = row.id;
            rows->shown[place].known = length < sizeof rows->shown[place].value;
            if (rows->shown[place].known)
                memcpy(rows->shown[place].value, shown->value.utf8, length + 1u);
        }
        if ((int)index == rows->focused_index)
            Focalized_MenuObservation_focusedText(shown->label.utf8, shown->value.utf8);
        content = Focal_LayerLayout_propsHash(shown, sizeof *shown);
    }
    if (rows->props.focused_row_accessory && (int)index == rows->focused_index)
        content = Focal_childID(content, 1u);
    /* The focused row's ink is part of what it shows. */
    if (Focalized_MenuRows_ink(rows, index).a) content = Focal_childID(content, 3u);
#ifdef FM_MENU_my_menu
    if (!row.heading && FM_Id_number(row.id) != FM_MENU_my_menu__rows &&
        Focalized_myMenuPinned(row.id))
        content = Focal_childID(content, 2u);
#endif
    return Focal_childID(Focal_childID(rows->scope, row.id), content);
}

/* What a tab's rows' keys read besides each row: the tree's revision, the
 * page's look and, for rows drawn by an item view, which row has focus.
 * A pushed page reads stock's values on each frame it is laid out: 0. */
static uint32_t Focalized_MenuRows_revision(const struct menu_rows *rows)
{
    if (rows->props.full_page) return 0;
    const uint32_t parts[] = {
        rows->revision, rows->props.page.id, (uint32_t)rows->count,
        rows->has_views || Focalized_rowArrowOnFocusOnly() ? (uint32_t)rows->focused_index : 0u,
        rows->props.page.accent, rows->props.grouped,
        rows->heading_count, (uint32_t)(rows->pitch * 8.0f),
    };
    return Focal_LayerLayout_propsHash(parts, sizeof parts) | 1u;
}

static int Focalized_MenuRows_canFocus(const void *context, uint32_t index)
{
    struct menu_rows *rows = (void *)context;
    struct menu_row row;
    if (rows->props.preview) return 0;
    /* The walk that counted the rows recorded which take focus: paging asks
     * many rows across the page, and reading each again walks the tree. */
    if (index < MENU_FOCUS_ROWS && (int)index < rows->count && rows->revision == FM_Menu_revision())
        return (rows->focusable_rows[index / 32] >> (index % 32)) & 1u;
    return Focalized_MenuRows_at(rows, (int)index, &row) && Focalized_MenuRows_focusable(&row);
}

static void Focalized_MenuRows_selected(void *context, uint32_t index)
{
    struct menu_rows *rows = context;
    struct menu_row row;
    if (Focalized_MenuRows_at(rows, (int)index, &row))
        Focalized_MenuRows_activate(rows, &row, Focal_LazyList_cellID(rows->list, index));
}

static void Focalized_MenuRows_focused(void *context, uint32_t index)
{
    struct menu_rows *rows = context;
    struct menu_row row;
    if (!Focalized_MenuRows_at(rows, (int)index, &row)) return;
    rows->focused = row.id;
    rows->focused_index = (int)index;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    Focalized_nativeMenuFollow(row.id, index);
#endif
    Focalized_MenuRows_report(rows);
    Focalized_MenuRows_follow(rows, 0);
    /* An item view draws its own focused state, and an arrow only on the
     * focused row follows the focus. */
    if (rows->has_views || Focalized_rowArrowOnFocusOnly()) Focal_relayout(rows);
}

/* The rows on screen changed. */
static void Focalized_MenuRows_window(void *context, const struct Focal_LazyRows *shown)
{
    struct menu_rows *rows = context;
    rows->window = *shown;
    rows->window_known = 1;
    /* The page settles where the scroll is headed: a reveal in flight is
     * part of the same shown page, not a different one. */
    Focalized_MenuObservation_window((int)shown->resting_first,
                                     (int)(shown->resting_end - shown->resting_first));
    Focalized_MenuRows_follow(rows, shown->panned);
}

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* Stepping from a part whose rows cannot take focus (for example FLASH
 * SETTING in movie mode) continues from the part's boundary instead of
 * asking the list to step from FOCAL_LAZY_NO_FOCUS. */
static int Focalized_MenuRows_stepFromNone(struct menu_rows *rows, int direction, int steps)
{
    struct menu_row row;
    int start, found = -1, remaining = steps > 0 ? steps : 1;
    if (!rows->section_set || rows->section_page != rows->props.page.id || rows->count <= 0)
        return 0;
    start = direction > 0 ? rows->section_end : rows->section_first - 1;
    while (remaining-- > 0) {
        int index = start, next = -1;
        for (int tried = 0; tried < rows->count; ++tried) {
            if (index < 0) index = rows->count - 1;
            else if (index >= rows->count) index = 0;
            if (Focalized_MenuRows_at(rows, index, &row) && Focalized_MenuRows_focusable(&row)) {
                next = index;
                break;
            }
            index += direction;
        }
        if (next < 0) break;
        found = next;
        start = next + direction;
    }
    if (found < 0 || !Focalized_MenuRows_at(rows, found, &row)) return 0;
    rows->focused_index = found;
    rows->focused = row.id;
    rows->focus = (struct Focal_FocusRequest){
        .index = (uint32_t)found,
        .serial = Focal_FocusRequest_nextSerial(),
    };
    Focalized_MenuRows_report(rows);
    Focal_relayout(rows);
    return 1;
}
#endif

/* RIGHT opens a row that leads somewhere. */
static int Focalized_MenuRows_input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct menu_rows *rows = context;
    struct menu_row row;
    (void)layer;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    if (rows->focused_index < 0 &&
        ((event->kind == FOCAL_MOVE &&
          (event->direction == FOCAL_UP || event->direction == FOCAL_DOWN)) ||
         (event->kind == FOCAL_ADJUST && event->amount != 0))) {
        const int direction = event->kind == FOCAL_ADJUST ?
            (event->amount < 0 ? -1 : 1) : (event->direction == FOCAL_UP ? -1 : 1);
        const int steps = event->kind == FOCAL_ADJUST ?
            (event->amount < 0 ? -event->amount : event->amount) : 1;
        return Focalized_MenuRows_stepFromNone(rows, direction, steps);
    }
#endif
    if (event->kind != FOCAL_MOVE || event->direction != FOCAL_RIGHT ||
        !Focalized_MenuRows_at(rows, rows->focused_index, &row)) return 0;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* Section commands can open a stock screen or apply a value in place.
     * RIGHT is reserved for the rows that open a screen. */
    if (rows->props.full_page && row.node.kind == FM_MenuKind_COMMAND &&
        !row.node.opens) return 0;
#endif
    /* Stock runs a row's own activate for MENU/OK and RIGHT alike: a
     * command's screen opens from either key, as does every row the body's
     * menus draw with an arrow. */
    if (row.node.kind != FM_MenuKind_COMMAND && !Focalized_MenuRows_opens(&row) &&
        Focalized_rowDisclosure(row.id) != 1) return 0;
    Focalized_MenuRows_activate(rows, &row,
                                Focal_LazyList_cellID(rows->list, (uint32_t)rows->focused_index));
    return 1;
}

/* ---- Slots: a page's own layout ---------------------------------------- */

static Clay_ElementId Focalized_MenuRows_slotID(const struct menu_rows *rows, FM_MenuId id)
{
    return Focal_idIndexed(rows->scope, CLAY_STRING("menu-slot"), id);
}

/* The row a slot shows, by its element. */
static int Focalized_MenuRows_slotRow(struct menu_rows *rows, uint32_t member,
                                      struct menu_row *out, int *index)
{
    for (*index = 0; Focalized_MenuRows_at(rows, *index, out); ++*index)
        if (!out->heading && Focalized_MenuRows_slotID(rows, out->id).id == member) return 1;
    return 0;
}

static void Focalized_MenuRows_slotFocused(void *context, uint32_t member)
{
    struct menu_rows *rows = context;
    struct menu_row row;
    int index;
    if (!member || !Focalized_MenuRows_slotRow(rows, member, &row, &index) ||
        row.id == rows->focused) return;
    rows->focused = row.id;
    rows->focused_index = index;
    Focalized_MenuRows_report(rows);
    Focal_relayout(rows);
}

static int Focalized_MenuRows_slotActivate(struct menu_rows *rows, uint32_t member,
                                           int opens_only)
{
    struct menu_row row;
    Clay_BoundingBox box;
    int index;
    if (!Focalized_MenuRows_slotRow(rows, member, &row, &index) ||
        (opens_only && !Focalized_MenuRows_opens(&row))) return 0;
    /* A slot is an element, with no layer for a window to follow: a value's
     * own window is given the slot's box instead. */
    if (Focalized_MenuStack_valueHasWindow(&row.node) &&
        Focal_FocusGroup_memberBounds(rows->slots, member, &box))
        Focalized_MenuStack_openingSlot(
            &(struct FM_MenuRect){box.x, box.y, box.width, box.height});
    Focalized_MenuRows_activate(rows, &row, 0);
    return 1;
}

static void Focalized_MenuRows_slotSelected(void *context, uint32_t member)
{
    (void)Focalized_MenuRows_slotActivate(context, member, 0);
}

/* A single-column page enters a submenu with RIGHT, like a standard list.
 * Grids keep RIGHT for moving between cells. */
static int Focalized_MenuRows_slotInput(void *context, uint32_t member,
                                       const struct Focal_Event *event)
{
    struct menu_rows *rows = context;
    return rows->columns < 2 && event->kind == FOCAL_MOVE &&
        event->direction == FOCAL_RIGHT &&
        Focalized_MenuRows_slotActivate(rows, member, 1);
}

/* The moves the focus group leaves at its edges. A grid's rows read on into
 * each other: the group's own move stops at the end of a row, so the page
 * takes that move to the next row's slot. */
static int Focalized_MenuRows_slotMove(void *context, uint16_t layer,
                                       const struct Focal_Event *event)
{
    struct menu_rows *rows = context;
    struct menu_row row;
    int index;
    (void)layer;
    if (event->kind != FOCAL_MOVE || rows->focused_index < 0) return 0;
    if (rows->columns < 2) {
        /* One column reads as the list does: a move past its last row goes
         * to its first, and past its first to its last. */
        const int step = event->direction == FOCAL_DOWN ? 1 :
            event->direction == FOCAL_UP ? -1 : 0;
        if (!step) return 0;
        for (index = rows->focused_index + step;
             index >= 0 && Focalized_MenuRows_at(rows, index, &row); index += step)
            if (!row.heading && Focalized_MenuRows_focusable(&row)) return 0;
        for (index = step > 0 ? 0 : rows->count - 1; index != rows->focused_index;
             index += step)
            if (Focalized_MenuRows_at(rows, index, &row) && !row.heading &&
                Focalized_MenuRows_focusable(&row)) break;
        if (index == rows->focused_index) return 0;
        rows->focused = row.id;
        rows->focused_index = index;
        Focal_focus(rows->slots, Focalized_MenuRows_slotID(rows, row.id).id);
        Focalized_MenuRows_report(rows);
        Focal_relayout(rows);
        return 1;
    }
    if (event->direction == FOCAL_RIGHT &&
        (rows->focused_index + 1) % (int)rows->columns == 0)
        index = rows->focused_index + 1;
    else if (event->direction == FOCAL_LEFT &&
             rows->focused_index % (int)rows->columns == 0)
        index = rows->focused_index - 1;
    else
        return 0;
    if (index < 0 || !Focalized_MenuRows_at(rows, index, &row) || row.heading ||
        !Focalized_MenuRows_focusable(&row)) return 0;
    rows->focused = row.id;
    rows->focused_index = index;
    Focal_focus(rows->slots, Focalized_MenuRows_slotID(rows, row.id).id);
    Focalized_MenuRows_report(rows);
    Focal_relayout(rows);
    return 1;
}

/* A page's view, or a group's, places each child with this. The child is
 * drawn there with its own item view or as a standard row; a group without
 * a view is its heading and a slot for each of its children. */
#ifdef FM_XPP_NATIVE_FOCAL_MENU
/* The declared Setup frontend owns these view callbacks when it is linked. */
__attribute__((weak))
#endif
void FM_Menu_slot(FM_MenuId child)
{
    struct menu_rows *rows = Focalized_slotRows;
    struct menu_row row = {.id = child};
    FM_MenuViewFunction *view;
    int index;
    if (!rows || FM_Menu_readRow((struct FM_MenuRef){child, rows->revision},
                                &row.node) != FM_MenuRead_OK ||
        row.node.status == FM_MenuStatus_HIDDEN) return;
    if (Focalized_editorDeclaredView) Focalized_editorDeclaredView(&row.node);
    view = FM_MenuView_function(row.node.item_view);
    if (row.node.kind == FM_MenuKind_GROUP) {
        if (view) {
            view(&(struct FM_MenuView){child, &row.node, false});
            return;
        }
        if (!Focalized_MenuRows_hasChildren(&row.node, 1, rows->revision)) return;
        FOCAL_KEYED(child) {
            if (row.node.label.utf8[0])
                FOCAL_SECTION("heading", .title = row.node.label.utf8);
            FOCAL_GROUP("rows") {
                for (index = 0; index < row.node.child_count; ++index) {
                    struct FM_MenuNode node;
                    if (FM_Menu_readChild((struct FM_MenuRef){row.node.id, rows->revision},
                                          index, &node) == FM_MenuRead_OK)
                        FM_Menu_slot(node.id);
                }
            }
        }
        return;
    }
    /* The focused slot can change what it shows with focus still on it. */
    if (child == rows->focused)
        Focalized_MenuObservation_focusedText(row.node.label.utf8, row.node.value.utf8);
    /* Hosted rows draw focus in their own content. */
    CLAY(Focalized_MenuRows_slotID(rows, child), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                              view ? CLAY_SIZING_FIT(0) : CLAY_SIZING_FIXED(rows->pitch)}},
        .focusable = Focalized_MenuRows_focusable(&row),
        .interactive = true,
    }) {
        /* Each slot's content is its own instance. */
        FOCAL_KEYED(child) {
            if (view) {
                view(&(struct FM_MenuView){child, &row.node, child == rows->focused,
                                           child == rows->focused && !rows->props.full_page});
            } else {
                Focalized_MenuRows_fill(&row, &rows->scratch);
                struct Focal_GroupStyle style = Focal_theme()->group;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
                style.margin = 0;
#endif
                style.row_height = (unsigned short)rows->pitch;
                FOCAL_GROUP_ROW("row", .style = &style, .menu_row = &rows->scratch,
                    .page_row = 1, .focused = child == rows->focused,
                    .unstriped = rows->props.full_page, .accent = rows->props.page.accent,
                    .ink = child == rows->focused ? Focal_theme()->focus_ink : (Clay_Color){0});
            }
        }
    }
}

void FM_Menu_columns(unsigned int columns)
{
    Focalized_viewColumns = columns;
}

#ifdef FM_XPP_NATIVE_FOCAL_MENU
/* The declared Setup frontend owns these view callbacks when it is linked. */
__attribute__((weak))
#endif
FM_MenuId FM_Menu_focusedSlot(void)
{
    return Focalized_slotRows ? Focalized_slotRows->focused : FM_MENU_NONE;
}

/* ---- The component ------------------------------------------------------ */

/* Divide the list's laid-out height equally, snapping each cut to the
 * next row, or start each part at its group's heading. The same boundaries
 * drive rail selection and focus tracking. */
static void Focalized_MenuRows_sections(struct menu_rows *rows, int *first, int *end)
{
    const struct MenuRowsProps *props = &rows->props;
    const unsigned int parts = props->section_parts;
    int boundaries[FOCAL_TABS + 1] = {0};
    const float total = Focalized_MenuRows_offset(rows, (uint32_t)rows->count);
    boundaries[parts] = rows->count;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    /* A part whose group shows no heading (none of its rows is listed) starts where the next does. */
    for (unsigned int part = parts; props->section_groups && part-- > 0;) {
        boundaries[part] = boundaries[part + 1u];
        for (unsigned int heading = 0; heading < rows->heading_count; ++heading)
            if (rows->headings[heading].id == props->section_groups[part]) {
                boundaries[part] = rows->headings[heading].index;
                break;
            }
    }
    for (unsigned int part = 1; !props->section_groups && part < parts; ++part) {
#else
    for (unsigned int part = 1; part < parts; ++part) {
#endif
        const float cut = total * part / parts;
        int first = boundaries[part - 1u], end = rows->count;
        while (first < end) {
            const int middle = first + (end - first) / 2;
            if (Focalized_MenuRows_offset(rows, (uint32_t)middle) < cut)
                first = middle + 1;
            else
                end = middle;
        }
        boundaries[part] = first;
    }
    *first = boundaries[props->section_part];
    *end = boundaries[props->section_part + 1u];
    props->section_rows(props->page.context, boundaries, parts);
}

/* Another task can publish the tree during a read (a mod's work reporting
 * a change): a CHANGED read is read again in the new revision, as
 * Focalized_resolveNode reads again. */
static int Focalized_MenuRows_readPage(FM_MenuId page, FM_MenuRevision *revision,
                                      struct FM_MenuNode *node)
{
    enum FM_MenuRead read = FM_MenuRead_CHANGED;
    for (int tries = 0; tries < 4 && read == FM_MenuRead_CHANGED; ++tries) {
        *revision = FM_Menu_revision();
        read = FM_Menu_readNode((struct FM_MenuRef){page, *revision}, node);
    }
    return read == FM_MenuRead_OK;
}

void MenuRows(struct MenuRowsProps props)
{
    FOCAL_COMPONENT(MenuRows) {
        struct menu_rows *rows = FOCAL_STATE(struct menu_rows);
        struct FM_MenuNode node;
        if (!rows) return;
        if (!rows->opened) {
#ifdef FM_XPP_NATIVE_FOCAL_MENU
            /* A tab's rows and a stock-driven list (follow_page_focus) open
             * at the body's own page top and keep that window. A pushed page
             * of the Focal stack has its own content; the stock list keeps its
             * window beneath it, so opening at that row would cut the page's
             * first row off. */
            /* A grouped arrangement inserts headings between native row
             * indices. Its focus request can reveal the opening row using
             * the actual layout offsets. */
            rows->initial_top = props.grouped || (props.full_page && !props.follow_page_focus) ?
                0u : Focalized_nativeMenuTop();
            rows->initial_scroll = rows->initial_top != 0;
#endif
            rows->focused = props.page.focused;
            rows->focused_index = -1;
            /* A page shown again with its focused row named has met the
             * rail's request already. */
            if (props.page.focused != FM_MENU_NONE) rows->section_serial = props.section_serial;
        }
        const int focus_changed = props.follow_page_focus && rows->focused != props.page.focused;
        /* Focus coming back from the rail: the stack was told only the page
         * the rail chose, so it learns the focused row again here. */
        const int rail_left = rows->opened && rows->props.rail_focused && !props.rail_focused;
        if (props.follow_page_focus) rows->focused = props.page.focused;
        rows->props = props;
        FM_MenuRevision revision;
        if (!Focalized_MenuRows_readPage(props.page.id, &revision, &node)) return;
        const struct Focal_Theme *theme = Focal_theme();
        Clay_SizingAxis view_height = CLAY_SIZING_GROW(0);
        const struct Focal_ScrollViewStyle scroll_style = {
            .indicator_width = theme->scrollbar_width,
            .indicator_inset = theme->scrollbar_inset,
            .indicator_min_length = theme->scrollbar_min_length,
            .indicator_color = theme->scrollbar_color,
            .focus_margin = REVEAL_GAP,
            /* Pages show where they are: the bar stays. */
            .indicator_persistent = Focalized_inputListPaging() != 0,
        };
        FM_MenuViewFunction *view = FM_MenuView_function(node.detail_view);
        const Clay_ElementId scroll = FOCAL_ID("scroll");
        rows->scope = Focal_scopeID();
        rows->heading_height = theme->grouped_menu.heading_height ?
            theme->grouped_menu.heading_height : theme->group.row_height;
        rows->group_gap = Focalized_groupedHeadingGap(&theme->grouped_menu);
        if (props.page.accent == FOCAL_ACCENT_MY_MENU) {
            rows->heading_height = 28;
            rows->group_gap = 6;
        }
        if (props.grouped) {
            rows->pitch = Focalized_groupedMenuPitch(theme, Focal_screenSize().height);
        } else {
            /* A tab's rows leave the theme's footer band (MenuTabsPage) out
             * of their pitch. */
            rows->pitch = Focal_Row_height(theme, Focal_screenSize().height -
                                                      (props.full_page ? 0.0f : (float)theme->menu_footer_height));
        }
        rows->list = FOCAL_ID("rows").id;
        rows->slots = FOCAL_ID("slots").id;
        rows->scroll = scroll.id;
        if (props.target) *props.target = view ? rows->slots : rows->list;
        /* Glyph arrivals and focus movement may lay out the same grouped
         * page or tab again. Only a tree change or a different reported page
         * requires a new walk of every row and hidden child. */
        if ((!props.grouped && props.full_page) || !rows->opened || focus_changed || props.section_opened ||
            rows->revision != revision ||
            !Focalized_MenuObservation_hasRows(props.page.id, rows->list))
            Focalized_MenuRows_settle(rows, revision);
        /* A tree published during the walk is walked again: leaving the
         * pass would leave the scroll view undeclared, and its offset would
         * go with its record. */
        for (int tries = 0; tries < 4 && revision != FM_Menu_revision(); ++tries) {
            if (!Focalized_MenuRows_readPage(props.page.id, &revision, &node)) return;
            view = FM_MenuView_function(node.detail_view);
            if (props.target) *props.target = view ? rows->slots : rows->list;
            Focalized_MenuRows_settle(rows, revision);
        }
        if (revision != FM_Menu_revision()) return;
        int section_first = props.section_first, section_end = props.section_end;
        if (props.section_rows && props.section_parts && props.section_parts <= FOCAL_TABS &&
            props.section_part < props.section_parts)
            Focalized_MenuRows_sections(rows, &section_first, &section_end);
        if (props.section_serial != rows->section_serial) {
            rows->section_serial = props.section_serial;
            Focalized_MenuRows_showSection(rows, section_first, section_end);
        } else if (!rows->opened) {
            Focalized_MenuRows_follow(rows, 0);
        }
        if (rail_left) Focalized_MenuRows_report(rows);
        rows->opened = 1;
        FOCAL_SCROLL_VIEW(scroll, &scroll_style,
                          .sizing = {CLAY_SIZING_GROW(0), view_height}) {
#ifdef FM_XPP_NATIVE_FOCAL_MENU
            if (rows->initial_scroll) {
                struct Focal_ScrollView *scroll_view = Focal_ScrollView_current();
                if (scroll_view && scroll_view->started) {
                    Focal_ScrollView_scrollTo(scroll_view, rows->initial_top * rows->pitch,
                                              1, (uint32_t)Focal_nowMs());
                    rows->initial_scroll = 0;
                } else {
                    Focal_waitForLayout();
                }
            }
#endif
            if (view) {
                /* The page's own view places a slot for each child, and
                 * focus moves between the slots by their positions. */
                const struct Focal_FocusGroupProps group = {
                    .preferred = rows->focused == FM_MENU_NONE ? 0 :
                        Focalized_MenuRows_slotID(rows, rows->focused).id,
                    .on_focus = Focalized_MenuRows_slotFocused,
                    .on_select = Focalized_MenuRows_slotSelected,
                    .on_event = Focalized_MenuRows_slotInput,
                    .context = rows,
                };
                FOCAL_LAYER(FOCAL_ID("slots-host"),
                            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}) {
                    FOCAL_FOCUS_GROUP(((Clay_ElementId){.id = rows->slots}), &group,
                                      .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                      .layoutDirection = CLAY_TOP_TO_BOTTOM) {
                        Focalized_viewColumns = 0;
                        Focalized_slotRows = rows;
                        view(&(struct FM_MenuView){node.id, &node, false});
                        Focalized_slotRows = 0;
                        rows->columns = Focalized_viewColumns;
                        Focalized_MenuObservation_columns(rows->columns);
                    }
                }
                Focal_own(FOCAL_ID("slots-host").id, Focalized_MenuRows_slotMove, 0, 0, rows);
                /* The slots take focus when nothing has it, as a list does,
                 * and follow the row the walk settled on. */
                if ((!Focal_focusedLayer() || Focal_focusedLayer() == rows->slots) &&
                    rows->focused != FM_MENU_NONE)
                    Focal_focus(rows->slots,
                                Focalized_MenuRows_slotID(rows, rows->focused).id);
            } else {
                Focalized_MenuObservation_columns(0);
                (void)Focal_LazyList(((Clay_ElementId){.id = rows->list}),
                    &(struct Focal_LazyListProps){
                        .count = (uint32_t)rows->count,
                        .row_length = Focalized_MenuRows_pitch,
                        .row_offset = rows->heading_count ? Focalized_MenuRows_offset : 0,
                        .reveal_first = rows->heading_count ? Focalized_MenuRows_revealFirst : 0,
                        .row_focus = Focalized_MenuRows_highlight,
                        .row = Focalized_MenuRows_cell,
                        .row_key = Focalized_MenuRows_key,
                        .revision = Focalized_MenuRows_revision(rows),
                        .can_focus = Focalized_MenuRows_canFocus,
                        .on_select = Focalized_MenuRows_selected,
                        .on_focus = Focalized_MenuRows_focused,
                        .on_rows = Focalized_MenuRows_window,
                        .event_first = Focalized_MenuRows_input,
                        .context = rows,
                        .focus_margin = (float)theme->key_reveal_margin,
                        .wraps = 1,
                        .keys_resume_on_screen = 1,
                        .paging = Focalized_inputListPaging(),
                        .page_break = Focalized_inputListPaging() && Focalized_MenuRows_screens(rows) ?
                            Focalized_MenuRows_pageBreak : 0,
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
                        .no_prefetch = (props.rail_focused && !props.rail_scrolls) || props.page.no_prefetch,
                        .no_step_from_none = props.page.no_step_from_none,
#endif
                        .focus = rows->focus,
                    });
            }
        }
    }
}
