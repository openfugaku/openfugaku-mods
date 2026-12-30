#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 10 && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#include "fm_lens_link_provider.h"

/* Targets without lens-link hooks keep the shared service inactive.
 * A selected firmware provider overrides these defaults.
 */
__attribute__((weak))
struct FM_LensLinkState *FM_LensLinkProvider_state(void)
{
    static struct FM_LensLinkState state;
    return &state;
}

__attribute__((weak))
unsigned int FM_LensLinkProvider_enter(void)
{
    return 0;
}

__attribute__((weak))
void FM_LensLinkProvider_leave(unsigned int token)
{
    (void)token;
}

__attribute__((weak))
uint32_t FM_LensLinkProvider_hooks(void)
{
    return 0;
}

__attribute__((weak))
const char *FM_LensLinkProvider_firmwareId(void)
{
    return "";
}
