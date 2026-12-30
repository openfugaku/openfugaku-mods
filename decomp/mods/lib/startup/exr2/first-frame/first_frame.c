/* Background after the boot screen's first frame (fm_startup.h).
 * Background runs on the flashloader task, priority 4, above the UI task (6),
 * VGLIB (7) and UILIB (9), so while it runs none of them draws. Focal's first
 * frame needs UILIB to rasterize its glyphs: on the X-E2S camera the frame
 * was ready 0.7 s after ScreenOn and its glyph job then waited 0.8 s for the
 * end of Background. Background therefore starts once an expected first
 * frame has shown. Nothing has run from Background while it waits, so every
 * task sees the state it sees before Background today, only longer. The
 * flashloader waits on a flag of its own task: the NAND driver it calls waits
 * on 0x100 and 0x200 there, and nothing waits on this bit. It is the NAND
 * driver's pattern (nand_controller_transfer.c): the waiter's
 * dispatch_current_task(), dispatch_send_notification() from the signaling
 * task, dispatch_wait_current_all() on the waiter. A flag set before the wait
 * is kept, so a frame that shows meanwhile is not missed. */
#include "../../include/fm_startup.h"
#include "fm_log.h"

#define FIRST_FRAME_FLAG 0x40000000u
/* Bound on the wait. Kernel waits count 1 ms ticks. */
#define FIRST_FRAME_WAIT_MS 1000

enum { EXPECTED = 1u, SHOWN = 2u, NEEDS_BACKGROUND = 4u };

extern unsigned int dispatch_current_task(void);
extern int dispatch_wait_current_all(unsigned int mask, unsigned int *output, int timeout);
extern int dispatch_send_notification(unsigned int task, unsigned int value);

static volatile unsigned int first_frame;
static volatile unsigned int waiting_task;

static int pending(void)
{
    const unsigned int state = first_frame;
    return (state & EXPECTED) && !(state & (SHOWN | NEEDS_BACKGROUND));
}

static void settle(unsigned int bit)
{
    unsigned int task;
    (void)__sync_fetch_and_or(&first_frame, bit);
    task = waiting_task;
    if (task) (void)dispatch_send_notification(task, FIRST_FRAME_FLAG);
}

void FM_Startup_firstFrameExpected(void) { (void)__sync_fetch_and_or(&first_frame, EXPECTED); }
void FM_Startup_firstFrameShown(void) { settle(SHOWN); }
void FM_Startup_firstFrameNeedsBackground(void) { settle(NEEDS_BACKGROUND); }

/* init.S, on the flashloader, before the boot's Background range. */
void x70mod_boot_background_first_frame(void)
{
    unsigned int events = 0;
    int status;
    if (!pending()) return;
    waiting_task = dispatch_current_task();
    __sync_synchronize();
    /* Settled between the check and the publication: no signal comes. */
    if (!pending()) {
        waiting_task = 0;
        return;
    }
    status = dispatch_wait_current_all(FIRST_FRAME_FLAG, &events, FIRST_FRAME_WAIT_MS);
    waiting_task = 0;
    FM_LOG_TEXT("startup Background after first frame", (unsigned int)status);
}
