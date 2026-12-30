/* RAW conversion opacity override: set, used by FM_LutEngine_opacity, cleared. */
#include "fm_lut_engine.h"
#include <assert.h>
#include <stdio.h>

unsigned int lut_engine_opacity_effective = 100u;

int main(void)
{
    lut_engine_opacity_effective = 65u;
    assert(FM_LutEngine_opacity() == 65u);
    FM_LutEngine_setConversionOpacity(40u);
    assert(FM_LutEngine_opacity() == 40u);
    assert(lut_engine_opacity_effective == 65u);   /* shooting/global untouched */
    lut_engine_opacity_effective = 80u;
    assert(FM_LutEngine_opacity() == 40u);         /* still the conversion value */
    FM_LutEngine_setConversionOpacity(0u);         /* 0 clears */
    assert(FM_LutEngine_opacity() == 80u);
    FM_LutEngine_setConversionOpacity(100u);
    lut_engine_opacity_effective = 55u;
    assert(FM_LutEngine_opacity() == 100u);        /* 100 overrides, not falls back */
    FM_LutEngine_setConversionOpacity(150u);
    assert(FM_LutEngine_opacity() == 100u);        /* clamped */
    FM_LutEngine_setConversionOpacity(0u);
    assert(FM_LutEngine_opacity() == 55u);
    lut_engine_opacity_effective = 0u;
    assert(FM_LutEngine_opacity() == 100u);        /* 0 never reaches the still path */
    puts("lut-conversion-opacity: all tests passed");
    return 0;
}
