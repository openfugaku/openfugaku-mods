/* The stock DIGITAL TELE-CONV. row under the owner's name, with its OFF value
 * shown as the native focal length. Init takes the icon from the stock row's
 * label so it stays beside the new name. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_action.h"
#include "api.h"
#include "fm_menu_shooting.h"
#include "fm_stock_focal_length_names.h"
#include "x70_menu.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "ui/record/ui_input_settings.h"

/* DIGITAL TELE-CONV. row key in the stock SHOOTING MENU (ui_shooting_menu_node). */
#define FOCAL_LENGTH_MENU_KEY 0x6bu
/* Stock captions for the teleconverter's OFF value: 0xdd2 in the row's
 * current value (overlay_draw_selection_caption) and 0xdd7 in the choice
 * list (overlay_draw_selection_value). 35mm/50mm and, with WIDE
 * CONVERSION LENS, 26mm/38mm are stock captions already. */
#define CAPTION_OFF 0xdd2u
#define CHOICE_OFF 0xdd7u

extern struct x70_menu_child x70_menu_shooting_children[];
extern struct x70_menu_record x70_menu_shooting_records[];

static const struct FM_StockFocalLengthNames *names;
/* The row's name in the camera's language: runtime text, since stock and
 * Focalized UI draw this resource rather than the declared action label. */
static const char *row_text(const struct x70_text_resource *resource)
{
    (void)resource;
    return names ? FM_Text_runtime(names->row) : "";
}
static struct x70_text_resource focal_length_menu_label __attribute__((used, aligned(4))) = {
    .magic=X70_TEXT_RESOURCE_MAGIC, .text_fn=row_text, .row_label=1
};
X70_SHARED unsigned int focal_length_label_status;

static struct x70_text_resource focal_length_native_label __attribute__((used, aligned(4))) =
    {.magic=X70_TEXT_RESOURCE_MAGIC};
/* With the WIDE CONVERSION LENS (WCL-X70) on. */
static struct x70_text_resource focal_length_wide_label __attribute__((used, aligned(4))) =
    {.magic=X70_TEXT_RESOURCE_MAGIC};
static bool stock_names(void) { return !names || !names->shown(); }
void FM_StockFocalLengthNames_set(const struct FM_StockFocalLengthNames *owner)
{
    focal_length_native_label.text = owner->native;
    focal_length_wide_label.text = owner->native_wide;
    names = owner;
}

/* lib/resources: a mod text value drawn where stock right-aligns values. */
void x70_resources_tree_aligned_resource(int col, int cols, int row, int rows, int halign, int valign,
                                         unsigned int id, short option, unsigned short scale_x, unsigned short scale_y);

static const struct x70_text_resource *native(void)
{
    return ui_input_settings.lens_conv_setting == 1 ? &focal_length_wide_label : &focal_length_native_label;
}

/* Stock's compact OFF caption, replaced in the row's table so a menu that
 * reads the tree (Focalized UI) shows the focal length too. Its text follows
 * the lens in use, as the stock drawing hook does. */
static const char *native_value_text(const struct x70_text_resource *resource)
{
    (void)resource;
    return native()->text;
}
/* Writable: a choice list takes its icon from the record it draws, so boot
 * copies the stock OFF caption's leading glyph here. */
__attribute__((used, aligned(4)))
struct x70_text_resource focal_length_native_value={
    .magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=native_value_text};

static int native_caption(unsigned int id)
{
    return id==CAPTION_OFF||id==X70_RESOURCE_ID(focal_length_native_value);
}

/* The row's current value, right of its label. */
void focal_length_draw_caption(int column, int columns, int row, int rows, int halign, int valign,
    unsigned int id, short option, unsigned short scale_x, unsigned short scale_y)
{
    if (stock_names()) {
        overlay_draw_aligned_grid_resource(column, columns, row, rows, halign, valign,
            id, option, scale_x, scale_y);
        return;
    }
    if (native_caption(id)) id = X70_RESOURCE_ID(*native());
    x70_resources_tree_aligned_resource(column, columns, row, rows, halign, valign,
        id, option, scale_x, scale_y);
}
FM_HOOK_CALL(overlay_draw_selection_caption, overlay_draw_aligned_grid_resource, 19,
              focal_length_draw_caption);

/* A choice-list row. Stock passes column -20, so catalog captions take their
 * x from the resource (overlay_draw_aligned_pixel_resource); the native
 * caption starts where stock's OFF does. */
void focal_length_draw_choice(int column, int columns, int row, int rows, int halign, int valign,
    unsigned int id, short option, unsigned short scale_x, unsigned short scale_y)
{
    if (stock_names() || !native_caption(id)) {
        overlay_draw_aligned_grid_resource(column, columns, row, rows, halign, valign,
            id, option, scale_x, scale_y);
        return;
    }
    x70_text_native_current(ov48b_resource_width(CHOICE_OFF), (row - 1) * 24, native()->text, X70_TEXT_LEFT);
}
FM_HOOK_CALL(overlay_draw_selection_value, overlay_draw_aligned_grid_resource, 23,
              focal_length_draw_choice);

static unsigned int stock_words[2];
static unsigned int option_word, option_choice_word, option_name_word;
static int option_patched;

/* The row carries the owner's label while shown and the stock words while hidden.
 * Menu binding inserts and orders rows, so find the stock key in the live table
 * each time instead of retaining its pre-bind index. */
static void focal_length_label_show_rows(void)
{
    unsigned int i, hidden = (unsigned int)stock_names();
    if (!focal_length_label_status) return;
    for (i = 0; x70_menu_shooting_children[i].key != X70_MENU_CHILD_END_KEY; ++i) {
        if ((unsigned int)x70_menu_shooting_children[i].key != FOCAL_LENGTH_MENU_KEY) continue;
        x70_menu_shooting_records[i].word[0] = hidden ? stock_words[0] : X70_RESOURCE_ID(focal_length_menu_label);
        x70_menu_shooting_records[i].word[1] = hidden ? stock_words[1] : X70_RESOURCE_ID(focal_length_menu_label);
        return;
    }
}
FM_ON(FM_MenuShootingBound, focal_length_label_show_rows);

/* The OFF choice's record words are the compact caption and the name a tree
 * reader shows on the row and in its choice list. Keep stock's words while
 * the feature is hidden. */
static void focal_length_option_show(void)
{
    unsigned int i, j, hidden = (unsigned int)stock_names();
    for (i = 0; x70_menu_shooting_children[i].key != X70_MENU_CHILD_END_KEY; ++i) {
        struct x70_menu_node *table;
        if ((unsigned int)x70_menu_shooting_children[i].key != FOCAL_LENGTH_MENU_KEY) continue;
        table = x70_menu_shooting_children[i].node;
        if (!table || !table->children_18 || !table->records_1c) return;
        for (j = 0; table->children_18[j].key != X70_MENU_CHILD_END_KEY && j < 1000u; ++j) {
            if (table->children_18[j].key != 0) continue;
            if (!option_patched) {
                option_word = (unsigned int)table->records_1c[j].word[0];
                option_choice_word = (unsigned int)table->records_1c[j].word[1];
                option_name_word = (unsigned int)table->records_1c[j].word[6];
                /* A choice list draws word 1 and takes its icon from it, so
                 * the replacement keeps the stock caption's leading glyph. */
                focal_length_native_value.icon = x70_resource_artwork(option_choice_word);
                option_patched = 1;
            }
            table->records_1c[j].word[0] = (int)(hidden ? option_word :
                X70_RESOURCE_ID(focal_length_native_value));
            table->records_1c[j].word[1] = (int)(hidden ? option_choice_word :
                X70_RESOURCE_ID(focal_length_native_value));
            table->records_1c[j].word[6] = (int)(hidden ? option_name_word :
                X70_RESOURCE_ID(focal_length_native_value));
            return;
        }
    }
}
FM_ON(FM_MenuShootingBound, focal_length_option_show);

static void focal_length_label_init(void)
{
    unsigned int i;
    for (i = 0; x70_menu_shooting_children[i].key != X70_MENU_CHILD_END_KEY; ++i) {
        if ((unsigned int)x70_menu_shooting_children[i].key == FOCAL_LENGTH_MENU_KEY) {
            stock_words[0] = (unsigned int)x70_menu_shooting_records[i].word[0];
            stock_words[1] = (unsigned int)x70_menu_shooting_records[i].word[1];
            focal_length_menu_label.icon = stock_words[0];
            focal_length_label_status = 1;
            return;
        }
    }
}
FM_ON(FM_BootSettings, focal_length_label_init);

void FM_StockFocalLengthNames_refresh(void)
{
    focal_length_label_show_rows();
    focal_length_option_show();
}
