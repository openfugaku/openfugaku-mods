/* X-T3 5.11 movie Q-menu item remap and movie-only popup-keys property.
 * The lib.json "xpp" "target_sources" wiring builds this file on xt3-511 and
 * xt3_quick_movie_none.c on xe4-201 and xs10-311, so xt3_quick_model.c names no
 * firmware. Definitions match include/focal_xt3_quick_model.h. */
#include "focal_xt3_quick_model.h"

extern volatile unsigned char input_record_mode;
enum {
    RECORD_MODE_MOVIE = 0x2c,
    PROPERTY_FACE_DETECTION_MOVIE = 1246, /* 0x4de: paired with 0x4dd by 0x01d3f780 */
};

/* X-T3 5.11 quick_tiles_build (0x01d3f830) remaps 12 still QUICK_SELECTABLE_TBL
 * (key 3) item keys to their paired movie items when input_record_mode == 0x2c
 * (0x01d3f8f0..0x01d3f904 -> 0x01d3f780). */
unsigned int Focal_xt3QuickMovieItem(unsigned int item)
{
    if (input_record_mode != RECORD_MODE_MOVIE) return item;
    switch (item) {
    case 0x03: return 0x04; /* prop 0x31a -> 0x31b */
    case 0x1a: return 0x1b; /* prop 0x4dd -> 0x4de */
    case 0x20: return 0x21; /* prop 0x2fc -> 0x2ff */
    case 0x22: return 0x23; /* prop 0x30b -> 0x30c */
    case 0x24: return 0x25; /* prop 0x30d -> 0x316 */
    case 0x29: return 0x2a; /* prop 0x31c -> 0x31d */
    case 0x2b: return 0x2c; /* prop 0x31e -> 0x31f */
    case 0x2d: return 0x2e; /* prop 0x320 -> 0x321 */
    case 0x2f: return 0x30; /* prop 0x28e -> 0x28f */
    case 0x31: return 0x32; /* prop 0x292 -> 0x293 */
    case 0x3d: return 0x3e; /* prop 0x358 -> 0x35e */
    case 0x98: return 0x99; /* prop 0x3e3 -> 0x3e4 */
    default: return item;
    }
}

/* 1 when `property` is a movie-only Q setting with no stock menu row (edits via popup keys). */
int Focal_xt3QuickIsMoviePopupProperty(unsigned int property)
{
    return property == PROPERTY_FACE_DETECTION_MOVIE;
}

const struct menu_table *Focal_xt3QuickMovieList(void) { return 0; }

enum Focal_Xt3QuickWords Focal_xt3QuickWords(const struct menu_table *popup)
{
    (void)popup;
    return FOCAL_XT3_QUICK_ARTWORK;
}

unsigned int Focal_xt3QuickCustomProperty(void) { return FOCAL_XP4_PROPERTY_CUSTOM_SELECT; }
volatile unsigned char *Focal_xt3QuickCustomHeld(void) { return 0; }
void Focal_xt3QuickCustomBaseCopy(void) {}

int Focal_xt3QuickMovieFixed(unsigned int property)
{
    (void)property;
    return 0;
}

int Focal_xt3QuickMovieHeld(unsigned int property, unsigned int *key)
{
    (void)property;
    (void)key;
    return 0;
}
