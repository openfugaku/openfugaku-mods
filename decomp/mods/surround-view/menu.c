/* SURROUND VIEW: what the shooting display shows outside the saved picture. */
#include "choices.h"
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_picture_aspect.h"
#include "fm_screen_rows.h"
#include "fm_shape_artwork.h"
#include "fm_stock_display_framing.h"
#include "shape_aspect.h"
#include "shape_framing.h"

#ifdef FM_XT20_STOCK_MENU
/* The X-T20 calls the area this, in the list where its stock row for the display's guide is. */
FM_FEATURE("OUTSIDE FRAME DISPLAY");
#define SURROUND_TITLE "OUTSIDE FRAME DISPLAY"
#define CHOICE(caption, native_caption, value, name) {native_caption, value, 0, name},
#else
FM_FEATURE("SURROUND VIEW");
#define SURROUND_TITLE "SURROUND VIEW"
#define CHOICE(caption, native_caption, value, name) {caption, value, 0, name},
#endif

#if !FM_SCREEN_PAINTS_ROWS
static const struct FM_ActionChoiceDeclaration surrounds[] = {FM_SURROUND_CHOICES(CHOICE)};

static enum FM_Result preview(uint32_t item, int view)
{
    (void)item;
    shape_preview_surround(view);
    return FM_Result_DONE;
}
static void preview_end(uint32_t item) { (void)item; shape_preview_end(); }

FM_ACTION(shape_surround, .label = SURROUND_TITLE, .name = "surround_view", .value = &shape_surround_view,
          FM_CHOICES(surrounds), .settings = &shape_settings, .preview = preview, .preview_end = preview_end,
          .assign = FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL, .short_label = "SURROUND");

#ifdef FM_XT20_STOCK_MENU
FM_MENU(shape_surround, VALUE(shape_surround));
#ifdef FM_LIVE_VIEW_ON_SHAPE_PAGE
FM_MENU_ATTACH(shape_surround, IN(shape), ORDER(3));
#else
FM_MENU_ATTACH(shape_surround, IN(screen_setup), ORDER(3));
#endif
#else
/* The row shows the pictogram, since the full option name does not fit; the picker keeps the names. */
void shape_surround_value_text(struct FM_Text *out)
{
    static const struct x70_bitmap_resource *const pictograms[] = {
        &shape_surround_black_row, &shape_surround_semi_transparent_row, &shape_surround_line_row
    };
    const int value = shape_surround_view;
    out->utf8[0] = 0;
    out->resource = value >= 0 && value < 3 ? X70_RESOURCE_ID(*pictograms[value]) : 0;
}
/* It shades what the still crop leaves out, so it goes where ASPECT RATIO does: not in a movie's menu. */
enum FM_MenuStatus SurroundView_status(void)
{
    return FM_PictureShape_inStillMenu() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
FM_MENU(shape_surround, VALUE(shape_surround, TEXT(shape_surround_value_text), STATUS(SurroundView_status)));
/* After ASPECT RATIO, whose record keeps key 1. */
FM_MENU_ATTACH(shape_surround, IN(shape), ORDER(3));
#endif

static void enroll(void) { shape_register(SHAPE_SURROUND); }
FM_ON(FM_BootSettings, enroll);

static void answer(const struct FM_StockDisplayFramingQuery *query) { shape_answer_framing(query); }
FM_ON(FM_StockDisplayFramingQuery, answer);
#endif
