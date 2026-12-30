/* DIGITAL FOCAL LENGTH: the steps of the camera's digital teleconverter, named by their
 * 35 mm-equivalent focal lengths. Where stock forgets the step, its own row carries the names,
 * remember.c keeps the choice and a button can step through it; where stock keeps the step, the mod
 * is a row of its own over the stock setting. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_feature_events.h"
#include "fm_features.h"
#include "fm_focal_length_names.h"
#include "fm_menu_declare.h"
#include "fm_stock_focal_length.h"

FM_FEATURE("DIGITAL FOCAL LENGTH");

#if FM_STOCK_FOCAL_LENGTH_FORGOTTEN
/* With the WIDE CONVERSION LENS on, the native angle is 21mm. */
static bool shown(void) { return !FM_FEATURE_HIDDEN(); }
static const struct FM_StockFocalLengthNames names = {FM_N("DIGITAL FOCAL LENGTH"), "28mm", "21mm", shown};
static void name_stock_row(void) { FM_FocalLengthNames_set(&names); }
FM_ON(FM_BootSettings, name_stock_row);
FM_ON(FM_FeaturesChanged, FM_FocalLengthNames_refresh);

unsigned int focal_length_action_presses;

/* Each press steps 28mm, 35mm, 50mm and back to 28mm through the stock setting, so the choice
 * is saved and restored as a menu choice is. Where stock disables the teleconverter the press is
 * still the action's, so the button's stock function does not run, and the choice stays. */
static void cycle(uint32_t item)
{
    const int step = FM_StockFocalLength_applied();
    (void)item;
    if (!FM_StockFocalLength_available()) return;
    if (FM_StockFocalLength_apply(step < 0 || step >= FM_STOCK_FOCAL_LENGTH_STEPS - 1 ?
                                      0u : (unsigned int)step + 1u) == FM_SETTING_SYNC_COMMITTED)
        ++focal_length_action_presses;
}

FM_ACTION(digital_focal_length, .label = "DIGITAL FOCAL LENGTH", .run = cycle,
          .assign = FM_ASSIGN_FN | FM_ASSIGN_CONTROL);

#elif FM_STOCK_FOCAL_LENGTH_STEPS
#define CHOICES(first, second, third) {first, 0, 0, first}, {second, 1, 0, second}, {third, 2, 0, third}
#define CHOICES_OF(names) CHOICES(names)
static const struct FM_ActionChoiceDeclaration choices[] = {CHOICES_OF(FM_STOCK_FOCAL_LENGTH_NAMES)};

static int read_step(uint32_t item)
{
    const int step = FM_StockFocalLength_saved();
    (void)item;
    return step < 0 ? 0 : step;
}

static enum FM_Result write_step(uint32_t item, int step)
{
    (void)item;
    return FM_StockFocalLength_apply((unsigned int)step) == FM_SETTING_SYNC_COMMITTED ?
        FM_Result_DONE : FM_Result_REJECTED;
}

static int enabled(uint32_t item)
{
    (void)item;
    return FM_StockFocalLength_available();
}

FM_ACTION(digital_focal_length, .label = "FOCAL LENGTH", .read = read_step, .write = write_step,
          .enabled = enabled, FM_CHOICES(choices));
FM_MENU(digital_focal_length, VALUE(digital_focal_length));
FM_MENU_ATTACH(digital_focal_length, IN(shape), ORDER(9));
#endif
