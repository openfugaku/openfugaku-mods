/* X-E5 1.12: the SD card loader takes an installed image back when stock's
 * translation-table allocator nears the image (lib/xe5-card-bundle,
 * FM_Xe5Bundle_watch). Before it puts the hook words back it asks the image
 * through the runtime contract's drain (lib/runtime_aarch64.S, weak
 * x70mod_rollback_ready), whose offset the packer writes into the bundle's
 * header: nonzero once every resource the mod holds has stopped. The loader
 * asks again at each UI receive until then, or until the count comes within
 * half its margin, when it puts the words back without waiting.
 *
 * TEARDOWN never runs on this body (no installer unloads an image), so this
 * is where it starts: held resources (an open Focal page, through the
 * runtime's hold) are asked to stop, newest first, and refuse new holds from
 * then on. Heap blocks are not freed: the words are still in. */
#include "x70_lifetime.h"

int x70mod_rollback_ready(void);

int x70mod_rollback_ready(void)
{
    return x70_lifetime_teardown(0) == 0;
}
