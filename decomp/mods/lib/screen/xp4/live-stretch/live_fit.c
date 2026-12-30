/* X-Processor 4: the letterboxed video layer (live_fit.h). Plain C with no
 * firmware dependency, checked on the host by tests/fit_check.c. */
#include "live_fit.h"

int live_fit(struct live_layer *layer, unsigned int ratio)
{
    unsigned int height = layer->height, fitted;
    if (ratio <= 100 || ratio > 200) return 0;
    if (layer->step_x != LIVE_UNITY_STEP || layer->step_y != LIVE_UNITY_STEP ||
        layer->width != layer->source_width || height != layer->source_height || height < 2)
        return 0;
    fitted = (height * 100 + ratio / 2) / ratio;
    if (fitted == 0 || fitted >= height) return 0;
    layer->y += (height - fitted) / 2;
    layer->height = fitted;
    /* Rounded down, so the last output row samples inside the source: (fitted - 1) * step stays
     * below height * LIVE_UNITY_STEP. */
    layer->step_y = height * LIVE_UNITY_STEP / fitted;
    return 1;
}
