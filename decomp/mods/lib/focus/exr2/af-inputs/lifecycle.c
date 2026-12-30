#include "api.h"
#include "x70mod.h"
#include "x70_af_inputs.h"
X70_SHARED volatile unsigned int x70_af_start_sequence;
static void prepare_exposure(void)
{
    s54_prepare_s1_hybrid_exposure_parameters();
    ++x70_af_start_sequence;
}
FM_HOOK_CALL(s53c_s1_begin, s54_prepare_s1_hybrid_exposure_parameters, 1, prepare_exposure);
