/* FRAMING GUIDELINE on X-Processor Pro bodies whose stock lists are located: stock's three guides
 * and, below them, the added ones. The stock setting always keeps one of its three keys, so it is
 * the guide the camera has without the SD card. */
#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_stock_framing_guide_rows.h"
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_stock.h"
#include "xpp_stock_feel_icons.h"

enum {
    FRAMING_SETTING = XPP_SETP_OSD_FRAME,
    /* The rows' keys, after stock's 0, 1 and 3. */
    FIRST_GUIDE = 4,
    LAST_GUIDE = FIRST_GUIDE + FM_STOCK_FRAMING_GUIDE_ROWS - 1,
};

static const unsigned int stock_keys[] = {
    [FM_GUIDE_GRID_9] = 0, [FM_GUIDE_HD_FRAMING] = 1, [FM_GUIDE_GRID_24] = 3,
};
enum { STOCK_GUIDES = sizeof stock_keys / sizeof *stock_keys };

static const unsigned int icons[FM_STOCK_FRAMING_GUIDE_ROWS] = {
    FM_STOCK_ICON(golden_ratio_value),
    FM_STOCK_ICON(golden_spiral_bottom_left_value),
    FM_STOCK_ICON(golden_spiral_bottom_right_value),
    FM_STOCK_ICON(golden_spiral_top_left_value),
    FM_STOCK_ICON(golden_spiral_top_right_value),
    FM_STOCK_ICON(dynamic_symmetry_value),
};

XPP_MENU_TEXT(framing_golden_ratio_text, "GOLDEN RATIO");
XPP_MENU_TEXT(framing_spiral_bottom_left_text, "SPIRAL BOTTOM LEFT");
XPP_MENU_TEXT(framing_spiral_bottom_right_text, "SPIRAL BOTTOM RIGHT");
XPP_MENU_TEXT(framing_spiral_top_left_text, "SPIRAL TOP LEFT");
XPP_MENU_TEXT(framing_spiral_top_right_text, "SPIRAL TOP RIGHT");
XPP_MENU_TEXT(framing_dynamic_symmetry_text, "DYNAMIC SYMMETRY");

static unsigned int mutable_likes[FM_STOCK_FRAMING_GUIDE_ROWS] = { 0, 0, 0, 0, 0, 0 };
static const struct xpp_menu_stock_label popup_labels[FM_STOCK_FRAMING_GUIDE_ROWS] = {
    { .text = &framing_golden_ratio_text, .icon = FM_STOCK_ICON(golden_ratio_value) },
    { .text = &framing_spiral_bottom_left_text, .icon = FM_STOCK_ICON(golden_spiral_bottom_left_value) },
    { .text = &framing_spiral_bottom_right_text, .icon = FM_STOCK_ICON(golden_spiral_bottom_right_value) },
    { .text = &framing_spiral_top_left_text, .icon = FM_STOCK_ICON(golden_spiral_top_left_value) },
    { .text = &framing_spiral_top_right_text, .icon = FM_STOCK_ICON(golden_spiral_top_right_value) },
    { .text = &framing_dynamic_symmetry_text, .icon = FM_STOCK_ICON(dynamic_symmetry_value) },
};
/* What a saved custom setting names them by. */
static const char *const choice_names[FM_STOCK_FRAMING_GUIDE_ROWS] = {
    "golden_ratio", "golden_spiral_bottom_left", "golden_spiral_bottom_right",
    "golden_spiral_top_left", "golden_spiral_top_right", "dynamic_symmetry",
};

XPP_MENU_STOCK_ROWS(framing_guideline_rows, framing_guideline, FIRST_GUIDE,
                    mutable_likes, popup_labels);

static const struct FM_StockFramingGuideRowsOwner *owner;
static int selected(void) { return owner ? owner->selected() : -1; }

static void sync_likes(void)
{
    unsigned int stock = x70_settings_current_stock(FRAMING_SETTING);
    unsigned int i;
    /* The stock-row copier needs a valid native template during menu setup. */
    for (i = 0; i < STOCK_GUIDES && stock_keys[i] != stock; ++i) {}
    if (i == STOCK_GUIDES) return;
    for (i = 0; i < FM_STOCK_FRAMING_GUIDE_ROWS; ++i) mutable_likes[i] = stock;
}

bool FM_StockFramingGuideRows_commit(enum FM_FramingGuide guide)
{
    if ((unsigned int)guide >= STOCK_GUIDES) return false;
    x70_settings_apply_stock(FRAMING_SETTING, stock_keys[guide]);
    sync_likes();
    return true;
}

static unsigned int choice_current(void *context)
{
    const int added = selected();
    (void)context;
    sync_likes();
    return added >= 0 ? (unsigned int)(FIRST_GUIDE + added) : X70_MOD_VALUE_NONE;
}

static void choice_apply(void *context, unsigned int key)
{
    (void)context;
    if (key < FIRST_GUIDE || key > LAST_GUIDE || !owner) return;
    owner->choose((int)(key - FIRST_GUIDE));
    sync_likes();
}

static void choice_clear(void *context, unsigned int key)
{
    (void)context;
    (void)key;
    if (owner) owner->choose(-1);
    sync_likes();
}

X70_STOCK_CHOICE(framing_guideline_choice, FRAMING_SETTING, FIRST_GUIDE,
                 "framing_guideline", choice_names,
                 .current = choice_current,
                 .apply = choice_apply,
                 .clear = choice_clear);
volatile int framing_guideline_choice_status = -2;

bool FM_StockFramingGuideRows_add(const struct FM_StockFramingGuideRowsOwner *added)
{
    owner = added;
    framing_guideline_choice_status = framing_guideline_choice_register();
    return framing_guideline_choice_status == 0;
}

void FM_StockFramingGuideRows_changed(void)
{
    sync_likes();
    x70_stock_choice_changed(FRAMING_SETTING);
}

/* The picture of an added guide in force, for the value cell of stock's own row (lib/menu). */
unsigned int FM_Framing_menuValueIcon(void)
{
    const int added = selected();
    return added >= 0 && added < FM_STOCK_FRAMING_GUIDE_ROWS ? icons[added] : 0;
}

#ifdef FM_XT20_STOCK_MENU
/* The stock getter behind x70_settings_current_stock lives in segment 6. A boot event can run
 * before that segment is unpacked (the SD loader delivers every boot event at kernel handoff),
 * and before stock restores its saved settings, so the likes follow the stock grid from the
 * first REC or menu screen on, and after every change made here. */
static void sync_likes_on_screen(void)
{
    int mode = FM_CameraState_mode();
    if (mode == FM_CAMERA_STATE_REC || FM_CameraState_setupMode(mode)) sync_likes();
}
FM_ON(FM_CameraStateChanged, sync_likes_on_screen);
#endif
