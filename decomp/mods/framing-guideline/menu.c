/* FRAMING GUIDELINE: GOLDEN RATIO, GOLDEN SPIRAL and DYNAMIC SYMMETRY beside stock's guides. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_guide_choice.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "fm_stock_display_framing.h"
#include "shape_aspect.h"
#include "shape_framing.h"
#include "x70_settings.h"

FM_FEATURE("FRAMING GUIDELINE");

#if !FM_SCREEN_PAINTS_ROWS
#ifdef FM_XT20_STOCK_MENU
#define SPIRAL(corner) "SPIRAL " corner
#else
#define SPIRAL(corner) "GOLDEN SPIRAL - " corner
#endif
#define ADDED(caption, guide, name) {caption, FM_STOCK_DISPLAY_GUIDE_##guide, 0, name}
#define ADDED_GUIDES \
    ADDED("GOLDEN RATIO", GOLDEN_RATIO, "golden_ratio"), \
    ADDED(SPIRAL("BOTTOM LEFT"), SPIRAL_BOTTOM_LEFT, "golden_spiral_bottom_left"), \
    ADDED(SPIRAL("BOTTOM RIGHT"), SPIRAL_BOTTOM_RIGHT, "golden_spiral_bottom_right"), \
    ADDED(SPIRAL("TOP LEFT"), SPIRAL_TOP_LEFT, "golden_spiral_top_left"), \
    ADDED(SPIRAL("TOP RIGHT"), SPIRAL_TOP_RIGHT, "golden_spiral_top_right"), \
    ADDED("DYNAMIC SYMMETRY", DYNAMIC_SYMMETRY, "dynamic_symmetry")

#if FM_GUIDE_CHOICE_COMMIT
/* Stock's guides, whose choice stock keeps, and NONE, which is only the display's own switch:
 * the chosen guide stays. */
static const struct FM_ActionChoiceDeclaration guides[] = {
#if FM_GUIDE_CHOICE_SWITCH
    {"NONE", FM_STOCK_DISPLAY_GUIDE_NONE, 0, "none"},
#endif
    {"GRID 9", FM_STOCK_DISPLAY_GUIDE_GRID_9, 0, "grid_9"},
    {"GRID 24", FM_STOCK_DISPLAY_GUIDE_GRID_24, 0, "grid_24"},
    {"HD FRAMING", FM_STOCK_DISPLAY_GUIDE_HD_FRAMING, 0, "hd_framing"},
    ADDED_GUIDES,
};
#else
/* STOCK GUIDE draws what stock's own menu selects. */
static const struct FM_ActionChoiceDeclaration guides[] = {
    {"STOCK GUIDE", FM_STOCK_DISPLAY_GUIDE_STOCK, 0, "stock"},
    ADDED_GUIDES,
};
#endif
/* The guide shown; -1 when none is, and 0 where stock's own cannot be told apart here. */
static int committed(void)
{
#if FM_GUIDE_CHOICE_SWITCH
    if (!FM_GuideChoice_shown()) return FM_STOCK_DISPLAY_GUIDE_NONE;
#endif
    if (shape_guide >= SHAPE_GUIDE_FIRST) return shape_guide;
#if FM_GUIDE_CHOICE_COMMIT
    switch (FM_GuideChoice_saved()) {
    case FM_GUIDE_GRID_24: return FM_STOCK_DISPLAY_GUIDE_GRID_24;
    case FM_GUIDE_HD_FRAMING: return FM_STOCK_DISPLAY_GUIDE_HD_FRAMING;
    default: return FM_STOCK_DISPLAY_GUIDE_GRID_9;
    }
#else
    return FM_STOCK_DISPLAY_GUIDE_STOCK;
#endif
}

/* An action keeps its option's value, which is the guide itself, not its place in the list. */
static int read_guide(uint32_t item) { (void)item; return committed(); }

static void choose(int guide)
{
    shape_guide = guide;
    FM_NativeSettingsRequestSave(&shape_settings, 0);
}

static enum FM_Result write_guide(uint32_t item, int guide)
{
    (void)item;
#if FM_GUIDE_CHOICE_COMMIT
    if (guide >= FM_STOCK_DISPLAY_GUIDE_GRID_9 && guide <= FM_STOCK_DISPLAY_GUIDE_HD_FRAMING &&
        !FM_GuideChoice_commit(guide == FM_STOCK_DISPLAY_GUIDE_GRID_24 ? FM_GUIDE_GRID_24 :
                                     guide == FM_STOCK_DISPLAY_GUIDE_HD_FRAMING ? FM_GUIDE_HD_FRAMING :
                                                                                  FM_GUIDE_GRID_9))
        return FM_Result_REJECTED;
#endif
#if FM_GUIDE_CHOICE_SWITCH
    FM_GuideChoice_show(guide != FM_STOCK_DISPLAY_GUIDE_NONE);
    if (guide == FM_STOCK_DISPLAY_GUIDE_NONE) return FM_Result_DONE;
#endif
    choose(guide >= SHAPE_GUIDE_FIRST ? guide : -1);
#if FM_GUIDE_CHOICE_ROWS
    FM_GuideChoice_changed();
#endif
    return FM_Result_DONE;
}

static enum FM_Result preview_guide(uint32_t item, int guide)
{
    (void)item;
    shape_preview_guide(guide);
    return FM_Result_DONE;
}
static void end_preview(uint32_t item) { (void)item; shape_preview_end(); }

#ifdef XPP_MENU_SHORT_TITLES
#define GUIDELINE_TITLE "FRAMING GUIDE"
#else
#define GUIDELINE_TITLE "FRAMING GUIDELINE"
#endif
FM_ACTION(shape_guideline, .label = GUIDELINE_TITLE, .name = "framing_guideline",
          .read = read_guide, .write = write_guide, FM_CHOICES(guides),
          .preview = preview_guide, .preview_end = end_preview,
          .assign = FM_ASSIGN_FN, .short_label = "GUIDELINE");
FM_MENU(shape_guideline, VALUE(shape_guideline));
/* DESQUEEZE JPEG keeps key 5. */
FM_MENU_ATTACH(shape_guideline, IN(shape), ORDER(6));
#if FM_GUIDE_CHOICE_SWITCH
/* The same choices in place of stock's own list. */
FM_MENU(shape_guideline_setup, VALUE(shape_guideline));
FM_MENU_ATTACH(shape_guideline_setup, OPTIONAL(REPLACE(setup.framing_guideline)));
#endif

/* A button steps through the same choices. */
FM_ACTION(next_framing_guideline, .label = "NEXT FRAMING GUIDELINE",
          .read = read_guide, .write = write_guide, FM_CHOICES(guides), .assign = FM_ASSIGN_CONTROL);

#if FM_GUIDE_CHOICE_READ
/* The saved section also names stock's own guide. */
static enum shape_stock_guide_choice read_stock_guide(void)
{
    const enum FM_FramingGuide guide = FM_GuideChoice_saved();
    return guide == FM_GUIDE_GRID_24 ? SHAPE_STOCK_GRID_24 :
        guide == FM_GUIDE_HD_FRAMING ? SHAPE_STOCK_HD_FRAMING : SHAPE_STOCK_GRID_9;
}
#if FM_GUIDE_CHOICE_SWITCH
static void restore_stock_guide(enum shape_stock_guide_choice guide)
{
    FM_GuideChoice_restore(guide == SHAPE_STOCK_GRID_24 ? FM_GUIDE_GRID_24 :
                                 guide == SHAPE_STOCK_HD_FRAMING ? FM_GUIDE_HD_FRAMING : FM_GUIDE_GRID_9);
}
static const struct shape_stock_guide stock_guide = {read_stock_guide, restore_stock_guide};
#else
/* The camera's own storage keeps it. */
static const struct shape_stock_guide stock_guide = {read_stock_guide, 0};
#endif
#endif

#if FM_GUIDE_CHOICE_ROWS
/* The added guides are also rows of stock's own list. */
static int added_guide(void)
{
    return !FM_FEATURE_HIDDEN() && shape_guide >= SHAPE_GUIDE_FIRST ? shape_guide - SHAPE_GUIDE_FIRST : -1;
}
static void choose_added(int added) { choose(added < 0 ? -1 : SHAPE_GUIDE_FIRST + added); }
static const struct FM_StockFramingGuideRowsOwner added_rows = {added_guide, choose_added};
#endif

static void enroll(void)
{
#if FM_GUIDE_CHOICE_READ
    shape_register_stock_guide(&stock_guide);
#endif
    shape_register(SHAPE_GUIDELINE);
#if FM_GUIDE_CHOICE_ROWS
    (void)FM_GuideChoice_addRows(&added_rows);
#endif
}
FM_ON(FM_BootScreenOn, enroll);

static void answer(const struct FM_StockDisplayFramingQuery *query) { shape_answer_framing(query); }
FM_ON(FM_StockDisplayFramingQuery, answer);
#endif
