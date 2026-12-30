#include "af_motion_gate.h"

static FM_u32 deltaMs(FM_u32 older, FM_u32 newer)
{
    return newer >= older ? newer - older : newer + FM_AF_GATE_CLOCK_MODULUS - older;
}

void FM_AfGateHistory_push(FM_AfGateHistory *history, FM_u32 id, FM_u32 ms, FM_s32 s)
{
    FM_u8 count = history->count;

    if (count != 0 && history->sample[count - 1u].id == id) {
        history->sample[count - 1u].ms = ms;
        history->sample[count - 1u].s = s;
        return;
    }
    if (count != 0 && !FM_AfGate_idFollows(history->sample[count - 1u].id, id))
        count = 0;
    if (count == FM_AF_GATE_DEPTH) {
        for (FM_u8 i = 1; i < FM_AF_GATE_DEPTH; ++i)
            history->sample[i - 1u] = history->sample[i];
        count = FM_AF_GATE_DEPTH - 1u;
    }
    history->sample[count].id = id;
    history->sample[count].ms = ms;
    history->sample[count].s = s;
    history->count = (FM_u8)(count + 1u);
}

int FM_AfGateHistory_decide(const FM_AfGateHistory *history)
{
    if (history->count != FM_AF_GATE_DEPTH)
        return FM_AF_GATE_INSUFFICIENT; /* three intervals need four records */

    const FM_AfGateSample *p = history->sample;
    FM_u32 gap0 = deltaMs(p[0].ms, p[1].ms);
    FM_u32 gap1 = deltaMs(p[1].ms, p[2].ms);
    FM_u32 gap2 = deltaMs(p[2].ms, p[3].ms);

    /* Real intervals only, and the last three records close together. */
    if (gap0 == 0 || gap1 == 0 || gap2 == 0 || gap0 > FM_AF_GATE_MAX_SPAN_MS ||
        gap1 + gap2 > FM_AF_GATE_MAX_SPAN_MS)
        return FM_AF_GATE_INSUFFICIENT;

    long long d0 = (long long)p[2].s - p[1].s;
    long long d1 = (long long)p[3].s - p[2].s;
    if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0))
        return FM_AF_GATE_ZERO_SIGN;

    /* L: median of the last three record intervals. */
    FM_u32 lo = gap0 < gap1 ? gap0 : gap1;
    FM_u32 hi = gap0 < gap1 ? gap1 : gap0;
    FM_u32 median = gap2 <= lo ? lo : (gap2 >= hi ? hi : gap2);

    /* Least-squares slope of S against time over the newest three records.
     * With t relative to the oldest of them and u = 3 t - sum(t), the slope
     * is 3 * sum(u S) / sum(u^2), so |slope * L| < N steps is
     * 3 * |sum(u S)| * L < N * sum(u^2). */
    long long t0 = 0, t1 = gap1, t2 = (long long)gap1 + gap2;
    long long tsum = t0 + t1 + t2;
    long long u0 = 3 * t0 - tsum, u1 = 3 * t1 - tsum, u2 = 3 * t2 - tsum;
    long long s0 = 0, s1 = d0, s2 = d0 + d1; /* S relative to p[1]; sum(u) is zero */
    long long numerator = u0 * s0 + u1 * s1 + u2 * s2;
    long long denominator = u0 * u0 + u1 * u1 + u2 * u2;
    if (numerator < 0)
        numerator = -numerator;
    if (3 * numerator * (long long)median < denominator * FM_AF_GATE_MIN_LEAD_STEPS)
        return FM_AF_GATE_ZERO_NOISE;
    return FM_AF_GATE_KEEP;
}

void FM_AfFaceHistory_push(FM_AfFaceHistory *history, FM_u32 ms, FM_u32 width)
{
    FM_u8 count = history->count;

    if (count != 0 && history->sample[count - 1u].ms == ms) {
        history->sample[count - 1u].width = width;
        return;
    }
    if (count != 0 && deltaMs(history->sample[count - 1u].ms, ms) > FM_AF_FACE_MAX_AGE_MS)
        count = 0;
    if (count == FM_AF_FACE_DEPTH) {
        for (FM_u8 i = 1; i < FM_AF_FACE_DEPTH; ++i)
            history->sample[i - 1u] = history->sample[i];
        count = FM_AF_FACE_DEPTH - 1u;
    }
    history->sample[count].ms = ms;
    history->sample[count].width = width;
    history->count = (FM_u8)(count + 1u);
}

int FM_AfFaceHistory_motion(const FM_AfFaceHistory *history)
{
    if (history->count < 2)
        return FM_AF_FACE_STILL;
    const FM_AfFaceSample *newest = &history->sample[history->count - 1u];
    for (int i = (int)history->count - 2; i >= 0; --i) {
        FM_u32 age = deltaMs(history->sample[i].ms, newest->ms);
        if (age < FM_AF_FACE_MIN_AGE_MS)
            continue;
        if (age > FM_AF_FACE_MAX_AGE_MS)
            break;
        unsigned long long now = newest->width, then = history->sample[i].width;
        if (100u * now >= (100u + FM_AF_FACE_CHANGE_PERCENT) * then)
            return FM_AF_FACE_APPROACHING;
        if ((100u + FM_AF_FACE_CHANGE_PERCENT) * now <= 100u * then)
            return FM_AF_FACE_RECEDING;
        return FM_AF_FACE_STILL;
    }
    return FM_AF_FACE_STILL;
}

int FM_AfFaceGate_keep(int motion, FM_s32 correction)
{
    return (motion == FM_AF_FACE_APPROACHING && correction > 0) ||
           (motion == FM_AF_FACE_RECEDING && correction < 0);
}

int FM_AfFirstRate_afterUnmeasured(FM_u8 previous_phase)
{
    return previous_phase == FM_AF_PHASE_UNMEASURED;
}

FM_s32 FM_AfLead_half(FM_s32 correction)
{
    return correction / 2 + correction % 2; /* C division truncates toward zero */
}
