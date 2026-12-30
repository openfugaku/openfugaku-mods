/* The frame pacer of the X-Processor Pro and 4 bodies.
 *
 * The host's frame clock is the output boundary: a moving frame lays out or
 * draws its next revision only on the tick a boundary sets. On these bodies the
 * boundary comes with a frame the page published, not from every display
 * refresh. A step that publishes nothing asks for none: a frame the renderer is
 * not ready to build, or a relayout for glyphs that just arrived. While the
 * page owns the display stock publishes nothing of its own, so the page stood
 * still until the next key: the X-S10's text keyboard opened and never showed,
 * and a list on the X-T20 stayed at the first frame of its scroll with the
 * focused row off screen.
 *
 * The pacer gives the host that boundary itself when something still moves
 * and none came for a period. A motion that only waits for a later time gets
 * its boundary at that time. The pacer keeps itself armed while something moves
 * or waits, and stops with it, or when the page hides, closes or fails. */
#include "include/target/fm_focal_host_frame_pacer.h"
#include "../../include/target/fm_focal_host_provider.h"
#include "../../include/fm_focal_host_frame.h"
#include "x70_lifetime.h"
#include "x70_menu.h"

volatile struct FM_FocalHostPacerRecord FM_FocalHostPacer_record;
static struct x70_timer pacer_timer;
static unsigned int pacer_armed_at;
static const struct FM_FocalHostPacer *pacer;

static void pacer_kick(void);

/* The stock timer task. */
static void pacer_due(void)
{
    ++FM_FocalHostPacer_record.posts;
    (void)x70_menu_post(pacer_kick);
}

/* A start takes a new stock timer and leaves the previous one running, so the
 * pending one is canceled first (canceling one that already fired is
 * harmless). */
static void pacer_start(unsigned int ms)
{
    FM_FocalHostPacer_stop();
    pacer_armed_at = FM_FocalHost__boundaries;
    (void)x70_timer_start(&pacer_timer, X70_TIMER_ONESHOT, ms, pacer_due);
}

/* A step starts before it knows what will move (its own layout decides), so
 * arming does not ask; this does. */
static void pacer_kick(void)
{
    unsigned int wait_ms;
    if (!pacer->shown() || !FM_FocalHost__motion(&wait_ms)) return;
    if (!wait_ms && pacer_armed_at == FM_FocalHost__boundaries) {
        ++FM_FocalHostPacer_record.kicks;
        FM_FocalEngine_outputBoundary();
    }
    pacer_start(wait_ms ? wait_ms : pacer->period_ms);
}

void FM_FocalHostPacer_step(const struct FM_FocalHostPacer *body)
{
    pacer = body;
    if (!body->shown()) return;
    ++FM_FocalHostPacer_record.arms;
    pacer_start(body->period_ms);
}

void FM_FocalHostPacer_pass(const struct FM_FocalHostPacer *body)
{
    ++FM_FocalHostPacer_record.passes;
    FM_FocalHostPacer_step(body);
}

void FM_FocalHostPacer_stop(void) { (void)x70_timer_stop(&pacer_timer); }
