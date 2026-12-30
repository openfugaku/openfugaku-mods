#include <stdio.h>
#include <stdlib.h>

#include "af_defocus_scale.h"

static void check(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        exit(1);
    }
}

int main(void)
{
    FM_AfDefocusScaleState st;

    /* Disabled: always returns stock scale even on large defocus. */
    FM_AfDefocusScale_init(&st, 0u);
    check(st.magic == FM_AF_DEFOCUS_SCALE_MAGIC, "magic");
    check(st.version == FM_AF_DEFOCUS_SCALE_VERSION, "version");
    check(st.enabled == 0u, "init disabled");
    check(st.deadband == 4, "default deadband 4");
    check(st.override_scale == 100u, "default override 100");
    check(FM_AfDefocusScale_apply(&st, 400, 50u) == 50u, "disabled +400 passthrough");
    check(FM_AfDefocusScale_apply(&st, -400, 50u) == 50u, "disabled -400 passthrough");
    check(st.calls == 2u && st.bypassed == 0u && st.passthrough == 2u, "disabled counters");

    /* Enabled: preserves stock inside |defocus| <= 3, returns 100 for |defocus| >= 4. */
    FM_AfDefocusScale_init(&st, 1u);
    check(FM_AfDefocusScale_apply(&st, 0, 50u) == 50u, "enabled 0 inside deadband");
    check(FM_AfDefocusScale_apply(&st, 3, 50u) == 50u, "enabled +3 inside deadband");
    check(FM_AfDefocusScale_apply(&st, -3, 50u) == 50u, "enabled -3 inside deadband");
    check(FM_AfDefocusScale_apply(&st, 4, 50u) == 100u, "enabled +4 bypasses");
    check(FM_AfDefocusScale_apply(&st, -4, 50u) == 100u, "enabled -4 bypasses");
    check(FM_AfDefocusScale_apply(&st, 400, 50u) == 100u, "enabled +400 bypasses");
    check(FM_AfDefocusScale_apply(&st, -400, 50u) == 100u, "enabled -400 bypasses");
    check(st.calls == 7u && st.bypassed == 4u && st.passthrough == 3u, "enabled counters");
    check(st.last_defocus == -400 && st.last_scale == 100u, "last_defocus/last_scale");

    /* Deadband 0: bypasses all defocus including 0. */
    st.deadband = 0;
    check(FM_AfDefocusScale_apply(&st, 0, 50u) == 100u, "deadband 0 bypasses 0");

    /* Negative deadband clamps to 0, zero override falls back to 100. */
    st.deadband = -5;
    st.override_scale = 0u;
    check(FM_AfDefocusScale_apply(&st, 0, 50u) == 100u, "negative deadband / zero override fallback");

    /* Upper bits of stock_scale are masked to u8 like stock `and w0, w0, #0xff`. */
    st.enabled = 0u;
    check(FM_AfDefocusScale_apply(&st, 100, 0x132u) == 0x32u, "masks stock_scale to u8");

    return 0;
}
