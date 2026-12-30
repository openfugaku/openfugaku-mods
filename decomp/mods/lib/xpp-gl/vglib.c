#include "vglib.h"
#include "window.h"
#include "x70mod.h"

enum { FM_VGLIB_WAKE = 0x6100 };

struct FM_VglibMessage {
    unsigned short type;
    unsigned char sender, destination;
    unsigned int length;
    void *payload;
};

extern int vglib_send_message(unsigned int type, unsigned int length, const void *payload);
extern int dispatch_receive_message(unsigned int queue, void *message, unsigned int wait);
extern void vglib_receive_message_call(void);
extern volatile unsigned char vglib_transition_active;

static FM_XppVglibJob *FM_job;
static unsigned int FM_posted;
/* Only VGLIB changes these. Never repeat a busy job before stock has run
 * one request, which may be needed to release the EGL semaphore. */
static unsigned int FM_woken, FM_wait_for_stock;
/* Set by a skipped stock request (any task); VGLIB consumes it. */
static unsigned int FM_stock_passed;

int FM_XppVglib_post(FM_XppVglibJob *job)
{
    FM_XppVglibJob *prior = 0;
    int result;
    if (!job) return -22;
    if (!__atomic_compare_exchange_n(&FM_job, &prior, job, 0,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) && prior != job)
        return -16;
    if (__atomic_exchange_n(&FM_posted, 1u, __ATOMIC_ACQ_REL)) return 0;
    result = vglib_send_message(FM_VGLIB_WAKE, 0, 0);
    if (result) __atomic_store_n(&FM_posted, 0u, __ATOMIC_RELEASE);
    return result;
}

void FM_XppVglib_stockPassed(void)
{
    /* Wake VGLIB only for the first skip since it last looked, and only while
     * a busy job waits: with no wait the next request runs the job anyway. */
    if (__atomic_exchange_n(&FM_stock_passed, 1u, __ATOMIC_ACQ_REL)) return;
    if (__atomic_load_n(&FM_posted, __ATOMIC_ACQUIRE))
        (void)vglib_send_message(FM_VGLIB_WAKE, 0, 0);
}

static int FM_vglib_receive(unsigned int queue, struct FM_VglibMessage *message,
                            unsigned int wait)
{
    for (;;) {
        int result;
        if (__atomic_exchange_n(&FM_stock_passed, 0u, __ATOMIC_ACQ_REL)) FM_wait_for_stock = 0;
        if (FM_woken && !FM_wait_for_stock && !vglib_transition_active) {
            FM_XppVglibJob *job = __atomic_load_n(&FM_job, __ATOMIC_ACQUIRE);
            /* A concurrent request may already have queued a wake while a
             * busy job was deciding to retry. That wake must not keep it
             * from running after the next stock request. */
            FM_woken = 0;
            __atomic_store_n(&FM_posted, 0u, __ATOMIC_RELEASE);
            if (job && job()) {
                FM_woken = FM_wait_for_stock = 1;
                __atomic_store_n(&FM_posted, 1u, __ATOMIC_RELEASE);
            }
        }
        result = dispatch_receive_message(queue, message, wait);
        if (result) return result;
        if (message->type != FM_VGLIB_WAKE) {
            FM_wait_for_stock = 0;
            FM_xpp_window_begin_native_request();
            /* Mid-transition this is the running pass's own continuation. */
            if (!vglib_transition_active) FM_xpp_window_play_pass_begins();
            return 0;
        }
        if (!message->length && __atomic_load_n(&FM_posted, __ATOMIC_ACQUIRE))
            FM_woken = 1;
    }
}
FM_HOOK_BL_SITE(vglib_receive_message_call, FM_vglib_receive);
