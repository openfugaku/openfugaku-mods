/* Zone focus: the depth-of-field readout, its settings and SET HYPERFOCAL. */
#ifndef ZONE_FOCUS_H
#define ZONE_FOCUS_H

#include "x70_settings.h"
#include "readout.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

/* Settings, as the menu rows and SETTINGS.JSN [zone_focus] hold them. */
enum { ZONE_COC_STANDARD, ZONE_COC_STRICT, ZONE_COC_COUNT };
extern volatile int zone_enabled, zone_in_af, zone_coc, zone_feet;
extern struct x70_settings_file zone_settings;

/* What the last overlay render drew, for tests and diagnostics. */
struct zone_view {
    unsigned int draws, drawn;
    int pulses;                         /* the lens position, in its own units */
    unsigned int n100, coc_um, focal_tenths;
    struct FM_DepthOfField zone;
};
extern struct zone_view zone_view;
extern char zone_text[ZONE_TEXT];
extern unsigned int zone_requests, zone_accepted;

/* zone.c: the circle of confusion chosen, for the picture as it is cropped,
 * and what follows a change of a setting. */
unsigned int zone_coc_um(void);
void zone_changed(void);

/* draw.c: the readout, at the end of every drawing of the shooting display. */
void zone_draw(void);

#endif
