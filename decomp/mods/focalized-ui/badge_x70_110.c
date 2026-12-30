#include "resources.h"
#include "assets.h"

#include "ui/menus/overlay_menu_ui_state.h"

#define FOCALIZED_SHOOTING_BADGE_TITLE FOCALIZED_RESOURCE_SHOOTING_MENU_TITLE

/* The shooting menu's mode badge, measured by tracing stock rather than read from
 * its switch (the decomp's ladder does not match the draws). With the overlay
 * mode written to each value 0 to 40 and STOCK_SHOOTING_READY redrawn in the
 * emulator, stock drew a red cell at x 90-165, y 7-41 (720x480) for these modes:
 * 33 and 37 show P, 34 shows S, 35 shows A and 36 shows M. The letters match
 * stock's icon glyphs U+F02F, U+F030, U+F02D and U+F02E, identified by rendering
 * each candidate in the same cell. Every other mode draws a scene bitmap or no
 * cell; those show no badge, because stock's bitmap keeps its black cell opaque. */
unsigned int Focalized_x70TabBadgeGlyph(unsigned int title)
{
    if (title != FOCALIZED_SHOOTING_BADGE_TITLE || !ov48_ui.value) return 0;
    switch (ov48_ui.value->mode) {
    case 33:
    case 37: return FOCALIZED_BADGE_GLYPH_PROGRAM;
    case 34: return FOCALIZED_BADGE_GLYPH_SHUTTER_PRIORITY;
    case 35: return FOCALIZED_BADGE_GLYPH_APERTURE_PRIORITY;
    case 36: return FOCALIZED_BADGE_GLYPH_MANUAL;
    default: return 0;
    }
}
