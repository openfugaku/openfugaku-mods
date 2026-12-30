/* The X-Processor 4 sliders and live pickers on the shared menu stack (MenuSlider, MenuLivePicker), for
 * the stock menu tree lib/menu-provider-stock/xp4 provides.
 *
 * A range (a value whose options are numbers: B & W ADJ., the tones, COLOR, SHARPNESS, NOISE
 * REDUCTION, PERIPHERAL ILLUMINATION CORRECTION, ZEBRA LEVEL, the volumes, the display adjustments)
 * shows on the slider, which the stack draws for any range. Its title is the row's caption, its
 * steps the action's. A display adjustment (EVF and LCD BRIGHTNESS and COLOR) draws its title bar
 * over the live image, as the X70's does.
 *
 * A value on a stock live picker table (FILM SIMULATION, WHITE BALANCE, ADV. FILTER, ZEBRA SETTING)
 * shows on the live picker: focus previews the option, OK applies it, and BACK keeps the focused
 * option or gives back the one it opened on, as stock's own live picker of that setting does
 * (FM_StockMenu_xp4BackRestores). The wheel shows stock's 36x36 icons, the card the focused option's
 * caption and description. Where the body's WHITE BALANCE options open the shift grid
 * (FM_StockMenu_xp4ShiftGrid), OK opens it over the option, as stock's OK does; an option that opens a
 * page of stock's (COLOR TEMPERATURE's digits) goes to stock's menu, which alone chooses it.
 *
 * While either shows, the root's layer is transparent and the live image shows behind it
 * (Focalized_xt3TreeLive). */
#include "MenuStack.h"
#include "live_slider.h"
#include "ShiftGrid.h"
#include "menu_live_picker.h"
#include "fm_action.h"
#include "fm_menu.h"
#include "fm_menu_declare.h"
#include "fm_stock_menu_xp4.h"
#include "fm_stock_settings_xp4.h"
#include "xt3_tone_curve.h"
#include "xt3_film_icons.h"
#include "xt4_film_boxes.h"
#include "focal_xt3_menu_model.h"
#include <stdint.h>
#include <string.h>

/* Every range has a slider; the stack only asks for a range's. Its title and steps are the row's
 * and its action's, so the slider names nothing more. */
static const struct Focalized_LiveSlider xt3_slider;
static FM_MenuId xt3_slider_row = FM_MENU_NONE;

const struct Focalized_LiveSlider *Focalized_menuSlider(uint32_t row)
{
    xt3_slider_row = row;
    return &xt3_slider;
}

void Focalized_menuSliderContent(struct Focal_SliderContent *out, const struct Focalized_LiveSlider *slider,
                                 int level)
{
    (void)slider;
    (void)level;
    out->live_image = (unsigned char)FM_StockMenu_xp4DisplayAdjustment(xt3_slider_row);
}

/* Option `key` of live picker row `row`, as its action lists it: 1 when read. */
static int xt3_live_option(FM_MenuId row, uint32_t key, struct FM_ActionOption *out)
{
    struct FM_MenuNode node;
    int index;
    if (!Focalized_resolveNode(row, &node)) return 0;
    index = FM_Action_optionIndex(node.action, key);
    return index >= 0 && FM_Action_getOption(node.action, index, out) == FM_Result_DONE;
}

/* xt3_menu_tree.c: open stock's menu at node `id` once this frame is over; 0 when it cannot be asked. */
extern int Focalized_xt3TreeHandOff(FM_MenuId id);

/* ---- WHITE BALANCE's shift grid ----------------------------------------- */

/* R and B of the mode in use, -9 to +9: each a setting whose conversion table lists its steps by row
 * key, the step in word 3, ended by a row of ones. */
enum { XT3_SHIFT_LIMIT = 9, XT3_SHIFT_ROWS = 48, XT3_SHIFT_STEP_WORD = 3 };
extern const unsigned int *const setp_conv_tables[];
extern unsigned int setp_effective_get(unsigned int property);
static const unsigned short *xt3_shift_properties; /* of the picker shown (FM_StockMenu_xp4ShiftGrid) */

static int xt3_shift_end(const unsigned int *row)
{
    return (row[0] & UINT16_MAX) == UINT16_MAX && row[0] == row[1] && row[1] == row[2] && row[2] == row[3];
}

/* The row key of `step`, or -1. */
static int xt3_shift_key(unsigned int property, int step)
{
    const unsigned int *table = setp_conv_tables[property];
    int key;
    for (key = 0; table && key < XT3_SHIFT_ROWS && !xt3_shift_end(table + 4 * key); ++key)
        if ((int)table[4 * key + XT3_SHIFT_STEP_WORD] == step) return key;
    return -1;
}

static void xt3_shift_read(int values[2])
{
    values[0] = values[1] = 0;
    if (!xt3_shift_properties) return;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        const unsigned int *table = setp_conv_tables[xt3_shift_properties[axis]];
        const unsigned int key = setp_effective_get(xt3_shift_properties[axis]);
        int step = 0;
        for (unsigned int at = 0; table && at < XT3_SHIFT_ROWS && !xt3_shift_end(table + 4 * at); ++at)
            if (at == key) step = (int)table[4 * at + XT3_SHIFT_STEP_WORD];
        values[axis] = step < -XT3_SHIFT_LIMIT || step > XT3_SHIFT_LIMIT ? 0 : step;
    }
}

/* One axis that differs a call, as the grid asks. */
static int xt3_shift_apply(const int values[2])
{
    int held[2];
    if (!xt3_shift_properties) return 0;
    xt3_shift_read(held);
    for (unsigned int axis = 0; axis < 2; ++axis) {
        const int key = held[axis] == values[axis] ? -1 : xt3_shift_key(xt3_shift_properties[axis], values[axis]);
        if (key < 0) continue;
        const struct FM_Xp4SettingRows rows = {
            .property = xt3_shift_properties[axis], .key = (unsigned int)key, .native_key = (unsigned int)key,
        };
        return FM_StockSettingsXp4ApplyRows(&rows).completion == FM_SETTING_COMMITTED;
    }
    return 0;
}

static void xt3_shift_format(const int values[2], struct Focal_Text *caption)
{
    char text[16], *at = text;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        const int step = values[axis], size = step < 0 ? -step : step;
        if (axis) *at++ = ' ', *at++ = ' ';
        *at++ = axis ? 'B' : 'R';
        *at++ = ':';
        *at++ = step < 0 ? '-' : step > 0 ? '+' : ' ';
        *at++ = (char)('0' + size);
    }
    *at = 0;
    Focal_textSet(caption, text);
}

static const struct Focal_ShiftGrid xt3_shift_grid = {
    .minimum = -XT3_SHIFT_LIMIT, .maximum = XT3_SHIFT_LIMIT, .axis_labels = {"R", "B"},
    .read = xt3_shift_read, .apply = xt3_shift_apply, .format = xt3_shift_format,
};

/* An option of such a picker opens the grid, or the page stock lists its own settings on. */
static unsigned char xt3_opens_shift(FM_MenuId row, const struct FM_ActionOption *option)
{
    struct FM_MenuNode node;
    const unsigned short *steps = !option->opens && Focalized_resolveNode(row, &node) ?
        FM_StockMenu_xp4ShiftGrid(node.action) : 0;
    if (steps) xt3_shift_properties = steps;
    return steps != 0;
}

static int xt3_opens_page(FM_MenuId row, uint32_t key)
{
    struct FM_ActionOption option;
    return xt3_live_option(row, key, &option) && option.opens;
}

static int xt3_open_page(FM_MenuId row, uint32_t key)
{
    struct FM_ActionOption option;
    if (!xt3_live_option(row, key, &option) || !option.opens) return 0;
    return Focalized_xt3TreeHandOff(option.opens);
}

/* A wheel row: the option's stock 36x36 icon (record word 4) as a PICKER glyph, as stock's wheel
 * draws it; an option without one reads its caption. */
static void xt3_live_visual(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    struct FM_ActionOption option;
    char glyph[5];
    if (!xt3_live_option(row, key, &option)) return;
    out->text_chip = 1;
    if (option.artwork.kind == FM_IconKind_ARTWORK &&
        Focalized_xt3IconGlyph(option.artwork.value, FOCALIZED_XT3_ICON_PICKER, glyph)) {
        Focal_textSet(&out->name, glyph);
        return;
    }
    Focal_textSet(&out->name, option.caption.utf8);
    out->fit_text_chip = 1;
}

/* The focused option's card: its caption and stock's description of it (record word 3), up to the
 * three lines stock shows. */
static void xt3_live_card(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    struct FM_ActionOption option;
    struct Focalized_XppChoice choice = {0};
    if (!xt3_live_option(row, key, &option)) return;
    Focal_textSet(&out->name, option.caption.utf8);
    choice.key = key;
    choice.resource = option.caption.resource;
    choice.description = option.description.resource;
    if (!Focalized_xt3MenuChoiceDescription(&choice, out->description.utf8, sizeof out->description.utf8))
        out->description.utf8[0] = 0;
    out->opens = xt3_opens_shift(row, &option);
}

static void xt3_live_film_card(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    xt3_live_card(row, key, out);
    out->box = Focalized_xppFilmBox(key);
}

static const struct Focalized_MenuLivePickerBody
    xt3_live_films = {.accept_on_back = 1, .marks = 1, .visual = xt3_live_visual, .option = xt3_live_film_card},
    xt3_live_keeps = {.accept_on_back = 1, .marks = 1, .visual = xt3_live_visual, .option = xt3_live_card},
    xt3_live_restores = {.marks = 1, .visual = xt3_live_visual, .option = xt3_live_card},
    xt3_live_white_balance = {
        .accept_on_back = 1, .marks = 1, .visual = xt3_live_visual, .option = xt3_live_card, .shift = &xt3_shift_grid,
        .hands_off = xt3_opens_page, .hand_off = xt3_open_page,
    };

const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row)
{
    struct FM_MenuNode node;
    if (!Focalized_resolveNode(row, &node) || !FM_StockMenu_xp4Live(node.action)) return 0;
    return FM_StockMenu_xp4ShiftGrid(node.action) ? &xt3_live_white_balance :
        FM_StockMenu_xp4BackRestores(node.action) ? &xt3_live_restores :
        /* Of the X-T4's live pickers only its film lists keep the choice on BACK and have no grid. */
        Focalized_xppFilmBox ? &xt3_live_films : &xt3_live_keeps;
}

/* The menu's detail is a slider or a live picker: the root shows the live image behind it. The
 * stack holds the row it opened, which may be a link to the value (a SHOOTING MENU row). */
extern int Focalized_xt3TreeValueAlone(void);
int Focalized_xt3TreeLive(void)
{
    const FM_MenuId detail = Focalized_MenuStack_detail();
    struct FM_MenuNode node;
    struct FM_Action action;
    if (Focalized_xt3TreeValueAlone()) return 1;
    if (detail == FM_MENU_NONE || !Focalized_resolveNode(detail, &node)) return 0;
    if (FM_MenuView_function(node.detail_view) == Xt3ToneCurve) return 1;
    if (node.kind != FM_MenuKind_VALUE) return 0;
    if (FM_MenuView_function(node.detail_view)) return FM_MenuView_function(node.detail_view) == MenuLivePicker;
    return FM_Action_get(node.action, &action) == FM_Result_DONE && action.kind == FM_ActionKind_RANGE;
}
