/* X-T30 2.01 touch panel (X-Processor 4). The panel task is resident, at
 * 0x010c9274: it decodes an 11-byte controller report into a two-contact
 * block, publishes a 24-byte copy through touch_panel_latest_report, then
 * hands the report to the stock notification sink. Both sites this body taps
 * sit inside that resident task, so both records take the unit's phase, main;
 * FM_PHASE_OVERLAYS is only needed to tap overlay bank 3 (the gesture engine
 * at 0x3a7bf8c/0x3a7c4b4), which the event tap does not. Sites and stock words are recorded in SYMBOLS.md. */
#include "x70mod.h"
#include "platform/osal/osal_dispatch_callback_state.h"
#include "x70_timer_clock.h"
#include "../../include/fm_input_contacts.h"
#include "../../include/target/fm_input_provider.h"

/* Decoded publication of touch_panel_latest_report (0x010c9d68): two 12-byte
 * contact records, valid byte first, then id, x and y. */
struct xt30_touch_contact {
    unsigned char valid;
    unsigned char reserved[3];
    unsigned int id;
    unsigned short x, y;
};
struct xt30_touch_record { struct xt30_touch_contact contact[2]; };
typedef char xt30_touch_record_size_check[sizeof(struct xt30_touch_record) == 24 ? 1 : -1];

extern void touch_panel_task(void);
extern int touch_panel_unlock(int saved);
extern int touch_panel_emit_notification(unsigned int, unsigned int, unsigned int,
                                         unsigned int);
extern int touch_panel_latest_report(void *out);
extern unsigned char touch_panel_emit_enabled;

static struct FM_InputContactState contacts;

/* Only the panel task mutates contact state. Input serializes publication,
 * detects lost slots and notifies registered readers outside its lock. */
static void publish_touch(const struct TouchEvent *event)
{
    struct FM_InputTouch point = {0}, out[2];
    struct timer_clock_sample clock;
    unsigned int count, i;
    point.timestamp_status = x70_timer_clock_read(&clock);
    if (!point.timestamp_status) {
        point.timestamp = clock.timestamp;
        point.milliseconds = clock.timestamp / X70_TIMER_CLOCK_COUNTS_PER_TICK;
    }
    point.x = event->contacts[0].x;
    point.y = event->contacts[0].y;
    point.identity = (unsigned int)event->contacts[0].contact_code;
    count = FM_Input_contactReport(&contacts, event->reserved_00, event->kind,
                                   point.identity, &point, out);
    for (i = 0; i < count; ++i) FM_Input_touchPublish(&out[i]);
}

/* While any owner withholds stock's input, events reach readers only.
 * After the last release stock resumes at the next report with no contacts
 * (byte 0 counts them), which it receives, so it never starts mid-gesture. */
static X70_SHARED volatile unsigned int withholders, resume_at_lift;
static X70_SHARED volatile unsigned int latest_contacts;
static void intercept(int enabled)
{
    unsigned int count;
    if (enabled) {
        resume_at_lift = 1;
        __sync_fetch_and_add(&withholders, 1);
        return;
    }
    do count = withholders;
    while (count && !__sync_bool_compare_and_swap(&withholders, count, count - 1));
}

enum { PANEL = 1 };
struct FM_InputCapabilities FM_Input_providerCapabilities(void)
{
    return (struct FM_InputCapabilities){.touch = 1, .controls = 1};
}
unsigned int FM_Input_providerControlCount(void) { return 1; }
int FM_Input_providerControl(unsigned int index, struct FM_InputControl *out)
{
    if (index || !out) return 0;
    *out = (struct FM_InputControl){PANEL, FM_INPUT_TOUCH, "Touch", 0};
    return 1;
}
int FM_Input_providerTake(unsigned int control)
{
    if (control != PANEL) return 0;
    intercept(1);
    return 1;
}
void FM_Input_providerGive(unsigned int control)
{
    if (control == PANEL) intercept(0);
}
int FM_Input_providerTouchPresent(void) { return 1; }

/* Stock never receives a contact while intercepted, so none waits on a
 * decision. */
int FM_Input_providerTouchDecide(unsigned int identity, int claimed)
{
    (void)identity;
    (void)claimed;
    return 0;
}

/* 0x0150d28f is the delivery byte the task's message 0x100 sets and 0x200
 * clears: the X-T30 counterpart of the X70 viewport_state.emit_events. */
int FM_Input_providerTouchStockEnabled(void)
{
    return *(volatile unsigned char *)&touch_panel_emit_enabled != 0;
}

static int stock_receives(void)
{
    if (withholders) return 0;
    if (!resume_at_lift) return 1;
    if (latest_contacts) return 0;
    resume_at_lift = 0;
    return 1;
}

/* The 24-byte record has no kind, and no per-contact phase: 1 marks a
 * coordinate-bearing contact report and 0 a lift, the two classes the shared
 * scroll and contact consumers branch on. Contact order is preserved, so
 * contacts[0] is the first valid record. */
static void convert(const struct xt30_touch_record *record, struct TouchEvent *event)
{
    unsigned int index, count = 0;
    event->reserved_00 = 0;
    event->kind = 0;
    event->reserved_02 = 0;
    for (index = 0; index < 2; ++index) event->contacts[index] = (struct TouchContact){0};
    for (index = 0; index < 2; ++index) {
        const struct xt30_touch_contact *from = &record->contact[index];
        struct TouchContact *to = &event->contacts[count];
        if (!from->valid) continue;
        to->contact_code = (int)from->id;
        to->active = 1;
        to->x = from->x;
        to->y = from->y;
        ++count;
    }
    event->reserved_00 = (unsigned char)count;
    event->kind = count ? 1 : 0;
}

/* touch_panel_task+0x654 = 0x010c98c8, BL touch_panel_unlock (0x011241b8):
 * the stock state update has just finished on every report, delivered or not,
 * so the publication cannot be gated by the delivery byte. */
static int touch_report_published(int saved)
{
    struct xt30_touch_record record;
    struct TouchEvent event;
    if (touch_panel_latest_report(&record) == 0) {
        convert(&record, &event);
        latest_contacts = event.reserved_00;
        publish_touch(&event);
    }
    return touch_panel_unlock(saved);
}

/* touch_panel_task+0x8b4 = 0x010c9b28, BL touch_panel_emit_notification
 * (0x010cb4a8): the one stock notification sink, called once per delivered
 * report. Withholding skips this call and leaves stock's own queue empty. */
static int touch_notification(unsigned int a0, unsigned int a1, unsigned int a2,
                              unsigned int a3)
{
    if (!stock_receives()) return 0;
    return touch_panel_emit_notification(a0, a1, a2, a3);
}

/* Both sites are resident task code, so the containing unit's phase (main) is
 * the correct one; the expected word is the X-T30 2.01 image word. */
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_task + 0x654, &touch_report_published, 0xeb016a3a, "touch_panel_task+0x654");
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_task + 0x8b4, &touch_notification, 0xeb00065e, "touch_panel_task+0x8b4");
