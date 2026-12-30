#include "api.h"
#include "x70mod.h"
#include "headroom_tables.h"
#include "../../include/fm_development_headroom.h"
#include "../../include/target/fm_development_headroom_provider.h"

void image_register_restore_hardware_stages(unsigned int, unsigned int);
void playback_post_event_41e9(int);

/* Refresh the changed live groups together through native
 * acquire/copy/release, as stock's DOF preview does. */
int FM_Development_refreshHeadroomView(void)
{
    image_register_restore_hardware_stages(0,
        (1u<<18) | (1u<<20) | (1u<<21) | (1u<<22) | (1u<<24) | (1u<<27));
    playback_post_event_41e9(2);
    return 0;
}

bool FM_Development_headroomViewReady(void) { return true; }

unsigned int FM_Development_headroomWord(unsigned int address, unsigned int stock)
{
    return headroom_table_word(address, stock);
}
