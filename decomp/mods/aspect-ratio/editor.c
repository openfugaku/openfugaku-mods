/* EDIT ASPECT RATIOS: one computed list. A preset's row turns it on or off, and a custom ratio's
 * opens a page of three rows (ENABLED, EDIT RATIO, DELETE) computed by the same functions. ADD
 * RATIO is the one declared row after the list.
 *
 * Handles (the mod's own, below 0x10000): a ratio's row is its place plus one; the three rows of
 * a custom ratio's page are a range of their own, carrying the ratio's place and the row's. */
#include "fm_action_declare.h"
#include "fm_aspect_choice.h"
#include "fm_menu_declare.h"
#include "fm_menu_events.h"
#include "fm_picture_abilities.h"
#include "fm_stock_check_box.h"
#include "fm_text_entry.h"
#include "shape_aspect.h"
#include <string.h>

#if FM_ASPECT_CHOICE_MENU && FM_ASPECT_CHOICE_EDITABLE
#ifdef FM_XT20_STOCK_MENU
#define ENABLED_TEXT "[x]"
#define DISABLED_TEXT "[ ]"
#else
#define ENABLED_TEXT "ON"
#define DISABLED_TEXT "OFF"
#endif

/* The camera follows a changed catalog, and menus list its rows again. */
static void edited(image_aspect_ratio_t previous)
{
    FM_AspectChoice_catalogEdited(previous);
    FM_MenuChanged_emit();
}

/* One keyboard session, on the UI task. A ratio of 0:0 adds one. */
static image_aspect_ratio_t editing_ratio;

static int ratio_entry_parse(const char *text, image_aspect_ratio_t *ratio)
{
    return text && image_aspect_ratio_parse(text, ratio);
}

static int ratio_entry_valid(const char *text)
{
    image_aspect_ratio_t ratio;
    return ratio_entry_parse(text, &ratio) && shape_aspect_ratio_can_edit(editing_ratio, ratio);
}

static void ratio_entry_done(const char *text)
{
    image_aspect_ratio_t ratio;
    if (!ratio_entry_parse(text, &ratio)) return;
    const image_aspect_ratio_t previous = FM_AspectChoice_current();
    if (shape_aspect_ratio_edit(editing_ratio, ratio)) edited(previous);
}

static void ratio_entry_open(image_aspect_ratio_t ratio)
{
    char initial[12];
    editing_ratio = ratio;
    image_aspect_ratio_format(ratio, initial);
    (void)FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = ratio.width ? "EDIT RATIO" : "ADD RATIO",
        .charset = FM_TEXT_ENTRY_CHARSET_RATIO,
        .initial = initial, .maximum = sizeof initial - 1,
        .validate = ratio_entry_valid, .done = ratio_entry_done,
    });
}

/* The handles the tree knows the editor's computed rows by. */
enum {
    RATIO_ROW_FIRST = 1,            /* a ratio's place plus one */
    PAGE_ROW_FIRST = 0x100,         /* a custom ratio's page: 4 per ratio */
    PAGE_ROW_STRIDE = 4,
    PAGE_ROW_COUNT = 3,
    PAGE_ROW_ENABLED = 0, PAGE_ROW_EDIT_RATIO = 1, PAGE_ROW_DELETE = 2
};
#define RATIO_ROW(place) ((uint32_t)(place) + RATIO_ROW_FIRST)
#define PAGE_ROW(place, row) (PAGE_ROW_FIRST + ((uint32_t)(place) + 1) * PAGE_ROW_STRIDE + (uint32_t)(row))
#define PAGE_ROW_IS(item) ((item) >= PAGE_ROW_FIRST)

/* The ratio's place in the catalog a handle stands for. */
static unsigned int row_place(uint32_t item)
{
    unsigned int place;
    if (item < RATIO_ROW_FIRST) return SHAPE_ASPECT_RATIO_CAPACITY;
    if (!PAGE_ROW_IS(item)) return (unsigned int)item - RATIO_ROW_FIRST;
    place = (unsigned int)(item - PAGE_ROW_FIRST) / PAGE_ROW_STRIDE;
    return place ? place - 1u : SHAPE_ASPECT_RATIO_CAPACITY;
}

/* Which row of a custom ratio's page a handle stands for. */
static unsigned int page_row(uint32_t item)
{
    return (unsigned int)(item - PAGE_ROW_FIRST) % PAGE_ROW_STRIDE;
}

static int listed(unsigned int place)
{
    return place < shape_aspect_ratio_count(0);
}

static void toggle_ratio(image_aspect_ratio_t ratio)
{
    const image_aspect_ratio_t previous = FM_AspectChoice_current();
    if (shape_aspect_ratio_enable(ratio, !shape_aspect_ratio_enabled(ratio))) edited(previous);
}

/* 0 when the catalog refused the deletion. */
static int delete_ratio(image_aspect_ratio_t ratio)
{
    const image_aspect_ratio_t previous = FM_AspectChoice_current();
    if (!shape_aspect_ratio_delete(ratio)) return 0;
    edited(previous);
    return 1;
}

static image_aspect_ratio_t ratio_at(unsigned int place)
{
    return shape_aspect_ratio_at(place, 0);
}

/* A node's text: as much of `text` as fits, ending on a whole character. */
static void node_text(struct FM_Text *out, const char *text)
{
    unsigned int length = 0, index;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    for (index = 0; index < length; ++index) out->utf8[index] = text[index];
    out->utf8[length] = 0;
    out->resource = 0;
}

/* The declared commands the rows act through, by name because the tree asks for a row's action by
 * id. An id stays the same once found. */
enum { ROW_TOGGLE, ROW_EDIT, ROW_DELETE, ROW_COMMANDS };
static FM_ActionId command(unsigned int which)
{
    static const char *const names[ROW_COMMANDS] = {
        "aspect_ratio_toggle", "aspect_ratio_edit", "aspect_ratio_delete"
    };
    static FM_ActionId ids[ROW_COMMANDS];
    if (!ids[which]) {
        const FM_ActionId found = FM_Action_find(names[which]);
        if (found == FM_ACTION_NONE) return found;
        ids[which] = found;
    }
    return ids[which];
}

int AspectRatioEditor_count(uint32_t parent)
{
    unsigned int place;
    if (!parent) return (int)shape_aspect_ratio_count(0);
    if (PAGE_ROW_IS(parent)) return 0;
    place = row_place(parent);
    if (!listed(place)) return 0;
    return shape_aspect_ratio_preset_at(place, 0) < 0 ? PAGE_ROW_COUNT : 0;
}

uint32_t AspectRatioEditor_item(uint32_t parent, int index)
{
    unsigned int place;
    if (index < 0) return 0;
    if (!parent)
        return (unsigned int)index < shape_aspect_ratio_count(0) ? RATIO_ROW(index) : 0;
    if (PAGE_ROW_IS(parent)) return 0;
    place = row_place(parent);
    if (!listed(place) || shape_aspect_ratio_preset_at(place, 0) >= 0) return 0;
    return (unsigned int)index < PAGE_ROW_COUNT ? PAGE_ROW(place, index) : 0;
}

uint32_t AspectRatioEditor_parent(uint32_t item)
{
    if (item < RATIO_ROW_FIRST || !PAGE_ROW_IS(item)) return 0;
    /* The ratio's row: its place plus one. */
    return (uint32_t)((item - PAGE_ROW_FIRST) / PAGE_ROW_STRIDE);
}

static void node_check(struct FM_MenuNode *out, unsigned int place)
{
    const int on = listed(place) && shape_aspect_ratio_enabled_at(place, 0);
    out->icon.value = on ? FM_STOCK_CHECK_BOX_ON : FM_STOCK_CHECK_BOX_OFF;
    if (out->icon.value) out->icon.kind = FM_IconKind_ARTWORK;
    else node_text(&out->value, on ? ENABLED_TEXT : DISABLED_TEXT);
}

void AspectRatioEditor_node(uint32_t item, struct FM_MenuNode *out)
{
    unsigned int place = row_place(item);
    if (!listed(place)) return;
    out->status = FM_MenuStatus_ENABLED;
    if (PAGE_ROW_IS(item)) {
        out->kind = FM_MenuKind_COMMAND;
        switch (page_row(item)) {
        case PAGE_ROW_ENABLED:
            node_text(&out->label, "ENABLED");
            node_check(out, place);
            out->action = command(ROW_TOGGLE);
            break;
        case PAGE_ROW_EDIT_RATIO:
            node_text(&out->label, "EDIT RATIO");
            out->action = command(ROW_EDIT);
            break;
        default:
            node_text(&out->label, "DELETE");
            out->action = command(ROW_DELETE);
            break;
        }
        return;
    }
    shape_aspect_ratio_label_at(place, 0, out->label.utf8);
    node_check(out, place);
    if (shape_aspect_ratio_preset_at(place, 0) >= 0) {
        /* A preset's row toggles it. */
        out->kind = FM_MenuKind_COMMAND;
        out->action = command(ROW_TOGGLE);
    } else
        /* A custom ratio's row opens its own page, titled with the ratio. */
        out->kind = FM_MenuKind_PAGE;
}

void AspectRatioEditor_toggle(uint32_t item)
{
    unsigned int place = row_place(item);
    if (listed(place)) toggle_ratio(ratio_at(place));
}

void AspectRatioEditor_edit(uint32_t item)
{
    unsigned int place = row_place(item);
    if (listed(place)) ratio_entry_open(ratio_at(place));
}

void AspectRatioEditor_delete(uint32_t item)
{
    unsigned int place = row_place(item);
    /* The custom ratio's page is where DELETE is: return to the editor. */
    if (listed(place) && delete_ratio(ratio_at(place))) FM_Menu_back();
}

void AspectRatioEditor_add(uint32_t item)
{
    (void)item;
    ratio_entry_open(IMAGE_ASPECT_RATIO(0, 0));
}

enum FM_MenuStatus AspectRatioEditor_addStatus(void)
{
    return shape_aspect_ratio_count(0)==SHAPE_ASPECT_RATIO_CAPACITY ?
        FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

void AspectRatioEditor_leave(void) { FM_TextEntry_cancel(); }

FM_ACTION(aspect_ratio_toggle, .label="ASPECT RATIO", .run=AspectRatioEditor_toggle);
FM_ACTION(aspect_ratio_edit, .label="EDIT RATIO", .run=AspectRatioEditor_edit);
FM_ACTION(aspect_ratio_delete, .label="DELETE", .run=AspectRatioEditor_delete);
FM_ACTION(aspect_ratio_add, .label="ADD RATIO", .run=AspectRatioEditor_add);

FM_MENU(aspect_ratio_editor,
    PAGE("EDIT ASPECT RATIOS",
        LEAVE(AspectRatioEditor_leave),
        ROWS(AspectRatioEditor_count, AspectRatioEditor_node, AspectRatioEditor_item,
             AspectRatioEditor_parent, LIMIT(19, 1, 3)),
        COMMAND(aspect_ratio_add, STATUS(AspectRatioEditor_addStatus))));
#if FM_PICTURE_ASPECTS_OF_STOCK
FM_MENU_ATTACH(aspect_ratio_editor, OPTIONAL(IN(shape)), ORDER(2));
#else
FM_MENU_ATTACH(aspect_ratio_editor, IN(shape), ORDER(2));
#endif
#endif
