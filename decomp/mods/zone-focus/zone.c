/* Zone focus state: when the readout shows, the shared circle of confusion
 * and the line buffer's lifetime. lib/focus reads the lens and says when a
 * reading changed (fm_focus_distance.h). */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_focus_distance.h"
#include "fm_focus_preset.h"
#include "zone.h"
#include "zone_font.h"

struct zone_view zone_view;
char zone_text[ZONE_TEXT];
unsigned int zone_requests, zone_accepted;

unsigned int zone_coc_um(void)
{
    unsigned int base = READ(zone_coc) == ZONE_COC_STRICT ? ZONE_COC_STRICT_UM : ZONE_COC_STANDARD_UM;
    unsigned int before, after;

    FM_FocusDistance_enlargement(&before, &after);
    return zone_enlarged_coc_um(base, before, after);
}

/* SET HYPERFOCAL and MF SNAP FOCUS's HYPERFOCAL follow the same circle of
 * confusion as the readout. */
void zone_changed(void)
{
    READ(snap_coc_um) = (int)zone_coc_um();
    FM_FocusDistance_drawAgain();
}

static int wanted(void)
{
    return READ(zone_enabled) && !FM_FEATURE_HIDDEN() && FM_FocusDistance_shooting(READ(zone_in_af));
}

/* The line buffer is held only while the readout shows. */
static int reading_changed(void) { return zone_text_buffer_take(); }
static void hidden(void) { zone_text_buffer_drop(); }

static void start(void)
{
    zone_changed();                     /* holds before the settings are read */
    FM_FocusDistance_start(zone_draw, wanted, reading_changed, hidden);
}
FM_ON(FM_BootScreenOn, start);
