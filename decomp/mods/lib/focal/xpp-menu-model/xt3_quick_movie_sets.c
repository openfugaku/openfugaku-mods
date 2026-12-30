/* The Q model on the X-T4 2.12: stock keeps one set of Q slots per tile count (EDIT/SAVE QUICK MENU's 16 to 4
 * SLOTS), and another such group for the movie position, whose slots hold functions of a list of their own. One stock
 * routine names the set in use, as on the X-S10 (quick_slot_set_stock.c). The lib.json "xpp" "target_sources" wiring
 * builds this file on xt4-212, for quick_slot_set_*.c and xt3_quick_movie*.c. */
#include "quick_slot_set.h"
#include "focal_xt3_quick_model.h"
#include "xpp_menu_lists.h"

extern volatile unsigned char input_record_mode;
/* The key of the tile count setting, the set's tile count and its first slot property, of the movie position's sets
 * or the still pictures'. */
extern void quick_slot_set(unsigned char *count_key, unsigned int *tiles, unsigned short *first_property,
                           unsigned int movie);
extern const struct menu_table quick_movie_item_table;

static unsigned int movie_position(void) { return input_record_mode == FOCAL_XT3_RECORD_MODE_MOVIE; }

unsigned int Focalized_xt3QuickSlotSet(unsigned int *first_property)
{
    unsigned char count_key = 0;
    unsigned int tiles = 0;
    unsigned short first = (unsigned short)*first_property;
    quick_slot_set(&count_key, &tiles, &first, movie_position());
    *first_property = first;
    return tiles;
}

const struct menu_table *Focal_xt3QuickMovieList(void) { return movie_position() ? &quick_movie_item_table : 0; }

/* A slot's function has its own number in each position. */
unsigned int Focal_xt3QuickMovieItem(unsigned int item) { return item; }

/* The settings whose values only Q lists: the movie position's SELECT CUSTOM SETTING, S.S. (MOVIE OPTIMIZED CONTROL),
 * and the color temperature that WHITE BALANCE K takes, still and movie. */
enum {
    PROPERTY_CUSTOM_MOVIE = 0xc8,
    PROPERTY_OPTIMIZED_CONTROL = 0x5c3,
    PROPERTY_SHUTTER_MOVIE = 0x5c4,
    PROPERTY_ISO_MOVIE = 0x4f3,
    PROPERTY_KELVIN = 0x3b1,
    PROPERTY_KELVIN_MOVIE = 0x3b2,
};

int Focal_xt3QuickIsMoviePopupProperty(unsigned int property)
{
    return property == PROPERTY_CUSTOM_MOVIE || property == PROPERTY_SHUTTER_MOVIE ||
           property == PROPERTY_KELVIN || property == PROPERTY_KELVIN_MOVIE;
}

/* Stock's tile builder (0x02042640) fills these two popups each time its Q opens: the shutter speeds with their ASCII
 * in value word 4, and 2500 to 10000 K in steps of 10, whose key is the value. */
extern void quick_shutter_popup_fill(const struct menu_table *popup);
extern void quick_kelvin_popup_fill(const struct menu_table *popup);

enum Focal_Xt3QuickWords Focal_xt3QuickWords(const struct menu_table *popup)
{
    switch (popup->property) {
    case PROPERTY_SHUTTER_MOVIE:
        quick_shutter_popup_fill(popup);
        return FOCAL_XT3_QUICK_ASCII;
    case PROPERTY_KELVIN:
    case PROPERTY_KELVIN_MOVIE:
        quick_kelvin_popup_fill(popup);
        return FOCAL_XT3_QUICK_NUMBER;
    default:
        return FOCAL_XT3_QUICK_ARTWORK;
    }
}

/* The still pictures' selection and the last one confirmed, then the movie position's two. */
extern volatile unsigned char custom_setting_selected[4];

unsigned int Focal_xt3QuickCustomProperty(void)
{
    return movie_position() ? PROPERTY_CUSTOM_MOVIE : FOCAL_XP4_PROPERTY_CUSTOM_SELECT;
}

volatile unsigned char *Focal_xt3QuickCustomHeld(void) { return &custom_setting_selected[movie_position() ? 2 : 0]; }

extern void custom_setting_base_copy(unsigned int operation, unsigned int property);
void Focal_xt3QuickCustomBaseCopy(void)
{
    enum { COPY_ALL = 1 };
    custom_setting_base_copy(COPY_ALL, 0);
}

/* S.S. (MOVIE OPTIMIZED CONTROL) is no menu row: a dial step of stock's Q records UI_EXE 0x31, the command of the live
 * view's own shutter speed dial, and its executer applies the command's property. With Q up it also stores the speed in
 * the property of the set in use (0x613 or 0x614), which it does by looking at the menu node: done here, Focal has none. */
extern unsigned int setp_get(unsigned int property, unsigned int index);
extern void setp_set(unsigned int property, unsigned int value, unsigned int index);
extern void setp_apply_row(unsigned int property, unsigned int key);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int from, unsigned int to);
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d);
extern int movie_shutter_preset(void);
extern unsigned int movie_shutter_property(unsigned int set, unsigned int mode);
extern volatile unsigned char movie_control_set;

/* S.S. and ISO follow the camera's dials unless MOVIE OPTIMIZED CONTROL is on. */
int Focal_xt3QuickMovieFixed(unsigned int property)
{
    return (property == PROPERTY_SHUTTER_MOVIE || property == PROPERTY_ISO_MOVIE) && movie_position() &&
           setp_get(PROPERTY_OPTIMIZED_CONTROL, 0) != 1;
}

/* The shutter speed in stock's INPUT: 0 and 3 are AUTO. */
extern volatile unsigned int input_shutter_speed;

int Focal_xt3QuickMovieHeld(unsigned int property, unsigned int *key)
{
    enum { SPEED_AUTO = 3, NO_ROW = 0x7ffffffe };
    const unsigned int speed = input_shutter_speed;
    if (property != PROPERTY_SHUTTER_MOVIE || Focal_xt3QuickMovieFixed(property)) return 0;
    *key = speed && speed != SPEED_AUTO ? conv_lookup(PROPERTY_SHUTTER_MOVIE, speed, 3, 0) : 0;
    return *key < NO_ROW;
}

int Focal_xt3QuickMovieApply(const unsigned int *row)
{
    enum { EXE_SHUTTER = 0x31, SHUTTER_SPEED = 0x617, SHUTTER_SPEED_PRESET = 0x605, FROM_DIAL = 2 };
    const unsigned int key = row[1];
    unsigned int speed, property;
    int preset;
    if (row[0] != PROPERTY_SHUTTER_MOVIE) return 0;
    speed = conv_lookup(PROPERTY_SHUTTER_MOVIE, key, 0, 3);
    preset = key ? movie_shutter_preset() : 0;
    property = preset ? SHUTTER_SPEED_PRESET : SHUTTER_SPEED;
    ui_exe_record(EXE_SHUTTER, property, speed, key && !preset, key ? FROM_DIAL : 0);
    setp_apply_row(property, speed);
    if (key)
        setp_set(movie_shutter_property(movie_control_set, conv_lookup(PROPERTY_OPTIMIZED_CONTROL,
                                                                       setp_get(PROPERTY_OPTIMIZED_CONTROL, 0), 1, 0)),
                 speed, 0);
    return 1;
}
