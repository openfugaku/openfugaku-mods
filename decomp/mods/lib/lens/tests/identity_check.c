#include <assert.h>
#include <string.h>

#include "fm_lens.h"
#include "fm_lens_link.h"

static const uint8_t reported[] = {'A', 0, '3', 0x91};
static FM_LensMount mounted = {7};
static unsigned int observed_reads;

bool FM_LensLink_readIdentity(FM_LensMount *mount, uint8_t *bytes,
                             size_t capacity, size_t *size)
{
    assert(mount && size);
    ++observed_reads;
    *size = mounted.value ? sizeof reported : 0;
    mount->value = 0;
    if (!bytes || !*size || capacity < *size)
        return false;
    memcpy(bytes, reported, *size);
    *mount = mounted;
    return true;
}

int main(void)
{
    FM_LensMount mount = {99};
    uint8_t bytes[sizeof reported] = {1, 2, 3, 4};
    const uint8_t untouched[] = {1, 2, 3, 4};
    size_t size = 99;

    assert(!FM_Lens_readIdentity(&mount, NULL, 0, &size));
    assert(!mount.value && size == sizeof reported);
    assert(!FM_Lens_readIdentity(&mount, bytes, sizeof bytes - 1, &size));
    assert(!mount.value && size == sizeof reported);
    assert(memcmp(bytes, untouched, sizeof bytes) == 0);

    assert(FM_Lens_readIdentity(&mount, bytes, sizeof bytes, &size));
    assert(mount.value == 7 && size == sizeof reported);
    assert(memcmp(bytes, reported, sizeof bytes) == 0);

    mounted.value = 0;
    assert(!FM_Lens_readIdentity(&mount, bytes, sizeof bytes, &size));
    assert(!mount.value && !size);
    assert(memcmp(bytes, reported, sizeof bytes) == 0);
    assert(observed_reads == 4);
    return 0;
}
