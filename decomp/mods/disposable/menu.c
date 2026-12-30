/* DISPOSABLE: ROLL, RECIPE, START NEW ROLL, RESUME ROLL, END ROLL & RESET and WIND. */
#include "disposable.h"
#include "fm_action_declare.h"
#include "fm_decimal.h"
#include "fm_features.h"
#include "fm_fujimod_page.h"
#include "fm_menu_declare.h"
#include "fm_recipe_slots.h"

FM_FEATURE("DISPOSABLE");

static void copy_text(struct FM_Text *out, const char *text)
{
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}

static void left_text(struct FM_Text *out)
{
    char text[24], *end = FM_putDecimal(text, (unsigned int)disposable.left);
    const char *left = " LEFT";
    while ((*end++ = *left++)) {}
    copy_text(out, text);
}

void Disposable_pageText(struct FM_Text *out)
{
    char size[12] = "OFF";
    if (roll_active(&disposable)) {
        left_text(out);
        return;
    }
    if (disposable.size) (void)FM_putDecimal(size, (unsigned int)disposable.size);
    copy_text(out, size);
}

/* The size is the next roll's. OFF ends the roll in progress once the menu
 * has closed with it (roll.h): some menus apply each choice the cursor
 * passes. */
static const struct FM_ActionChoiceDeclaration roll_choices[] = {
    {"OFF", 0}, {"12", 12}, {"24", 24}, {"27", 27}, {"36", 36}, {"72", 72},
};
static void roll_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    disposable_changed();
}
/* The X-T20's Q menu has artwork for the roll. */
#ifdef FM_XT20_STOCK_MENU
#define ROLL_PLACES FM_ASSIGN_Q
#else
#define ROLL_PLACES 0
#endif
FM_ACTION(disposable_roll, .label = "ROLL", .value = &disposable.size,
          FM_CHOICES(roll_choices), .changed = roll_changed, .settings = &disposable_settings,
          .assign = ROLL_PLACES);

/* RECIPE lists NONE and the recipes in C1 to C7, by name. Its options are
 * computed while the camera runs, so the action names them, and .option_limit
 * keeps the projection from reserving the maximum 999 text entries. */
static const char *const slot_labels[] = {"NONE", "C1", "C2", "C3", "C4", "C5", "C6", "C7"};
static const char *const slot_names[] = {"none", "c1", "c2", "c3", "c4", "c5", "c6", "c7"};
static const char *slot_label(int slot)
{
    const char *name;
    if (slot < 0 || slot > ROLL_SLOTS) return "";
    name = FM_RecipeSlots_name(slot);
    return name ? name : slot_labels[slot];
}
static int slot_count(uint32_t item)
{
    (void)item;
    return ROLL_SLOTS + 1;
}
static void slot_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    out->key = (uint32_t)index;
    out->allowed = true;
    copy_text(&out->caption, slot_label(index));
}
static void slot_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    disposable_recipe_chosen();
}
enum FM_MenuStatus Disposable_recipeStatus(void)
{
    return FM_RecipeSlots_read().present ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
void Disposable_slotText(struct FM_Text *out) { copy_text(out, slot_label(disposable.slot)); }
FM_ACTION(disposable_recipe, .label = "RECIPE", .value = &disposable.slot,
          .count = slot_count, .option = slot_option, .changed = slot_changed,
          .option_limit = ROLL_SLOTS + 1, .option_names = slot_names);

/* WIND: the film starts wound, switched ON or OFF. A body without a dial to
 * wind with lists no row. */
static const struct FM_ActionChoiceDeclaration off_on[] = {{"OFF", 0}, {"ON", 1}};
static void wind_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    disposable.unwound = 0;
    roll_wind_reset(&disposable);
    disposable_changed();
}
enum FM_MenuStatus Disposable_windStatus(void)
{
    return disposable.winder ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
FM_ACTION(disposable_wind, .label = "WIND", .value = &disposable.options[ROLL_WIND],
          FM_CHOICES(off_on), .changed = wind_changed, .settings = &disposable_settings);

static void start_run(uint32_t item)
{
    (void)item;
    disposable_start_roll();
}
void Disposable_startText(struct FM_Text *out)
{
    if (roll_running(&disposable)) left_text(out);
    else copy_text(out, "");
}
FM_ACTION(disposable_start, .label = "START NEW ROLL", .run = start_run);

static void resume_run(uint32_t item)
{
    (void)item;
    disposable_resume_roll();
}
enum FM_MenuStatus Disposable_resumeStatus(void)
{
    return roll_active(&disposable) && disposable.paused ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
FM_ACTION(disposable_resume, .label = "RESUME ROLL", .run = resume_run);

/* END ROLL & RESET asks first, on a page of its own with CANCEL under the cursor. */
static void end_canceled(uint32_t item)
{
    (void)item;
    FM_Menu_back();
}
static void end_confirmed(uint32_t item)
{
    (void)item;
    disposable_reset_roll();
    FM_Menu_back();
}
enum FM_MenuStatus Disposable_endStatus(void)
{
    return roll_active(&disposable) ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
FM_ACTION(disposable_end_cancel, .label = "CANCEL", .run = end_canceled);
FM_ACTION(disposable_end_ok, .label = "OK", .run = end_confirmed);

/* A row of the X100F's menu shows 15 characters. */
#if defined(A7_CARD_TARGET) && !defined(FM_XT20_STOCK_MENU)
#define END_LABEL "END ROLL&RESET"
#else
#define END_LABEL "END ROLL & RESET"
#endif

FM_MENU(disposable, PAGE("DISPOSABLE", TEXT(Disposable_pageText)));
#if defined(FM_XT20_STOCK_MENU)
FM_MENU_ATTACH(disposable, AFTER(shooting.mount_adaptor_setting), ORDER(1));
#elif defined(A7_CARD_TARGET)
FM_MENU_ATTACH(disposable, IN(shooting), ORDER(333));
#else
/* ORDER 5 is the page's old key on the FUJIMOD page. */
FM_MENU_ATTACH(disposable, IN(fujimod_page), ORDER(5));
#endif
FM_MENU(disposable_roll, VALUE(disposable_roll));
FM_MENU_ATTACH(disposable_roll, IN(disposable), ORDER(1));
FM_MENU(disposable_recipe, VALUE(disposable_recipe, TEXT(Disposable_slotText), STATUS(Disposable_recipeStatus)));
FM_MENU_ATTACH(disposable_recipe, IN(disposable), ORDER(2));
FM_MENU(disposable_start, COMMAND(disposable_start, TEXT(Disposable_startText)));
FM_MENU_ATTACH(disposable_start, IN(disposable), ORDER(3));
FM_MENU(disposable_resume, COMMAND(disposable_resume, TEXT(Disposable_pageText), STATUS(Disposable_resumeStatus)));
FM_MENU_ATTACH(disposable_resume, IN(disposable), ORDER(4));
FM_MENU(disposable_end, PAGE(END_LABEL, STATUS(Disposable_endStatus)));
FM_MENU_ATTACH(disposable_end, IN(disposable), ORDER(5));
FM_MENU(disposable_end_cancel, COMMAND(disposable_end_cancel));
FM_MENU_ATTACH(disposable_end_cancel, IN(disposable_end), ORDER(1));
FM_MENU(disposable_end_ok, COMMAND(disposable_end_ok));
FM_MENU_ATTACH(disposable_end_ok, IN(disposable_end), ORDER(2));
FM_MENU(disposable_wind, VALUE(disposable_wind, STATUS(Disposable_windStatus)));
FM_MENU_ATTACH(disposable_wind, IN(disposable), ORDER(6));
