#include "x70mod.h"
#include "headroom_tables.h"
#include "../../include/target/fm_development_headroom_provider.h"

#ifdef XPP_RAW_VIEW_MOVIE_DRIVE
int FM_Development_headroomAllowed(void)
{
    extern const volatile unsigned char movie_drive;
    return movie_drive != XPP_RAW_VIEW_MOVIE_DRIVE;
}
#endif

unsigned int FM_Development_headroomWord(unsigned int address, unsigned int stock)
{
    return headroom_table_word(address, stock);
}
