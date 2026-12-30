#ifndef SOFTWARE_ND_PLANNER_H
#define SOFTWARE_ND_PLANNER_H

#define SOFTWARE_ND_MAX_STOPS 20
#define SOFTWARE_ND_CANDIDATES (SOFTWARE_ND_MAX_STOPS + 1)

enum software_nd_strength {
    SOFTWARE_ND_AUTO = 0,
    SOFTWARE_ND_ND2 = 1,
    SOFTWARE_ND_ND4 = 2,
    SOFTWARE_ND_ND8 = 3,
    SOFTWARE_ND_ND16 = 4
};
enum software_nd_plan_status {
    SOFTWARE_ND_PLAN_READY = 0,
    SOFTWARE_ND_PLAN_PENDING = 1,
    SOFTWARE_ND_PLAN_INVALID = -22,
    SOFTWARE_ND_PLAN_EXPOSURE = -34
};
/* The selected target supplies original native lookups, including actual
 * quantization. The planner has no camera addresses, UI side effects or AE
 * calls. Centi-EV Tv increases as exposure duration decreases. */
struct software_nd_shutter {
    int step, nominal_tv, actual_tv;
};
struct software_nd_exposure {
    unsigned int generation, stops;
    int step, nominal_tv, actual_tv, aggregate_tv, quantization_error;
};
struct software_nd_feedback {
    unsigned int available, generation, feedback_generation;
    int status, residual;
};

int software_nd_plan_shutter(const struct software_nd_shutter *shutters,
    unsigned int count, int logical_tv, unsigned int stops, unsigned int generation,
    struct software_nd_exposure *output);
/* All available candidates must have fresh feedback from this half-press's
 * settings generation. Native status and signed residual are both needed:
 * manual exposure can report JUST while its meter is nonzero. */
int software_nd_choose_auto(const struct software_nd_feedback candidates[SOFTWARE_ND_CANDIDATES],
    unsigned int generation, int manual_exposure, unsigned int *stops);
/* The same choice from one reading of the scene: `excess` is what the set speed
 * without ND has too much, in centi-EV; bit n of `available`: n stops are
 * possible. `before`, the present choice, stays while the reading only wavers.
 * Too bright for all of them: the strongest. */
unsigned int software_nd_choose_metered(int excess, unsigned int available, int manual_exposure,
    unsigned int before);
/* A Tv as a time in ms, rounded (within 0.4%). */
unsigned int software_nd_tv_ms(int centi_ev);
/* EXIF Tv from the reported rational integration, rounded to centi-EV. */
int software_nd_rational_tv(unsigned int numerator,unsigned int denominator,int *centi_ev);
#endif
