/* ZONE FOCUS preferences and the SET HYPERFOCAL button action. */
#include "fm_action_declare.h"
#include "fm_fujimod_page.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "fm_focus_hyperfocal.h"
#include "fm_focus_preset.h"
#include "zone.h"

static const struct FM_ActionChoiceDeclaration off_on[] = {{"OFF", 0}, {"ON", 1}};
static const struct FM_ActionChoiceDeclaration coc_choices[] = {
    {"STANDARD 0.020", ZONE_COC_STANDARD}, {"STRICT 0.015", ZONE_COC_STRICT}
};
static const struct FM_ActionChoiceDeclaration unit_choices[] = {{"METERS", 0}, {"FEET", 1}};

void ZoneFocus_pageText(struct FM_Text *out)
{
    const char *text = READ(zone_enabled) ? "ON" : "OFF";
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}

static void row_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    zone_changed();
}

FM_ACTION(zone_readout, .label = "ZONE READOUT", .value = &zone_enabled,
          FM_CHOICES(off_on), .changed = row_changed, .settings = &zone_settings,
          .assign = FM_ASSIGN_WORDED);
FM_ACTION(zone_in_af, .label = "SHOW IN AF", .value = &zone_in_af,
          FM_CHOICES(off_on), .changed = row_changed, .settings = &zone_settings,
          .assign = FM_ASSIGN_WORDED);
FM_ACTION(zone_coc, .label = "CIRCLE OF CONFUSION", .value = &zone_coc,
          FM_CHOICES(coc_choices), .changed = row_changed, .settings = &zone_settings,
          .assign = FM_ASSIGN_WORDED);
FM_ACTION(zone_units, .label = "UNITS", .value = &zone_feet,
          FM_CHOICES(unit_choices), .changed = row_changed, .settings = &zone_settings,
          .assign = FM_ASSIGN_WORDED);

FM_MENU(zone_focus, PAGE("ZONE FOCUS", TEXT(ZoneFocus_pageText)));
/* Below SNAP FOCUS where stock's menu has a focus tab. The ORDERs are the
 * row's old keys there and on the FUJIMOD page. */
#if defined(XP4_TARGET)
FM_MENU_ATTACH(zone_focus, IN(setup), ORDER(371), SET_UP_RESET);    /* AF/MF SETTING takes no page there */
#elif defined(A7_CARD_TARGET)
FM_MENU_ATTACH(zone_focus, OPTIONAL(AFTER(shooting.mf_assist)), ORDER(421));
#else
FM_MENU_ATTACH(zone_focus, IN(fujimod_page), ORDER(6));
#endif
FM_MENU(zone_readout, VALUE(zone_readout));
FM_MENU_ATTACH(zone_readout, IN(zone_focus), ORDER(1));
FM_MENU(zone_in_af, VALUE(zone_in_af));
FM_MENU_ATTACH(zone_in_af, IN(zone_focus), ORDER(2));
FM_MENU(zone_coc, VALUE(zone_coc));
FM_MENU_ATTACH(zone_coc, IN(zone_focus), ORDER(3));
FM_MENU(zone_units, VALUE(zone_units));
FM_MENU_ATTACH(zone_units, IN(zone_focus), ORDER(4));

/* SET HYPERFOCAL: one snap-focus move to the hyperfocal distance of the
 * aperture the display shows. Manual focus and idle shooting, as SNAP FOCUS. */
static void set_hyperfocal(uint32_t item)
{
    (void)item;
    zone_requests++;
    zone_changed();
    if (FM_FocusHyperfocal_request())
        zone_accepted++;
}

/* Where a press is one request to stock, it is stock's own in autofocus. */
static int hyperfocal_ready(uint32_t item)
{
    (void)item;
    return !FM_FEATURE_HIDDEN() && (FM_FocusPreset_tracksPosition() || FM_FocusPreset_modeOk());
}
#if defined(XP4_TARGET)
#define BUTTON_PLACES FM_ASSIGN_CONTROL
#else
#define BUTTON_PLACES FM_ASSIGN_FN | FM_ASSIGN_CONTROL
#endif
FM_ACTION(set_hyperfocal, .label = "SET HYPERFOCAL", .run = set_hyperfocal,
          .enabled = hyperfocal_ready, .assign = BUTTON_PLACES);

FM_FEATURE("ZONE FOCUS");
