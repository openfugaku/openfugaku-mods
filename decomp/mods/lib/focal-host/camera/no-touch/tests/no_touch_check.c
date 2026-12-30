#include <assert.h>

#include "fm_focal_host_touch.h"
#include "target/fm_focal_host_provider.h"

static void wake(void)
{
    assert(0 && "a body without a touch panel cannot wake the host");
}

int main(void)
{
    assert(!FM_FocalHostProvider_touchPresent());
    assert(FM_FocalHostProvider_touchWake(wake) == 0);
    FM_FocalHost_touchOpen();
    FM_FocalHost_touchSubmit(100, 100, 1);
    assert(!FM_FocalHost_touchWantsFrame() && !FM_FocalHost_touchFrame(1, 0));
    FM_FocalHost_touchClose();
    return 0;
}
