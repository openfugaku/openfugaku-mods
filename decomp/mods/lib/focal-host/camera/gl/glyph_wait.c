#include "glyph_wait.h"
#include "fm_elapsed.h"

enum FM_FocalGlyphWaitAction FM_FocalGlyphWait_blank(struct FM_FocalGlyphWait *wait, unsigned int now,
                                                 unsigned int revision, unsigned int opening,
                                                 unsigned int generation,
                                                 unsigned int job_waited_ms)
{
    if (!wait->active || wait->revision != revision || wait->opening != opening ||
        wait->generation != generation) {
        wait->active = 1;
        wait->start_ms = now;
        wait->revision = revision;
        wait->opening = opening;
        wait->generation = generation;
        wait->late = 0;
    }
    if (job_waited_ms >= FM_FOCAL_GLYPH_JOB_RUN_MS) return FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN;
    if (FM_Elapsed_waited(now, wait->start_ms, FM_FOCAL_GLYPH_WAIT_MS)) {
        if (wait->late) return FM_FOCAL_GLYPH_WAIT_DRAW;
        wait->late = 1;
        return FM_FOCAL_GLYPH_WAIT_LATE;
    }
    return FM_FOCAL_GLYPH_WAIT_HOLD;
}

static unsigned int limit_ms(const struct FM_FocalGlyphWait *wait)
{
    return wait->limit_ms ? wait->limit_ms : FM_FOCAL_GLYPH_WAIT_MS;
}

int FM_FocalGlyphWait_holdMoving(struct FM_FocalGlyphWait *wait, unsigned int now,
                                 int moving, int touched)
{
    if (moving && (touched || FM_Elapsed_waited(now, wait->start_ms, FM_FOCAL_GLYPH_MOTION_HOLD_MS))) return 0;
    wait->limit_ms = moving ? FM_FOCAL_GLYPH_MOTION_HOLD_MS : FM_FOCAL_GLYPH_WAIT_MS;
    return 1;
}

int FM_FocalGlyphWait_holding(const struct FM_FocalGlyphWait *wait, unsigned int now)
{
    return wait->active && !FM_Elapsed_waited(now, wait->start_ms, limit_ms(wait));
}

unsigned int FM_FocalGlyphWait_deadline(const struct FM_FocalGlyphWait *wait, unsigned int now,
                                      int holding, unsigned int job_left_ms)
{
    const unsigned int hold = holding ? FM_Elapsed_left(now, wait->start_ms, limit_ms(wait)) : ~0u;
    return hold < job_left_ms ? hold : job_left_ms;
}
