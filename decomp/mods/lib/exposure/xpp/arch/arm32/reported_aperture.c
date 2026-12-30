#include "x70mod.h"
#include "gen/exposure_xpp_target.generated.h"
#include "fm_lens_link_provider.h"
#include "target/fm_exposure_reported_port.h"

extern volatile uint8_t lens_compat_lens_state[];
extern unsigned int lens_encode_aperture_code(unsigned int code);

/* The link visitor holds its lock around sample validation and native stores.
 * This single aligned word is also changed by withdrawal, which may run on a
 * different task. No path acquires two locks or calls stock inside a visitor. */
static uint32_t active_mount X70_SHARED;

struct update {
    FM_LensMount mount;
    uint32_t encoded;
};

static void copy_sample(uint32_t value, void *context)
{
    *(uint32_t *)context = value;
}

static void apply_sample(uint32_t value, void *context)
{
    const struct update *update = context;
    uint32_t cache_value = lens_compat_lens_state[EXPOSURE_XPP_LENS_APERTURE_ENCODING_MODE_OFFSET]
                           ? value : update->encoded;
    lens_compat_lens_state[EXPOSURE_XPP_LENS_APERTURE_CACHE_OFFSET] = (uint8_t)cache_value;
    __atomic_store_n(&active_mount, update->mount.value, __ATOMIC_RELEASE);
}

bool FM_ExposureReportedPort_available(void)
{
    return true;
}

bool FM_ExposureReportedPort_use(FM_ReportedAperture sample)
{
    uint32_t value;
    if (!FM_LensLink_visitSample(sample, copy_sample, &value))
        return false;
    struct update update = {sample.mount, lens_encode_aperture_code(value)};
    if (value > UINT8_MAX || update.encoded > UINT8_MAX)
        return false;
    return FM_LensLink_visitSample(sample, apply_sample, &update);
}

void FM_ExposureReportedPort_withdraw(FM_LensMount mount)
{
    /* A late old-lens callback cannot clear a newer lens's override. */
    uint32_t expected = mount.value;
    __atomic_compare_exchange_n(&active_mount, &expected, 0, false,
                                __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

struct bound {
    FM_LensMount mount;
    int value;
};

static void read_bound(uint32_t value, void *context)
{
    struct bound *bound = context;
    if (__atomic_load_n(&active_mount, __ATOMIC_ACQUIRE) == bound->mount.value)
        bound->value = (int)value;
}

/* A negative result selects the displaced stock operations. Zero is valid. */
int FM_ExposureXpp_apertureBound(void)
{
    struct bound bound = {{__atomic_load_n(&active_mount, __ATOMIC_ACQUIRE)}, -1};
    if (bound.mount.value)
        FM_LensLink_visitLatest(bound.mount, read_bound, &bound);
    return bound.value;
}
