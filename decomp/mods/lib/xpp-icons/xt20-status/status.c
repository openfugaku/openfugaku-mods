/* One hook for the standard LCD's shared film and dynamic range status block.
 * The owning features provide the icons. Stock draws its status first and
 * handles all other screens unchanged. */
#include "x70mod.h"
#include "fm_hook.h"

extern volatile unsigned char ui_mode, menu_open;
extern volatile unsigned short osd_current_screen;
extern int osd_line_object_draw(void *object);
extern const unsigned int rec_film_sprite_object[], rec_dynamic_range_sprite_object[];
extern unsigned int FM_Xt20_recFilmIcon(void) __attribute__((weak));
extern unsigned int FM_Xt20_recRangeIcon(void) __attribute__((weak));

enum {
    REC = 3, STANDARD_LCD = 0x2b,
    OBJECT_BYTES = 0x54, RESOURCE_WORD = 1, OFFSET_X = 10, OFFSET_Y = 11,
};

static void __attribute__((noinline)) draw_icon(const unsigned int *source, unsigned int icon,
                                               unsigned int x, unsigned int y)
{
    unsigned int object[OBJECT_BYTES / 4];
    unsigned int i;
    for (i = 0; i < OBJECT_BYTES / 4; ++i)
        object[i] = source[i];
    object[RESOURCE_WORD] = icon;
    ((unsigned short *)object)[OFFSET_X] = (unsigned short)x;
    ((unsigned short *)object)[OFFSET_Y] = (unsigned short)y;
    osd_line_object_draw(object);
}

typedef void rec_film_status_draw_fn(unsigned int, unsigned int, unsigned int);
void FM_Xt20_recStatus_stock(void);

int FM_Xt20_recStatus(unsigned int *args)
{
    unsigned int film, range;
    if (ui_mode != REC || menu_open || osd_current_screen != STANDARD_LCD)
        return 0;
    film = FM_Xt20_recFilmIcon ? FM_Xt20_recFilmIcon() : 0;
    range = FM_Xt20_recRangeIcon ? FM_Xt20_recRangeIcon() : 0;
    if (!film && !range)
        return 0;
    FM_ENTRY_ARGS_STOCK(FM_Xt20_recStatus, rec_film_status_draw_fn)(args[0], args[1], args[2]);
    if (film)
        draw_icon(rec_film_sprite_object, film, args[0], args[1]);
    if (range)
        draw_icon(rec_dynamic_range_sprite_object, range, args[0], args[1]);
    return 1;
}
FM_HOOK_ENTRY_ARGS(rec_film_status_draw, FM_Xt20_recStatus);
