/* INTERVAL TIMER SHOOTING > NUMBER OF TIMES infinity in stock's own editor.
 *
 * The stock editor lists NUMBER OF TIMES as 999 menu rows keyed by their
 * value (999 first, 1 last) and wraps between them. One more row, keyed
 * INFINITY_TIMES, sits between 1 and 999, and the stock picker draws the
 * X100VI's infinity sign (artwork/) for it. INFINITY_TIMES is the largest
 * count the halfword setting holds, so stock shooting runs on to 65535
 * frames with no change of its own.
 * interval-timer/NOTES.md has the addresses and emulator evidence. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_bitmaps.h"
#include "gen/capture_sequence_exr2_interval_endless_target.generated.h"
#include "../../../../include/fm_interval_endless.h"

#define SETTING_TIMES CAPTURE_SEQUENCE_EXR2_INTERVAL_ENDLESS_INTERVAL_TIMES_SETTING
#define SETTING_COUNT CAPTURE_SEQUENCE_EXR2_INTERVAL_ENDLESS_INTERVAL_COUNT_SETTING
#define INTERVAL_SHOOTING_ROW_KEY 0x8e

#define INFINITY_TIMES 0xffff
#define STOCK_TIMES 999
#define PICKER_INFINITY 1000         /* its place in the picker's 1..999 wrap */
/* The picker keeps its value as a signed halfword: infinity arrives as -1. */
#define IS_INFINITY(value) (((value) & 0xffff) == INFINITY_TIMES)
#define INFINITY_TEXT "\x7f"         /* format hook marker; never a digit */

extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_bitmap_resource FM_IntervalEndless_infinity;
extern int ui_setting_get_current_profile_value_forward(int setting, int image);
extern void ui_setting_set_current_profile_value_forward(int setting, int value, int image);
extern void overlay_draw_number_picker(void *picker);
extern void overlay_draw_count_picker(void);
extern void overlay_format_number_with_zero(unsigned char *text, int value, unsigned int digits,
                                            unsigned int format);
extern void overlay_draw_text_at(int x, int y, signed char *text);
extern void overlay_draw_grid_glyphs(int first_column, int last_column, int first_row,
                                     int last_row, unsigned char *text);
extern int overlay_step_preset_value(int value, int minimum, int maximum, int step);
extern void overlay_draw_resource_pixels(int x, int y, short width, short height, unsigned int id,
                                         short advance, unsigned int mode, unsigned short scale_x,
                                         unsigned short scale_y);

static struct x70_menu_child *times_rows;   /* the stock row table, once found */
static unsigned char infinity_offered;
static unsigned char drawing_times;

/* ---- NUMBER OF TIMES rows ---------------------------------------------- */

static struct x70_menu_child *find_times_rows(struct x70_menu_node *node, int depth)
{
    struct x70_menu_child *child;
    if (!node || !node->children_18) return 0;
    if (node->id_8 == SETTING_TIMES) return node->children_18;
    if (depth == 0) return 0;
    for (child = node->children_18; child->key != (int)X70_MENU_CHILD_END_KEY; ++child) {
        struct x70_menu_child *rows;
        if (depth == 3 && child->key != INTERVAL_SHOOTING_ROW_KEY) continue;
        if ((rows = find_times_rows(child->node, depth - 1))) return rows;
    }
    return 0;
}

/* The stock table is exactly 999..1 then the end row, followed by padding
 * nothing reads (NOTES.md); anything else is left alone. */
static int stock_table(const struct x70_menu_child *rows)
{
    return rows[0].key == STOCK_TIMES && rows[STOCK_TIMES - 1].key == 1 &&
        rows[STOCK_TIMES].key == (int)X70_MENU_CHILD_END_KEY && !rows[STOCK_TIMES].node;
}

void FM_CaptureSequence_intervalEndless(bool offered)
{
    struct x70_menu_child *rows = times_rows;
    int offer = offered;
    if (!rows) times_rows = rows = find_times_rows(&ui_shooting_menu_node, 3);
    if (!rows || offer == infinity_offered) return;
    if (offer) {
        if (!stock_table(rows) || rows[STOCK_TIMES + 1].key || rows[STOCK_TIMES + 1].node) return;
        rows[STOCK_TIMES + 1] = rows[STOCK_TIMES];
        rows[STOCK_TIMES].key = INFINITY_TIMES;
    } else {
        /* Read before the row goes: the getter checks values against it. */
        int infinite = IS_INFINITY(ui_setting_get_current_profile_value_forward(SETTING_TIMES, 0));
        rows[STOCK_TIMES] = rows[STOCK_TIMES + 1];
        rows[STOCK_TIMES + 1].key = 0;
        if (infinite) ui_setting_set_current_profile_value_forward(SETTING_TIMES, STOCK_TIMES, 0);
    }
    infinity_offered = (unsigned char)offer;
}

/* ---- NUMBER OF TIMES picker -------------------------------------------- */

/* Infinity drawn where the stock digits go, at their height (the artwork is
 * framed by the stock digit height), centered on the three-digit field. */
static void draw_infinity(int x, int y, int field_width, int digit_height)
{
    const struct x70_bitmap_resource *art = &FM_IntervalEndless_infinity;
    int width = digit_height * art->width / art->height;
    overlay_draw_resource_pixels(x + (field_width - width) / 2, y, (short)width,
                                 (short)digit_height, X70_RESOURCE_ID(FM_IntervalEndless_infinity),
                                 0, 4, 100, 100);
}

static void count_picker(void *picker)
{
    drawing_times = infinity_offered;
    overlay_draw_number_picker(picker);
    drawing_times = 0;
}
FM_HOOK_CALL(overlay_draw_count_picker, overlay_draw_number_picker, 1, count_picker);

/* Neighbors wrap through infinity, placed after 999. */
static int times_step(int value, int minimum, int maximum, int step)
{
    if (!drawing_times || minimum != 1 || maximum != STOCK_TIMES)
        return overlay_step_preset_value(value, minimum, maximum, step);
    value = overlay_step_preset_value(IS_INFINITY(value) ? PICKER_INFINITY : value,
                                      1, PICKER_INFINITY, step);
    return value == PICKER_INFINITY ? INFINITY_TIMES : value;
}
FM_HOOK_CALL(overlay_draw_number_picker, overlay_step_preset_value, 1, times_step);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_step_preset_value, 2, times_step);

static void times_format(unsigned char *text, int value, unsigned int digits, unsigned int format)
{
    if (drawing_times && IS_INFINITY(value)) {
        text[0] = INFINITY_TEXT[0];
        text[1] = 0;
        return;
    }
    overlay_format_number_with_zero(text, value, digits, format);
}
FM_HOOK_CALL(overlay_draw_number_picker, overlay_format_number_with_zero, 2, times_format);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_format_number_with_zero, 3, times_format);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_format_number_with_zero, 4, times_format);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_format_number_with_zero, 5, times_format);

/* Neighbor rows: 48-unit text cells, 24-unit digits 13 units down. */
static void times_text(int x, int y, signed char *text)
{
    if (drawing_times && text[0] == INFINITY_TEXT[0]) {
        draw_infinity(x, y + 13, 56, 24);
        return;
    }
    overlay_draw_text_at(x, y, text);
}
FM_HOOK_CALL(overlay_draw_number_picker, overlay_draw_text_at, 1, times_text);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_draw_text_at, 2, times_text);
FM_HOOK_CALL(overlay_draw_number_picker, overlay_draw_text_at, 3, times_text);

/* The selected value: 20x24 grid cells, 38-unit digits 19 units down. */
static void times_glyphs(int first_column, int last_column, int first_row, int last_row,
                         unsigned char *text)
{
    if (drawing_times && text[0] == INFINITY_TEXT[0]) {
        draw_infinity((first_column - 1) * 20, first_row * 24 + 19, 56, 38);
        return;
    }
    overlay_draw_grid_glyphs(first_column, last_column, first_row, last_row, text);
}
FM_HOOK_CALL(overlay_draw_number_picker, overlay_draw_grid_glyphs, 1, times_glyphs);

/* ---- Shooting count ---------------------------------------------------- */

static char *put_number(char *text, unsigned int value)
{
    unsigned int digits = 1, limit;
    for (limit = 9; value > limit && digits < 5; limit = limit * 10 + 9) ++digits;
    overlay_format_number_with_zero((unsigned char *)text, (int)value, digits, 2);
    return text + digits;
}

/* The shooting display's COUNT/TIMES; an infinite run shows its count. */
void overlay_setting_pair_label(char *text)
{
    unsigned int count = ui_setting_get_current_profile_value_forward(SETTING_COUNT, 0) & 0xffff;
    unsigned int times = ui_setting_get_current_profile_value_forward(SETTING_TIMES, 0) & 0xffff;
    text = put_number(text, count);
    if (infinity_offered && IS_INFINITY(times)) return;
    *text++ = '/';
    put_number(text, times);
}
FM_OVERRIDE(overlay_setting_pair_label);
