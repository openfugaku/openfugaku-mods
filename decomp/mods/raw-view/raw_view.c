/* RAW VIEW: live view shows how close the brightest areas are to losing
 * detail in the RAW file, with a badge on the shooting display while it is
 * on. The Fn button toggles it on each press, matching stock DOF preview. */
#include "fm_action_declare.h"
#include "fm_camera_state.h"
#include "fm_development_headroom.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_stock_display_status.h"
#include "raw_view.h"
#include "raw_view_icon.h"

FM_FEATURE(RAW_VIEW_NAME);

volatile int raw_view_enabled;
/* The camera did not take the last refresh; ask again when it is shooting. */
static int refresh_pending;

/* A hidden RAW VIEW is off. */
int raw_view_is_enabled(void)
{
    return raw_view_enabled != 0 && !FM_FEATURE_HIDDEN();
}

static void show(void)
{
    int on = raw_view_is_enabled();
    FM_Development_setHeadroomView(on);
    FM_StockDisplay_setStatusIcon(on ? RAW_VIEW_STATUS_ICON : 0);
}

void raw_view_set_enabled(int enabled)
{
    raw_view_enabled = !!enabled;
    show();
}

static void refresh(void) { refresh_pending = FM_Development_refreshHeadroomView() != 0; }

static int ready(uint32_t item)
{
    (void)item;
    return FM_Development_headroomViewReady();
}

static void toggle(uint32_t item)
{
    int before;
    (void)item;
    before = raw_view_is_enabled();
    raw_view_set_enabled(!before);
    if (FM_Development_refreshHeadroomView()) raw_view_set_enabled(before);
}
/* .fn_after: stock's PREVIEW DEPTH OF FIELD. */
FM_ACTION(raw_view, .label = RAW_VIEW_NAME, .run = toggle, .enabled = ready,
          .assign = FM_ASSIGN_FN | FM_ASSIGN_CONTROL, .fn_after = 5);

/* Hiding RAW VIEW while it is on returns the live view to stock. */
static void features_changed(void)
{
    show();
    if (raw_view_enabled) refresh();
}
FM_ON(FM_FeaturesChanged, features_changed);

static void state_changed(void)
{
    if (refresh_pending && FM_CameraState_mode() == FM_CAMERA_STATE_REC) refresh();
}
FM_ON(FM_CameraStateChanged, state_changed);

#if defined(A7_CARD_TARGET)
/* These bodies' SCREEN SET-UP also has the row. */
static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    show();
    refresh();
}
static const struct FM_ActionChoiceDeclaration choices[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};
FM_ACTION(raw_view_assist, .label = RAW_VIEW_NAME, .value = &raw_view_enabled,
          FM_CHOICES(choices), .changed = changed);
FM_MENU(raw_view_assist, VALUE(raw_view_assist));
FM_MENU_ATTACH(raw_view_assist, IN(screen_setup), ORDER(288));
#endif
