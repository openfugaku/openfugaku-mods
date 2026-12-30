#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The color pass's tables on a body whose arena is taken per run: lent beside
 * it (about 65 KB, 64-byte aligned), built from the shot's look, and gone with
 * the run. A setting changed meanwhile publishes levels only, so tables in use
 * never change. */
#include "../include/xpp_still.h"
#include "../include/xpp_still_color.h"
#include "x70_color_chrome_setting.h"

/* For the checks: the lent tables, 0 between runs, and the look they hold;
 * shots that had none; bindings that ended. */
struct x70_chrome_tables *volatile color_chrome_tables;
volatile unsigned int color_chrome_ready, color_chrome_applying, color_chrome_table_failed, color_chrome_tables_freed;

void FM_StillColorLend(void *tables)
{
    if (!tables && color_chrome_tables)
        ++color_chrome_tables_freed;
    color_chrome_tables = tables;
    color_chrome_ready = 0;
    color_chrome_applying = 0;
}

FM_StillColorLook FM_XppColorChosen;

void FM_StillColorChosen(const FM_StillColorLook *look)
{
    FM_XppColorChosen = *look;
    xpp_still_arena_changed();
}

const struct x70_chrome_tables *FM_XppColorPin(const FM_StillColorLook *look)
{
    struct x70_chrome_config config;
    struct x70_chrome_tables *tables = color_chrome_tables;
    if (!tables) {
        ++color_chrome_table_failed;
        return NULL;
    }
    if (x70_chrome_setting(look->bank, x70_chrome_family_law(look->family), (unsigned int)look->effect,
                           (unsigned int)look->blue, &config) != 1 ||
        x70_chrome_prepare(&config, tables) || !tables->ready)
        return NULL;
    color_chrome_ready = look->bank | (unsigned int)look->effect << 4 | (unsigned int)look->blue << 8 | 1u << 16;
    color_chrome_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    return tables;
}

void FM_XppColorUnpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    color_chrome_applying = 0;
}
