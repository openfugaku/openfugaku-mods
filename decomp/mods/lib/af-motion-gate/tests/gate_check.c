/* Host check of the AF-C motion gate arithmetic. */
#include <stdio.h>
#include "af_motion_gate.h"

static int failures;

static void expect(const char *name, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", name, got, want);
        failures++;
    } else {
        printf("PASS %s\n", name);
    }
}

static int run(const FM_u32 *ids, const FM_u32 *ms, const FM_s32 *s, int count)
{
    FM_AfGateHistory history = {0};
    for (int i = 0; i < count; ++i)
        FM_AfGateHistory_push(&history, ids[i], ms[i], s[i]);
    return FM_AfGateHistory_decide(&history);
}

int main(void)
{
    {   /* ramp: 10 steps per 100 ms keeps the stock correction */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 110, 120, 130};
        expect("ramp keeps stock", run(ids, ms, s, 4), FM_AF_GATE_KEEP);
    }
    {   /* a slow ramp at the threshold: 3 steps per 100 ms, lead exactly 3, not below */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 103, 106, 109};
        expect("lead equal to threshold keeps stock", run(ids, ms, s, 4), FM_AF_GATE_KEEP);
        FM_s32 slow[] = {100, 102, 104, 106};
        expect("lead 2 steps is gated", run(ids, ms, slow, 4), FM_AF_GATE_ZERO_NOISE);
    }
    {   /* static noise under 3 steps, same-sign wobble */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 100, 101, 101};
        expect("static noise gated", run(ids, ms, s, 4), FM_AF_GATE_ZERO_NOISE);
        FM_s32 flat[] = {100, 100, 100, 100};
        expect("flat gated", run(ids, ms, flat, 4), FM_AF_GATE_ZERO_NOISE);
    }
    {   /* sign disagreement of the last two displacements, even with a large lead */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 100, 120, 105};
        expect("sign disagreement gated", run(ids, ms, s, 4), FM_AF_GATE_ZERO_SIGN);
    }
    {   /* insufficient history */
        FM_u32 ids[] = {10, 11, 12}, ms[] = {1000, 1100, 1200};
        FM_s32 s[] = {100, 110, 120};
        expect("three records pass through", run(ids, ms, s, 3), FM_AF_GATE_INSUFFICIENT);
    }
    {   /* a missing id restarts the history */
        FM_u32 ids[] = {10, 11, 13, 14}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 110, 120, 130};
        expect("id gap passes through", run(ids, ms, s, 4), FM_AF_GATE_INSUFFICIENT);
        FM_u32 repeated[] = {10, 11, 12, 13, 14}, ms5[] = {1000, 1100, 1200, 1300, 1400};
        FM_s32 s5[] = {100, 110, 120, 130, 140};
        expect("history recovers after four records", run(repeated, ms5, s5, 5), FM_AF_GATE_KEEP);
    }
    {   /* too far apart in time */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {1000, 1100, 1700, 2400};
        FM_s32 s[] = {100, 110, 120, 130};
        expect("span over 600 ms passes through", run(ids, ms, s, 4), FM_AF_GATE_INSUFFICIENT);
        FM_u32 same[] = {1000, 1100, 1100, 1200};
        expect("zero interval passes through", run(ids, same, s, 4), FM_AF_GATE_INSUFFICIENT);
    }
    {   /* the millisecond clock wraps at 24 h */
        FM_u32 ids[] = {10, 11, 12, 13}, ms[] = {86399800u, 86399900u, 0u, 100u};
        FM_s32 s[] = {100, 110, 120, 130};
        expect("timestamp wrap keeps ramp", run(ids, ms, s, 4), FM_AF_GATE_KEEP);
        FM_s32 flat[] = {100, 100, 101, 101};
        expect("timestamp wrap gates noise", run(ids, ms, flat, 4), FM_AF_GATE_ZERO_NOISE);
    }
    {   /* the record counter wraps 600 -> 300 */
        FM_u32 ids[] = {598, 599, 300, 301}, ms[] = {1000, 1100, 1200, 1300};
        FM_s32 s[] = {100, 110, 120, 130};
        expect("id wrap keeps ramp", run(ids, ms, s, 4), FM_AF_GATE_KEEP);
    }
    {   /* the same id replaces the newest sample (predictor runs repeatedly) */
        FM_AfGateHistory history = {0};
        for (FM_u32 i = 0; i < 4; ++i)
            FM_AfGateHistory_push(&history, 20 + i, 2000 + 100 * i, 100 + 10 * (FM_s32)i);
        FM_AfGateHistory_push(&history, 23, 2300, 100);
        expect("same id keeps count", history.count, 4);
        expect("same id replaces sample", history.sample[3].s, 100);
        expect("replaced sample turns the slope", FM_AfGateHistory_decide(&history), FM_AF_GATE_ZERO_SIGN);
    }
    {   /* face box: constant width is still, growth or shrink of 6 % over 300..1000 ms is motion */
        FM_AfFaceHistory face = {0};
        for (FM_u32 i = 0; i < 8; ++i)
            FM_AfFaceHistory_push(&face, 1000 + 100 * i, 72);
        expect("constant face box is still", FM_AfFaceHistory_motion(&face), FM_AF_FACE_STILL);
        FM_AfFaceHistory_push(&face, 1800, 77);
        expect("7 % growth is approach", FM_AfFaceHistory_motion(&face), FM_AF_FACE_APPROACHING);
        FM_AfFaceHistory_push(&face, 1800, 76);
        expect("same time replaces: 5.6 % is still", FM_AfFaceHistory_motion(&face), FM_AF_FACE_STILL);
        FM_AfFaceHistory_push(&face, 1900, 67);
        expect("shrink is recession", FM_AfFaceHistory_motion(&face), FM_AF_FACE_RECEDING);
    }
    {   /* only samples younger than 300 ms or older than 1000 ms: no evidence */
        FM_AfFaceHistory face = {0};
        FM_AfFaceHistory_push(&face, 1000, 50);
        FM_AfFaceHistory_push(&face, 1200, 60);
        expect("200 ms growth is not evidence", FM_AfFaceHistory_motion(&face), FM_AF_FACE_STILL);
        FM_AfFaceHistory_push(&face, 2300, 80);
        expect("gap restarts history", face.count, 1);
        expect("single sample is still", FM_AfFaceHistory_motion(&face), FM_AF_FACE_STILL);
    }
    {   /* the newest sample of a usable age decides, across the 24 h clock wrap */
        FM_AfFaceHistory face = {0};
        FM_AfFaceHistory_push(&face, 86399500u, 40);
        FM_AfFaceHistory_push(&face, 86399700u, 50);
        FM_AfFaceHistory_push(&face, 100u, 51);
        expect("wrap: compares with the 400 ms sample", FM_AfFaceHistory_motion(&face), FM_AF_FACE_STILL);
        FM_AfFaceHistory_push(&face, 200u, 60);
        expect("wrap: growth over 500 ms", FM_AfFaceHistory_motion(&face), FM_AF_FACE_APPROACHING);
    }
    {   /* the history keeps the newest sixteen */
        FM_AfFaceHistory face = {0};
        for (FM_u32 i = 0; i < 20; ++i)
            FM_AfFaceHistory_push(&face, 1000 + 50 * i, 100 + i);
        expect("depth is bounded", face.count, 16);
        expect("oldest kept is the fifth", (FM_s32)face.sample[0].width, 104);
    }
    expect("approach keeps a positive correction", FM_AfFaceGate_keep(FM_AF_FACE_APPROACHING, 7), 1);
    expect("approach drops a negative correction", FM_AfFaceGate_keep(FM_AF_FACE_APPROACHING, -7), 0);
    expect("recession keeps a negative correction", FM_AfFaceGate_keep(FM_AF_FACE_RECEDING, -3), 1);
    expect("still drops any correction", FM_AfFaceGate_keep(FM_AF_FACE_STILL, 9), 0);
    expect("unmeasured record before starts a chain", FM_AfFirstRate_afterUnmeasured(4), 1);
    expect("measured record before does not", FM_AfFirstRate_afterUnmeasured(2), 0);
    expect("phase 1 before does not", FM_AfFirstRate_afterUnmeasured(1), 0);
    expect("idle phase 5 before does not", FM_AfFirstRate_afterUnmeasured(5), 0);
    expect("half of 7 rounds away from zero", FM_AfLead_half(7), 4);
    expect("half of -7 rounds away from zero", FM_AfLead_half(-7), -4);
    expect("half of 20", FM_AfLead_half(20), 10);
    expect("half of -1", FM_AfLead_half(-1), -1);
    expect("half of 0", FM_AfLead_half(0), 0);
    expect("half of the largest s32", FM_AfLead_half(2147483647), 1073741824);
    expect("half of the smallest s32", FM_AfLead_half(-2147483647 - 1), -1073741824);
    printf(failures ? "FAILED %d\n" : "ALL PASSED\n", failures);
    return failures != 0;
}
