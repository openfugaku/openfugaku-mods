/* What Focalized UI asks of its body that no X-Processor 5 part answers
 * yet. Each group refuses or draws nothing; a real provider replaces its
 * group and the group is deleted from this file. */
#include "MenuStack.h"
#include "StockDisplay.h"
#include "rec_display.h"
#include "assets.h"
#include "focal_assets.h"
#include "focal_components.h"
#include "focal_layer_layout.h"
#include "fm_focal_host_frame.h"
#include "focal_ui.h"
#include "frame_log.h"
#include "menu_editor.h"
#include "menu_live_picker.h"
#include "menu_modal.h"
#include "menu_question.h"
#include "q_menu.h"
#include "touch_params.h"
#include "x70_action_resources.h"
#include "x70_vectors.h"
#include "xp5_glyphs.h"

/* Stock artwork: no stock vector, glyph or caption resource is located on
 * this generation, so labels are their text and a stock artwork id names no
 * role. The marks the menu draws itself come from the project's own icons
 * (artwork.c). */
enum Focal_AssetRole Focalized_x70AssetRole(unsigned int artwork)
{
    (void)artwork;
    return FOCAL_ASSET_NONE;
}

unsigned int Focalized_x70TabBadgeGlyph(unsigned int title)
{
    (void)title;
    return 0;
}

enum Focal_AssetRole Focalized_x70LeadingAsset(const char *text, unsigned int *bytes,
                                               unsigned int *glyph)
{
    (void)text;
    if (bytes) *bytes = 0;
    if (glyph) *glyph = 0;
    return FOCAL_ASSET_NONE;
}

const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource;
    (void)omit_icon;
    return 0;
}

int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width_out)
{
    (void)id;
    (void)height;
    (void)width_out;
    return -1;
}

/* The vector atlas's filling half (lib/vectors render.c on the X70). */
void x70_vectors_destroy(struct x70_vectors *v) { (void)v; }

const struct Focal_Artwork Focalized_artwork = {0};

const struct Focal_ThemeAssets Focalized_themeAssets = {.resolve = Focalized_x70AssetResolve};
void (*Focalized_themeAdjust)(struct Focal_Theme *theme, const struct Focal_Theme *base);

/* The XPP body's X100VI glass look (xpp/theme.h's macros), the X-E5's own
 * eight-tab rail kept. */
#include "appearance_style.h"
#define FOCAL_X100VI_MATERIAL_LOOK FOCAL_MATERIAL_GLASS
#define FOCAL_X100VI_ASSETS (&Focalized_themeAssets)
#define FOCAL_X100VI_TITLE_TRACKING 3
#define FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING 0
#define FOCAL_X100VI_GROUPED_MENU FOCALIZED_GROUPED_MENU_X100VI
#define FOCAL_X100VI_SECTION_RIGHT 24
#define FOCAL_X100VI_CUSTOM_SETTING_TEXT {184, 148, 255, 255}
static const struct Focal_Theme xe5_look_theme =
#include "focal_theme_x100vi.inc"
;
/* What the X70's and XPP's appearance.c does at its defaults: the raised
 * group-row cards with their hairline and shadow, the grouped page and card
 * grays, and the shared menu title with its divider and shadow
 * (appearance_style.h). appearance.c itself is not linked here: it reads
 * FUJIMOD SET-UP's colors, stored settings this body's page leaves out
 * (lib/fujimod-setup-page/DESIGN.md, X-Processor 5) because the X-E5's menu
 * mirrors stock's. */
static void xe5_look_structure(struct Focal_Theme *theme, const struct Focal_Theme *base)
{
    struct Focal_GroupedMenuStyle *shooting = &theme->grouped_menu;
    *shooting = Focalized_groupedMenuStyle(base);
    theme->menu_title = &shooting->title;
    theme->group = shooting->group;
    theme->group.label_size = base->group.label_size;
    theme->disclosure = shooting->disclosure;
}
/* The theme's sizes in stock's own font (glyphs.c), set to stock's menu on
 * this 720 by 480 screen: stock's row names have capitals 22 pixels high,
 * which stock's engine draws at 30, where the baked font needed 35; its
 * titles, page counter and help are smaller. The baked font has only 24
 * and 35, so these sizes hold only while the page draws from stock's font. */
static void stock_font_sizes(struct Focal_Theme *theme)
{
    theme->text_size = FOCALIZED_XP5_STOCK_TEXT_SIZE;
    theme->icon_size = FOCALIZED_XP5_STOCK_TEXT_SIZE;
    theme->title_text_size = FOCALIZED_XP5_STOCK_TITLE_SIZE;
    theme->title_page_size = FOCALIZED_XP5_STOCK_PAGE_SIZE;
    theme->title_total_size = FOCALIZED_XP5_STOCK_TOTAL_SIZE;
}

/* Stock's tones for its menu's text (read from stock's frames in the
 * emulator): row names and values 220 of 255, a dimmed row's 100. */
static void stock_tones(struct Focal_Theme *theme)
{
    theme->text = (Clay_Color){220, 220, 220, 255};
    theme->text_disabled = (Clay_Color){100, 100, 100, 255};
}

/* A horizontal place of stock's menu on the canvas the page is laid out at.
 * Stock's menu keeps its design of 720 units on every display and the UI
 * library fits it to the frame, so in the viewfinder (a canvas of 640
 * units, focal-displays.md) each place is 640/720 of the rear screen's:
 * stock's values start at 469 there, 528 on the rear screen, and its
 * chevron ends at 629, 706 on the rear screen (measured on stock's frames
 * of both displays). */
static unsigned int across(unsigned int rear_place)
{
    const unsigned int width = (unsigned int)Focal_screenSize().width;
    if (!width || width >= FOCALIZED_XP5_DESIGN_WIDTH) return rear_place;
    return (rear_place * width + FOCALIZED_XP5_DESIGN_WIDTH / 2u) / FOCALIZED_XP5_DESIGN_WIDTH;
}

/* Stock's value column (xp5_glyphs.h): a row's value starts at the column,
 * a label condenses into the space before it, and the chevron (only on the
 * focused row, glyphs.c) sits at the row's right edge. The column follows
 * the canvas (across), set at each theme read: the app's rows keep their
 * left edge on every display, so the column's offset from it is what is
 * left of stock's place, and a value fits into the column's width there by
 * the fit every value column has (Value.c). On a canvas of 640 with the
 * column where the rear screen has it, 95 units were left of the 150 and a
 * value was cut by the row's edge unfitted (PROVIA's logo lost its A).
 * A value of pictures does not condense (stock's font draws them by their
 * height): one wider than the viewfinder's column (FILM SIMULATION BKT's
 * STD mark and PROVIA logo, 145 units) is drawn smaller there instead
 * (FOCALIZED_XP5_FIT_SHRINK, set with the theme). */
static void stock_value_column(struct Focal_Theme *theme)
{
    const unsigned int row_left = FOCALIZED_XP5_VALUE_COLUMN_X - FOCALIZED_XP5_VALUE_COLUMN_LEFT;
    theme->value_column_left = (unsigned short)(across(FOCALIZED_XP5_VALUE_COLUMN_X) - row_left);
    theme->value_column_width = (unsigned short)across(FOCALIZED_XP5_VALUE_COLUMN_WIDTH);
    theme->label_value_clearance = (unsigned short)across(FOCALIZED_XP5_LABEL_CLEARANCE);
    theme->value_column_chevron_inset = (unsigned short)across(FOCALIZED_XP5_CHEVRON_INSET);
    theme->value_column_chevron_right = 1;
}

/* Stock's menu screen around the rows, measured on stock's frames (720 by
 * 480): a title band 60 tall, eight rows
 * of 48 under it and the BACK EXIT line in a band of 36 at the bottom; the
 * title and that band flat at 15 with no shadow, the rows at 25. A row's
 * name starts 37 pixels into the row (the app's row edge is at 102, as
 * stock's), and a long name condenses to end about 50 pixels short of the
 * value column (stock's FILM SIMULATION DIAL SETTING and AUTO UPDATE CUSTOM
 * SETTING end at 476). The focused row is a light bar (180) with its text
 * and chevron black and a red mark 6 wide, 11 in from the row's edge; the
 * chevron's right edge is at 706, 14 short of the screen's. */
static void stock_screen(struct Focal_Theme *theme)
{
    theme->title_height = FOCALIZED_XP5_TITLE_HEIGHT;
    theme->menu_footer_height = FOCALIZED_XP5_FOOTER_HEIGHT;
    theme->focus_ink = (Clay_Color){0, 0, 0, 255};
    theme->focus_stripe_width = 6;
    theme->focus_stripe_inset = 11;
    theme->row_padding_left = (unsigned short)(theme->row_padding_left + FOCALIZED_XP5_LABEL_SHIFT);
    theme->page_row_padding_left = (unsigned short)(theme->page_row_padding_left + FOCALIZED_XP5_LABEL_SHIFT);
}

/* The grounds of stock's screen, set again after the appearance's adjust
 * (Focalized_themeAdjust), which sets the title's and the rows' grounds
 * from the base theme each time. */
static void stock_grounds(struct Focal_Theme *theme)
{
    static struct Focal_MenuTitleStyle title;
    title = theme->menu_title ? *theme->menu_title : (struct Focal_MenuTitleStyle){0};
    title.background = (Clay_Color){15, 15, 15, 255};
    title.divider.a = 0;
    title.shadow.color.a = 0;
    title.shadow.radius = 0;
    title.shadow.spread = 0;
    title.shadow.offset_y = 0;
    theme->menu_title = &title;
    theme->title_background = title.background;
    theme->group.group = (Clay_Color){25, 25, 25, 255};
    theme->group.focus = (Clay_Color){180, 180, 180, 255};
    theme->grouped_menu.group.group = theme->group.group;
    theme->grouped_menu.group.focus = theme->group.focus;
}

static const struct Focal_Theme *baked_theme(void);

const struct Focal_Theme *Focalized_theme(void)
{
    static struct Focal_Theme stock;
    /* Stock's glyphs come from its engine a serve at a time: a fitted
     * label asks for its estimated condense level and the next, not for
     * every level on the way (focal_layer_layout.h). */
    Focal_LayerLayout_fitStep = Focalized_xp5StockGlyphs() ? FOCALIZED_XP5_FIT_STEP : 0u;
    Focal_LayerLayout_fitShrink = Focalized_xp5StockGlyphs() ? FOCALIZED_XP5_FIT_SHRINK : 0u;
    if (!Focalized_xp5StockGlyphs()) return baked_theme();
    if (!stock.assets) {
        stock = *baked_theme();
        stock_font_sizes(&stock);
        stock_tones(&stock);
        stock_screen(&stock);
    }
    stock_value_column(&stock);
    if (Focalized_themeAdjust) Focalized_themeAdjust(&stock, &Focal_Theme_x100vi);
    stock_grounds(&stock);
    return &stock;
}

static const struct Focal_Theme *baked_theme(void)
{
    static struct Focal_Theme theme;
    if (!theme.assets) {
        theme = xe5_look_theme;
        theme.assets = &Focalized_themeAssets;
        xe5_look_structure(&theme, &xe5_look_theme);
        /* A tab's number in a size the baked font has (24 and 35): the
         * theme's 23, and 30 on the selected tab, are not baked. */
        theme.tab_digit_size = 24;
        theme.tab_selected_scale_percent = 100;
        /* Stock's screens of eight rows under the title, all eight in view
         * (the list pages by stock's screens, MenuRows), and stock's help of
         * two lines under a choice list. */
        theme.rows_per_page = 8.0f;
        theme.option_description_rows = 2;
    }
    if (Focalized_themeAdjust) Focalized_themeAdjust(&theme, &Focal_Theme_x100vi);
    return &theme;
}

/* Custom-setting slots and their badges are the X70's stock model. */
int Focalized_treeRowCustom_x70_110(unsigned int row) { (void)row; return 0; }
unsigned int Focalized_customBadge_x70_110(unsigned int *glyph)
{
    if (glyph) *glyph = 0;
    return 0;
}

/* The capture of stock's display (lib/osd-capture) and the layer that draws
 * it: the pictures provider shows the app over stock's own display. */
int Focalized_stockDisplayShown(void) { return 0; }
int Focalized_stockDisplayClaim(void) { return 0; }
int Focalized_stockDisplayHeld(void) { return 0; }
void Focalized_stockDisplayRelease(void) {}
void Focalized_stockDisplayStep(int wanted) { (void)wanted; }
void Focalized_StockDisplay(void) {}

/* The boot bridge before stock's first frame (rec_display.c) draws from
 * stock's captured items: with no capture, it never shows. */
void Focalized_recDisplayStep(void) {}
int Focalized_recDisplayShown(void) { return 0; }

/* The Q app, the Fn assignment page and stock's screens inside the menu. */
void Focalized_QApp(struct Focalized_QAppProps props) { (void)props; }
void MenuFnAssignment(const struct FM_MenuView *view) { (void)view; }

/* No touch panel service, no frame log, and a presentation clock that has
 * no display boundary to read: a frame shows with stock's next update. */
const struct Focal_GestureParams Focalized_touchParams = {0};
const struct FM_FocalObserver Focalized_frameLog = {0};

static void boundary(void) {}
static unsigned int counts(unsigned int periods_ahead)
{
    return FM_FocalHost_timestampMs() + (periods_ahead + 1u) * 33u;
}
const struct FM_FocalClock Focalized_presentationClock = {boundary, counts};

/* Rows with a question, an editor, a live picker, a dialog or a keyboard
 * of the body's: none is declared for this generation. */
int Focalized_menuQuestion(FM_MenuId row, struct Focal_Confirmation *out)
{
    (void)row;
    (void)out;
    return 0;
}
int Focalized_menuQuestionAccepted(FM_MenuId row) { (void)row; return 0; }
const struct Focal_Editor *Focalized_menuEditor(FM_MenuId row) { (void)row; return 0; }
void Focalized_menuEditorApplied(FM_MenuId row) { (void)row; }
const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row)
{
    (void)row;
    return 0;
}
int Focalized_menuModalDialog(struct Focal_Confirmation *out, unsigned int *focus)
{
    (void)out;
    (void)focus;
    return 0;
}
void Focalized_menuModalAnswer(unsigned int answer) { (void)answer; }
int Focalized_menuModalKeyboard(struct Focal_Keyboard *out) { (void)out; return 0; }
const struct Focal_KeyboardDelegate Focalized_menuModalKeyboardDelegate = {0};
