#include "fm_menu_revision.h"

/* The epoch is read on both processor cores: shared storage, as
 * fm_event.h places its counters. */
#if defined(__APPLE__)
#define EPOCH_PLACE __attribute__((section("__DATA,__x70_shared")))
#else
#define EPOCH_PLACE __attribute__((section(".x70mod.shared.fm_menu_epoch")))
#endif

/* The low bit reserves a dispatch selection. Publication increments the
 * epoch without waiting, so a provider can invalidate its own reader. */
#define SELECTION 1u
#define REVISION_STEP 2u
static EPOCH_PLACE volatile uint32_t menu_epoch;

FM_MenuRevision FM_Menu_revision(void)
{
#if defined(__ATOMIC_ACQUIRE)
    return __atomic_load_n(&menu_epoch, __ATOMIC_ACQUIRE) / REVISION_STEP;
#else
    /* GCC 4.x supports the sync builtins and aligned word loads on ARM. */
    const uint32_t current = menu_epoch;
    __sync_synchronize();
    return current / REVISION_STEP;
#endif
}

bool FM_Menu_isCurrent(FM_MenuRevision revision)
{
    /* Order target reads before the closing revision sample, including on
     * ARM where an acquire load alone orders only the reads that follow. */
    __sync_synchronize();
    return FM_Menu_revision() == revision;
}

void FM_Menu_advanceRevision(void)
{
    __sync_add_and_fetch(&menu_epoch, REVISION_STEP);
}

bool FM_Menu_beginSelection(FM_MenuRevision revision)
{
    const uint32_t expected = revision * REVISION_STEP;
    return __sync_bool_compare_and_swap(&menu_epoch, expected, expected | SELECTION);
}

bool FM_Menu_endSelection(FM_MenuRevision revision)
{
    /* Check the epoch and release the selection in one operation. A
     * publication during selection invalidates the captured target. */
    const uint32_t selected = __sync_fetch_and_and(&menu_epoch, ~SELECTION);
    return selected == (revision * REVISION_STEP | SELECTION);
}
