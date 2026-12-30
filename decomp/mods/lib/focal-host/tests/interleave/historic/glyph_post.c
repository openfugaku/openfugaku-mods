/* The glyph job's post before the interleaving checks: glyph_job_posting()
 * read the clock into glyph_posted_ms and set glyph_job_waiting before the
 * post, and the frame build compared the two with its own clock read.
 *
 * Before 86a57a0ce7e (kit 152b) the wait was a raw `now - posted_ms`: stock's
 * millisecond clock can read earlier than the job's stamp, and a job posted
 * moments before latched GLYPH_JOB_NOT_RUN. Up to origin/main at 8db75f9f400
 * the comparison was signed, but the stamp was still read before the post:
 * a poster preempted between the two started the job's deadline early. */
#include "historic.h"

#define FM_FOCAL_GLYPH_WAIT_MS_ 2000u
static volatile unsigned int posted_ms, job_waiting;
static unsigned int loaded_posted;
static int loaded;

static void reset(void) { posted_ms = job_waiting = 0u; loaded_posted = 0u; loaded = 0; }
static unsigned int arm(void) { return 1u; }
static void stamp(unsigned int ticket, unsigned int now) { (void)ticket; posted_ms = now; job_waiting = 1u; }
static void start(void) { job_waiting = 0u; }
static void load(void) { loaded = job_waiting != 0u; loaded_posted = posted_ms; }
static int loaded_waiting(void) { return loaded; }

static enum FM_FocalGlyphWaitAction blank(struct FM_FocalGlyphWait *wait, unsigned int now,
                                        unsigned int revision, unsigned int opening, int is_signed)
{
    if (!wait->active || wait->revision != revision || wait->opening != opening) {
        wait->active = 1;
        wait->start_ms = now;
        wait->revision = revision;
        wait->opening = opening;
        wait->generation = 0;
        wait->late = 0;
    }
    if (loaded && (is_signed ? (int)(now - loaded_posted) >= (int)FM_FOCAL_GLYPH_JOB_RUN_MS :
                               now - loaded_posted >= FM_FOCAL_GLYPH_JOB_RUN_MS))
        return FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN;
    if (now - wait->start_ms >= FM_FOCAL_GLYPH_WAIT_MS) {
        if (wait->late) return FM_FOCAL_GLYPH_WAIT_DRAW;
        wait->late = 1;
        return FM_FOCAL_GLYPH_WAIT_LATE;
    }
    return FM_FOCAL_GLYPH_WAIT_HOLD;
}

/* glyph_deadline_ms as renderer.c had it at 8db75f9f400. */
static unsigned int deadline(const struct FM_FocalGlyphWait *wait, unsigned int now)
{
    unsigned int left;
    const unsigned int waited = now - wait->start_ms;
    left = waited >= FM_FOCAL_GLYPH_WAIT_MS ? 0u : FM_FOCAL_GLYPH_WAIT_MS - waited;
    if (loaded) {
        const int job_waited = (int)(now - loaded_posted);
        const unsigned int job = job_waited >= (int)FM_FOCAL_GLYPH_JOB_RUN_MS ? 0u :
            job_waited < 0 ? FM_FOCAL_GLYPH_JOB_RUN_MS : FM_FOCAL_GLYPH_JOB_RUN_MS - (unsigned int)job_waited;
        if (job < left) left = job;
    }
    return left;
}

static enum FM_FocalGlyphWaitAction decide_unsigned(struct FM_FocalGlyphWait *wait, unsigned int now,
                                                  unsigned int revision, unsigned int opening,
                                                  unsigned int *left)
{
    const enum FM_FocalGlyphWaitAction action = blank(wait, now, revision, opening, 0);
    *left = deadline(wait, now);
    return action;
}

static enum FM_FocalGlyphWaitAction decide_signed(struct FM_FocalGlyphWait *wait, unsigned int now,
                                                unsigned int revision, unsigned int opening,
                                                unsigned int *left)
{
    const enum FM_FocalGlyphWaitAction action = blank(wait, now, revision, opening, 1);
    *left = deadline(wait, now);
    return action;
}

const struct Historic_GlyphPost historic_glyph_post_unsigned = {
    "before 86a57a0ce7e (raw now - posted_ms)", reset, arm, stamp, 1, start, load, decide_unsigned,
    loaded_waiting,
};

const struct Historic_GlyphPost historic_glyph_post_stamped_before = {
    "before the interleaving checks (stamped before the post)", reset, arm, stamp, 1, start, load,
    decide_signed, loaded_waiting,
};
