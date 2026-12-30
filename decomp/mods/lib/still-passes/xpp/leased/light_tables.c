#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The light pass's tables on a body whose arena is taken per run: lent beside
 * it, built from the shot's look, and gone with the run. */
#include "../include/xpp_still.h"
#include "../include/xpp_still_light.h"

/* For the checks: the lent tables, 0 between runs; shots that had none. */
struct x70_halo_tables *volatile halation_tables;
volatile unsigned int halation_table_failed;

void FM_StillLightLend(void *tables)
{
    halation_tables = tables;
}

void FM_StillLightChosen(const FM_StillLightLook *look)
{
    (void)look;
}

void FM_StillLightNextLook(const struct FM_XppNextLookDrawn *next)
{
    (void)next;
}

struct x70_halo_tables *FM_XppLightPin(const FM_StillLightLook *look)
{
    struct x70_halo_tables *tables = halation_tables;
    if (!tables) {
        ++halation_table_failed;
        return NULL;
    }
    if (FM_XPP_LIGHT->prepare(tables, (unsigned int)look->strength, (unsigned int)look->color,
                              (unsigned int)look->size, FM_HALATION_FRAME_WIDTH))
        return NULL;
    return tables;
}

void FM_XppLightUnpin(void)
{
}
