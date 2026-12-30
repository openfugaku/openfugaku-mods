/* lib/osd-image: x70_osd_code_loaded (README.md "Code outside the render
 * pass"). The flashloader streams the code overlays, the OSD renderer among
 * them, after boot; get_overlay_descriptor lists them as six-word records
 * whose word 4 the elfloader task sets once the overlay's bytes are in and its
 * initializers have run (elfloader_callbacks.c). An instruction fetch from a
 * record still loading aborts into flashloader_wait_for_address, which blocks
 * the calling task until the overlay loads. On the timer task that wait never
 * ends. */
#include "api.h"
#include "x70mod.h"
#include "x70_osd_image.h"

struct osd_code_record {
    int overlay;
    unsigned int base, size, reserved0c;
    int loaded;
    unsigned int semaphore;
};

/* flashloader_overlay_for_address: overlay of the last record covering the
 * address, 4 for code outside every record (always resident).
 * app_find_overlay_record_by_id: that overlay's record, or null. */
extern int osd_overlay_for_address(unsigned int address) __asm__("flashloader_overlay_for_address");
extern struct osd_code_record *osd_overlay_record(int overlay) __asm__("app_find_overlay_record_by_id");

int x70_osd_code_loaded(const void *function)
{
    int overlay = osd_overlay_for_address((unsigned int)function);
    const volatile struct osd_code_record *record;

    if (overlay == 4)
        return 1;
    record = osd_overlay_record(overlay);
    return record != 0 && record->loaded != 0;
}
