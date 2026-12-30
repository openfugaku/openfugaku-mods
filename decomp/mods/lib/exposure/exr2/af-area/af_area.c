/* The X70's AF-area brightness, as the S1 setup (01244804) reads it before its
 * phase-detection gate: the corrected stock area metric for the S1 request's
 * item under the current metering policy, plus the cfg 1904 reference. The
 * names keep the arguments the frozen C omits. */
#include "../../include/fm_exposure_af_area.h"

/* The platform's C symbol prefix (none on the camera, "_" on a Mach-O host
 * test) keeps these names the ones a C definition of the stock name gets. */
#define AF_AREA_STRING_(value) #value
#define AF_AREA_STRING(value) AF_AREA_STRING_(value)
#define AF_AREA_STOCK(name) AF_AREA_STRING(__USER_LABEL_PREFIX__) #name

extern struct { int item; } af_area_request __asm__(AF_AREA_STOCK(s54_s1_hybrid_state));
extern int af_area_metric(int, int) __asm__(AF_AREA_STOCK(s54_selection_value_difference));
extern int af_area_reference(int) __asm__(AF_AREA_STOCK(peripheral_configuration_read_threshold));
extern int af_area_policy(void) __asm__(AF_AREA_STOCK(s54_update_channel_properties));

int FM_Exposure_afAreaBrightness(void)
{
    return (short)(af_area_reference(2) + af_area_metric(af_area_request.item, af_area_policy()));
}
