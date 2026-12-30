/* LUT opacity read by the still path, with the RAW CONVERSION override set by
 * the Focal editor (fm_lut_engine.h). The global effective value stays the
 * shooting/live one; the conversion override is only read while nonzero. */
#include "render_settings.h"

unsigned int lut_engine_conversion_opacity;

void FM_LutEngine_setConversionOpacity(unsigned int percent)
{
    unsigned int opacity = percent > 100u ? 100u : percent;
    __atomic_store_n(&lut_engine_conversion_opacity, opacity, __ATOMIC_RELEASE);
}

unsigned int FM_LutEngine_opacity(void)
{
    const unsigned int conversion = __atomic_load_n(&lut_engine_conversion_opacity, __ATOMIC_ACQUIRE);
    if (conversion) return conversion;
    const unsigned int effective = __atomic_load_n(&lut_engine_opacity_effective, __ATOMIC_ACQUIRE);
    return effective ? effective : 100u;
}
