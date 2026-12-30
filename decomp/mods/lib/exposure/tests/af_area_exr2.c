/* FM_Exposure_afAreaBrightness on EXR II, with stock's side of its calls: the
 * S1 request's item, the metering policy, the area metric and the reference.
 * The fakes define the names af_area.c declares, which carry the stock symbols:
 * a C name spelled like one gets a leading underscore on macOS. */
#include <assert.h>
#include "../exr2/af-area/af_area.c"

__typeof__(af_area_request) af_area_request;
static int policy = 9, metric, reference = 500, metric_calls, reference_calls;

int af_area_policy(void) { return policy; }
int af_area_metric(int item, int selected_policy)
{
    assert(item == af_area_request.item && selected_policy == policy);
    ++metric_calls;
    return metric;
}
int af_area_reference(int key)
{
    assert(key == 2);
    ++reference_calls;
    return reference;
}

int main(void)
{
    static const struct { int item, policy, metric, reference, brightness; } cases[] = {
        {42, 9, -565, 500, -65},       /* a dark area: below the reference */
        {42, 9, -400, 500, 100},
        {7, 3, 0, 500, 500},
        {0, 0, 32767, 1, -32768},      /* the camera keeps it as a halfword */
        {1, 2, -40000, 0, 25536},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        af_area_request.item = cases[i].item;
        policy = cases[i].policy, metric = cases[i].metric, reference = cases[i].reference;
        metric_calls = reference_calls = 0;
        assert(FM_Exposure_afAreaBrightness() == cases[i].brightness);
        assert(metric_calls == 1 && reference_calls == 1);
    }
    return 0;
}
