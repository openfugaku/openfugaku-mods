/* X-T20 finite hyperfocal target: lib/hyperfocal optics and distance, held
 * consistent across lens frame snapshots. */
#include "../../include/fm_focus_preset.h"
#include "hyperfocal.h"

extern volatile unsigned char ui_mode;

static int same_calibration(const struct FM_FocusXppFrameSample *a,
                            const struct FM_FocusXppFrameSample *b)
{
    return a->context == b->context &&
        a->frame.iris == b->frame.iris &&
        a->frame.context == b->frame.context;
}

static int read_inputs(struct FM_FocusXppHyperfocalSample *sample)
{
    if (!FM_hyperfocalReadOptics(&sample->optics)) return 0;
    sample->coc_um = __atomic_load_n(&snap_coc_um, __ATOMIC_ACQUIRE);
    return 1;
}

static int same_inputs(const struct FM_FocusXppHyperfocalSample *a,
                       const struct FM_FocusXppHyperfocalSample *b)
{
    return a->coc_um == b->coc_um && FM_hyperfocalSameOptics(&a->optics, &b->optics);
}

int FM_FocusXpp_hyperfocalSnapshot(struct FM_FocusXppHyperfocalSample *sample)
{
    struct FM_FocusXppHyperfocalSample candidate, first, confirmed, tail;
    struct FM_FocusXppFrameSample middle, final;

    if (!sample || ui_mode != 3 || !FM_FocusXpp_frameSnapshot(&candidate.frame) ||
        !read_inputs(&first) || !FM_FocusXpp_frameSnapshot(&middle) ||
        !same_calibration(&candidate.frame, &middle) || !read_inputs(&confirmed) ||
        !same_inputs(&first, &confirmed) ||
        !FM_FocusXpp_frameSnapshot(&final) ||
        !same_calibration(&candidate.frame, &final) ||
        !read_inputs(&tail) || !same_inputs(&confirmed, &tail) || ui_mode != 3) return 0;

    candidate.frame = final;
    candidate.optics = confirmed.optics;
    candidate.coc_um = confirmed.coc_um;

    if (!FM_hyperfocalOpticsValid(&candidate.optics) || candidate.coc_um <= 0 ||
        !FM_hyperfocalMm(candidate.optics.focal_tenths, candidate.optics.f_number_100,
            candidate.coc_um, &candidate.target) ||
        !read_inputs(&tail) || !same_inputs(&candidate, &tail) || ui_mode != 3) return 0;
    *sample = candidate;
    return 1;
}

int FM_FocusXpp_hyperfocalMatches(const struct FM_FocusXppHyperfocalSample *sample)
{
    struct FM_FocusXppHyperfocalSample current;
    return sample && ui_mode == 3 &&
        FM_FocusXpp_hyperfocalSnapshot(&current) && ui_mode == 3 &&
        same_calibration(&sample->frame, &current.frame) &&
        same_inputs(sample, &current) && sample->target == current.target;
}

int FM_FocusPreset_hyperfocalTarget(int *target)
{
    struct FM_FocusXppHyperfocalSample sample;
    if (!target || ui_mode != 3 || !FM_FocusXpp_hyperfocalSnapshot(&sample) ||
        !FM_FocusXpp_hyperfocalMatches(&sample) || ui_mode != 3) return 0;
    *target = (int)sample.target;
    return 1;
}
