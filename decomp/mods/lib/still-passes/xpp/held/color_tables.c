#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The color pass's tables on a body that holds the effect arena (about 65 KB,
 * target/xpp_still_kept.h): taken while a look needs them, rebuilt on the UI
 * task when the look changes, and given back when nothing applies (or, when a
 * shot holds them then, after that shot). A shot whose look has no tables yet
 * builds them. Where they come from stock's heap and it refuses, shots go
 * without (status 5). */
#include "../include/xpp_still.h"
#include "../include/xpp_still_color.h"
#include "x70_color_chrome_setting.h"
#include "target/xpp_still_kept.h"

XPP_STILL_KEPT(color, struct x70_chrome_tables)

/* For the checks: the tables while a look needs them, else 0; heap refusals. */
struct x70_chrome_tables *volatile color_chrome_tables;
volatile unsigned int color_chrome_ready, color_chrome_building, color_chrome_applying, color_chrome_table_failed;

static FM_StillColorLook chosen;

static bool applies(const FM_StillColorLook *look)
{
    return look->effect >= 0 && look->effect < X70_CHROME_LEVELS && look->blue >= 0 && look->blue < X70_CHROME_LEVELS &&
           x70_chrome_applies(look->bank, look->effect, look->blue);
}

static unsigned int key(const FM_StillColorLook *look)
{
    return look->bank | (unsigned int)look->effect << 4 | (unsigned int)look->blue << 8 | look->family << 12 | 1u << 16;
}

static void build(const FM_StillColorLook *look)
{
    struct x70_chrome_config config;
    color_chrome_ready = 0;
    if (!color_chrome_tables && !(color_chrome_tables = color_take())) {
        ++color_chrome_table_failed;
        return;
    }
    if (x70_chrome_setting(look->bank, x70_chrome_family_law(look->family), (unsigned int)look->effect,
                           (unsigned int)look->blue, &config) == 1 &&
        !x70_chrome_prepare(&config, color_chrome_tables) && color_chrome_tables->ready)
        color_chrome_ready = key(look);
}

static void release(void)
{
    struct x70_chrome_tables *kept = color_chrome_tables;
    color_chrome_ready = 0;
    color_chrome_tables = 0;
    color_give(kept);
}

/* The UI task, between shots: color_chrome_building and color_chrome_applying
 * are each set before the other is read, so a shot and this never both use
 * the tables. */
static void prepare_on_ui(void)
{
    const FM_StillColorLook look = chosen;
    const bool on = applies(&look);
    if (on ? color_chrome_ready == key(&look) : !color_chrome_tables)
        return;
    if (xpp_heap_wait(prepare_on_ui))   /* the shot window: once it is open */
        return;
    color_chrome_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!color_chrome_applying) {
        if (on)
            build(&look);
        else
            release();
    }
    __asm__ volatile("dmb" ::: "memory");
    color_chrome_building = 0;
}

void FM_StillColorChosen(const FM_StillColorLook *look)
{
    chosen = *look;
    xpp_heap_post(prepare_on_ui);
}

/* This chain keeps its own tables. */
void FM_StillColorLend(void *tables)
{
    (void)tables;
}

const struct x70_chrome_tables *FM_XppColorPin(const FM_StillColorLook *look)
{
    color_chrome_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (color_chrome_building)
        return NULL;
    if (color_chrome_ready != key(look))
        build(look);
    return color_chrome_ready == key(look) ? color_chrome_tables : NULL;
}

void FM_XppColorUnpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    color_chrome_applying = 0;
    if (color_chrome_tables && !applies(&chosen))
        xpp_heap_post(prepare_on_ui);
}
