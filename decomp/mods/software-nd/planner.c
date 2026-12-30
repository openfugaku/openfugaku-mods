#include "planner.h"

static int magnitude(int value) { return value < 0 ? -value : value; }

int software_nd_plan_shutter(const struct software_nd_shutter *shutters,
    unsigned int count, int logical_tv, unsigned int stops, unsigned int generation,
    struct software_nd_exposure *output)
{
    unsigned int i, best = count;
    int target, error, best_error = 0;
    if (!shutters || !count || count > 256 || !output || !generation ||
        stops > SOFTWARE_ND_MAX_STOPS || logical_tv < -32768 || logical_tv > 32767)
        return SOFTWARE_ND_PLAN_INVALID;
    target = logical_tv + (int)stops * 100;
    for (i = 0; i < count; ++i) {
        if (shutters[i].step < 0 || shutters[i].actual_tv < -32768 || shutters[i].actual_tv > 32767 ||
            shutters[i].nominal_tv < -32768 || shutters[i].nominal_tv > 32767)
            return SOFTWARE_ND_PLAN_INVALID;
        /* Supplied entries are the target's allowed ES range. Do not clamp an
         * out-of-range request to an endpoint and silently change its time. */
        if (i && shutters[i].actual_tv < shutters[i - 1].actual_tv)
            return SOFTWARE_ND_PLAN_INVALID;
        error = magnitude(shutters[i].actual_tv - target);
        if (best == count || error < best_error) { best = i; best_error = error; }
    }
    if (target < shutters[0].actual_tv || target > shutters[count - 1].actual_tv)
        return SOFTWARE_ND_PLAN_EXPOSURE;
    /* Native actual durations are unevenly spaced: the X70's index64-derived
     * request can differ by 22 centi-EV from its nearest constituent. Permit
     * up to one nominal third stop, recording the actual aggregate below. */
    if (best_error > 33) return SOFTWARE_ND_PLAN_EXPOSURE;
    output->generation = generation;
    output->stops = stops;
    output->step = shutters[best].step;
    output->nominal_tv = shutters[best].nominal_tv;
    output->actual_tv = shutters[best].actual_tv;
    output->aggregate_tv = output->actual_tv - (int)stops * 100;
    output->quantization_error = output->aggregate_tv - logical_tv;
    return SOFTWARE_ND_PLAN_READY;
}

int software_nd_choose_auto(const struct software_nd_feedback candidates[SOFTWARE_ND_CANDIDATES],
    unsigned int generation, int manual_exposure, unsigned int *stops)
{
    unsigned int i, best = SOFTWARE_ND_CANDIDATES, not_over = 0;
    int best_error = 0;
    if (!candidates || !generation || !stops || (manual_exposure != 0 && manual_exposure != 1))
        return SOFTWARE_ND_PLAN_INVALID;
    for (i = 0; i < SOFTWARE_ND_CANDIDATES; ++i) {
        const struct software_nd_feedback *candidate = &candidates[i];
        int error;
        if (!candidate->available) continue;
        if (candidate->generation != generation || candidate->feedback_generation != generation)
            return SOFTWARE_ND_PLAN_PENDING;
        if (candidate->status != 0 && candidate->status != 1 && candidate->status != 2 &&
            candidate->status != 3 && candidate->status != 5)
            return SOFTWARE_ND_PLAN_INVALID;
        if (candidate->residual < -300 || candidate->residual > 300)
            return SOFTWARE_ND_PLAN_INVALID;
        if (candidate->status == 3) continue;
        if (candidate->residual <= 16 && candidate->status != 2) not_over = 1;
        if (!manual_exposure) {
            if (best == SOFTWARE_ND_CANDIDATES && candidate->residual <= 16 && candidate->status != 2)
                best = i;
        } else {
            error = magnitude(candidate->residual);
            if (best == SOFTWARE_ND_CANDIDATES || error < best_error) { best = i; best_error = error; }
        }
    }
    if (best == SOFTWARE_ND_CANDIDATES || !not_over) return SOFTWARE_ND_PLAN_EXPOSURE;
    *stops = best;
    return SOFTWARE_ND_PLAN_READY;
}

unsigned int software_nd_choose_metered(int excess, unsigned int available, int manual_exposure,
    unsigned int before)
{
    enum { HYSTERESIS = 12, RESIDUAL_LIMIT = 300 };
    struct software_nd_feedback candidates[SOFTWARE_ND_CANDIDATES];
    unsigned int i, stops, strongest = 0;
    for (i = 0; i < SOFTWARE_ND_CANDIDATES; ++i) {
        int residual = excess - 100 * (int)i - (i == before ? HYSTERESIS : 0);
        if (!manual_exposure && residual < 0) residual = 0;     /* the aperture takes it */
        if (residual > RESIDUAL_LIMIT) residual = RESIDUAL_LIMIT;
        if (residual < -RESIDUAL_LIMIT) residual = -RESIDUAL_LIMIT;
        candidates[i] = (struct software_nd_feedback){available >> i & 1, 1, 1, 0, residual};
        if (candidates[i].available) strongest = i;
    }
    return software_nd_choose_auto(candidates, 1, manual_exposure, &stops) == SOFTWARE_ND_PLAN_READY ?
        stops : strongest;
}

unsigned int software_nd_tv_ms(int centi_ev)
{
    /* A parabola through the part of a stop, then the whole stops. */
    int whole = centi_ev / 100, part = centi_ev % 100;
    unsigned int rest, us;
    if (part < 0) { part += 100; --whole; }
    rest = (unsigned int)part;
    us = 1000000u * (4096 - (2744 * rest - 696 * rest * rest / 100) / 100) >> 12;
    us = whole < 0 ? us << -whole : us >> whole;
    return (us + 500) / 1000;
}

int software_nd_rational_tv(unsigned int numerator,unsigned int denominator,int *centi_ev)
{
    unsigned long long n=denominator,d=numerator,r;
    unsigned int fraction=0,i;
    int exponent=0;
    long long value;
    if(!numerator || !denominator || !centi_ev)return SOFTWARE_ND_PLAN_INVALID;
    while(n<d){n<<=1;--exponent;}
    while(n>=d*2){d<<=1;++exponent;}
    r=(n<<31)/d;
    /* Binary logarithm of the normalized rational, retaining 20 fractional
     * bits. Each square fits u64 because r stays below 2^32. */
    for(i=0;i<20;i++) {
        r=(r*r)>>31;
        if(r>=(1ull<<32)){r>>=1;fraction|=1u<<(19-i);}
    }
    value=(long long)exponent*(1<<20)+fraction;
    *centi_ev=(int)(value<0 ? -((-value*100+(1<<19))>>20) : (value*100+(1<<19))>>20);
    return 0;
}
