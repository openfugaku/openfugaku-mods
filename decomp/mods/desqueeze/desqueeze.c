/* DESQUEEZE: the live view shown at the shape an anamorphic adapter's picture has once it is
 * corrected. */
#include "fm_action_declare.h"
#include "fm_desqueeze_choices.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_screen_live_stretch.h"
#include "shape_aspect.h"

FM_FEATURE("DESQUEEZE");

/* A body that cannot reshape its live view shows no row and keeps the saved factor. */
#if FM_SCREEN_STRETCHES_LIVE
#ifdef FM_XT20_STOCK_MENU
#define CHOICE(caption, native_caption, value, name) {native_caption, value, 0, name},
#else
#define CHOICE(caption, native_caption, value, name) {caption, value, 0, name},
#endif
static const struct FM_ActionChoiceDeclaration factors[] = {FM_DESQUEEZE_CHOICES(CHOICE)};
FM_ACTION(shape_desqueeze, .label = "DESQUEEZE", .value = &shape_desqueeze,
          FM_CHOICES(factors), .settings = &shape_settings, .assign = FM_ASSIGN_WORDED);
FM_MENU(shape_desqueeze, VALUE(shape_desqueeze));
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_LIVE_VIEW_ON_SHAPE_PAGE)
FM_MENU_ATTACH(shape_desqueeze, AFTER(shooting.mount_adaptor_setting));
#else
/* After ASPECT RATIO and SURROUND VIEW. */
FM_MENU_ATTACH(shape_desqueeze, IN(shape), ORDER(4));
#endif

static void enroll(void)
{
    shape_register(SHAPE_DESQUEEZE);
    FM_Screen_setLiveStretch(shape_desqueeze_ratio);
}
FM_ON(FM_BootScreenOn, enroll);
#endif
