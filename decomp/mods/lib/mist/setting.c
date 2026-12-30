#include "x70_mist.h"
#include "mist_table.generated.h"

/* The style table (params.json, regenerated into mist_table.generated.h) resolved for a type and grade. */
int x70_mist_setting_config(unsigned int type, unsigned int grade, struct x70_mist_config *output)
{
    const struct mist_row *row;
    unsigned int i;
    if (!output || ((__UINTPTR_TYPE__)output & 3) || type >= X70_MIST_TYPES || grade == X70_MIST_OFF ||
        grade >= X70_MIST_GRADES)
        return -22;
    row = &mist_rows[type][grade - 1];
    output->reduction = 16;             /* the caller sets the shot's cell size */
    output->scale = 0;
    output->eta = row->eta;
    output->passes = X70_MIST_PASSES;
    output->saturation = row->saturation;
    output->knee = row->knee;
    output->core_gain = row->core_gain;
    output->shoulder_gain = row->shoulder_gain;
    output->core_radius = row->core_radius;
    output->clip_window = row->clip_window;
    output->ring_radius = row->ring_radius;
    output->ring_power = row->ring_power;
    output->veil = row->veil;
    output->lift = row->lift;
    output->highlights = 0;
    for (i = 0; i < 3; ++i) {
        output->sigma[i] = row->sigma[i];
        output->weight[i] = row->weight[i];
        output->gain[i] = row->gain[i];
    }
    return 0;
}

int x70_mist_setting_shape(unsigned int highlights, unsigned int spread, struct x70_mist_config *output)
{
    static const unsigned short spreads_q8[X70_MIST_SPREADS] = {256, 154, 410};
    unsigned int i;
    if (!output || highlights > 1 || spread >= X70_MIST_SPREADS)
        return -22;
    output->highlights = highlights;
    if (highlights)
        output->veil = output->lift = 0;
    for (i = 0; i < 3; ++i)
        output->sigma[i] = output->sigma[i] * spreads_q8[spread] >> 8;
    return 0;
}
