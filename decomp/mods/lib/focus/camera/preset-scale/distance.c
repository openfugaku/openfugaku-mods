#include "fm_focus_scale.h"
#include "fm_focus_scale_units.h"

extern const volatile unsigned short lens_distance_scalars[101];
extern const volatile short lens_reference_distance_positions[101];
#ifdef XP4_TARGET
/* X-Processor 4: stock's own predicate, nonzero while the lens tables are in use (the same configuration bit the
 * X-Processor Pro reads as 0x1a0009; the tables' own lookups test it the same way). */
extern int lens_distance_table_in_use(void);
#define DISTANCE_TABLE_IN_USE() lens_distance_table_in_use()
#else
extern unsigned int cfgstore_get8_wrapper(unsigned int key);
#define DISTANCE_TABLE_IN_USE() (cfgstore_get8_wrapper(0x1a0009) != 1)
#endif
extern int lens_reference_offset(int calibration, unsigned int variant);
extern int lens_table_value_to_position(unsigned int value, int profile, int iris,
    unsigned int context, unsigned int direction, unsigned int option);
extern unsigned int lens_position_to_table_value(int position, int profile, int iris,
    unsigned int context, unsigned int direction, unsigned int option);
extern unsigned int lens_focus_scale_index(short position, unsigned int profile);

static int table_ready(int *offset)
{
    unsigned int index, scalar, previous_scalar = 0;
    int position, previous_position = 32767, base;
    if (!DISTANCE_TABLE_IN_USE()) return 0;
    base = lens_reference_offset(0, 0);
    if (base <= -32768 || base > 32767) return 0;
    for (index = 0; index != 101; ++index) {
        scalar = lens_distance_scalars[index];
        position = lens_reference_distance_positions[index];
        if (!scalar || scalar < previous_scalar ||
            (index && scalar == previous_scalar && scalar != FM_FOCUS_SCALE_INFINITY) ||
            position <= -32768 || position > previous_position ||
            position + base <= -32768 || position + base > 32767)
            return 0;
        previous_scalar = scalar;
        previous_position = position;
    }
    if (previous_scalar != FM_FOCUS_SCALE_INFINITY ||
        lens_distance_scalars[0] == previous_scalar ||
        lens_reference_distance_positions[0] == previous_position)
        return 0;
    *offset = base;
    return 1;
}

/* At canonical iris/context/direction the native base is exactly the reference
 * offset. Removing it from the lookup result gives the absolute resolver's
 * input; current iris/context/direction are applied only when it resolves. */
static int reference_for_scalar(unsigned int scalar, int offset, int *target)
{
    int position = lens_table_value_to_position(scalar, 0, 0, 25, 1, 0);
    int result = position - offset;
    if (position <= -32768 || position > 32767 ||
        result < lens_reference_distance_positions[100] ||
        result > lens_reference_distance_positions[0]) return 0;
    *target = result;
    return 1;
}

int FM_FocusScale_scalarToReference(unsigned int scalar, int *target)
{
    int offset, candidate;
    if (!target || !scalar || scalar > FM_FOCUS_SCALE_INFINITY ||
        !table_ready(&offset) || !reference_for_scalar(scalar, offset, &candidate)) return 0;
    *target = candidate;
    return 1;
}

int FM_FocusScale_scalarScaleIndex(unsigned int scalar, unsigned int *index)
{
    int offset, target, position;
    unsigned int candidate;
    if (!index || !scalar || scalar > FM_FOCUS_SCALE_INFINITY ||
        !table_ready(&offset) || !reference_for_scalar(scalar, offset, &target)) return 0;
    position = target + offset;
    if (position <= -32768 || position > 32767) return 0;
    candidate = lens_focus_scale_index((short)position, 0);
    if (candidate > 100) return 0;
    *index = candidate;
    return 1;
}

int FM_FocusScale_referenceToScalar(int target, unsigned int *scalar)
{
    unsigned int hint, low = 1, high = FM_FOCUS_SCALE_INFINITY, candidate;
    int offset, position, previous;
    if (!scalar || !table_ready(&offset) ||
        target < lens_reference_distance_positions[100] ||
        target > lens_reference_distance_positions[0]) return 0;
    hint = lens_position_to_table_value(target + offset, 0, 0, 25, 1, 0);
    if (!hint || hint > FM_FOCUS_SCALE_INFINITY) return 0;
    if (!reference_for_scalar(hint, offset, &position)) return 0;
    if (position == target) { *scalar = hint; return 1; }
    /* Native reciprocal interpolation can round the inverse off a counter
     * value. Select the closest forward-representable reference, so saving and
     * loading a distance does not accumulate counter drift. A lower-bound
     * search takes at most 16 probes over the native scalar domain. */
    while (low < high) {
        unsigned int middle = low + (high - low) / 2;
        if (!reference_for_scalar(middle, offset, &position)) return 0;
        if (position > target) low = middle + 1;
        else high = middle;
    }
    candidate = low;
    if (!reference_for_scalar(candidate, offset, &position) || position > target) return 0;
    if (candidate > 1) {
        if (!reference_for_scalar(candidate - 1, offset, &previous) || previous <= target)
            return 0;
        if (previous - target <= target - position) --candidate;
    }
    *scalar = candidate;
    return 1;
}
