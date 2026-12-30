#include "api.h"
#include "fm_xp5_aspect_access.h"
#include "stock_settings_xp5_aspect_access_target.generated.h"

_Static_assert(STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LIST_CALLER_FIRST <
               STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LIST_CALLER_END,
               "The stock list caller range must be ordered");

extern const volatile uint32_t ui_record_mode;

/* Stock's movie value of ui_record_mode, the one ui_aspect_sync_setting tests. */
enum { RECORD_MODE_MOVIE = 0x2d };

bool FM_Xp5Aspect_isMovie(void)
{
    return ui_record_mode == RECORD_MODE_MOVIE;
}

void FM_Xp5Aspect_applyStock(uint32_t code)
{
    ui_aspect_apply(code);
    ui_aspect_sync_setting();
    settings_apply_after_write(0);
    /* Send the input block to the record task, as stock's setting changes do.
     * Without this, live view and captures keep the previous aspect until a
     * menu closes. */
    ui_rec_setparam();
}

void FM_Xp5Aspect_storeStock(void)
{
    ui_aspect_sync_setting();
}

uint32_t FM_Xp5Aspect_activeCode(void)
{
    return ui_still_aspect;
}

/* Where stock applies an IMAGE SIZE row. The same function also applies an aspect
 * for IMAGE QUALITY, which repeats the one in use, and for the movie size: those
 * calls are not a pick and stay outside the range. */
bool FM_Xp5Aspect_isListCaller(uintptr_t caller)
{
    return caller >= STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LIST_CALLER_FIRST &&
           caller < STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LIST_CALLER_END;
}

uint64_t FM_Xp5Aspect_contrast(void)
{
    return aspect_display_get_setting(STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_CONTRAST_SETTING);
}

bool FM_Xp5Aspect_largeClassicPicture(void)
{
    return aspect_display_get_setting(STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LARGE_CLASSIC_SETTING) ==
           STOCK_SETTINGS_XP5_ASPECT_ACCESS_ASPECT_LARGE_CLASSIC_VALUE;
}
