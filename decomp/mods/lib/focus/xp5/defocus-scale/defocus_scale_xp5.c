/* X-Processor 5 implementation of the AF-C Phase-1 defocus scaling bypass.
 *
 * af_result_compute_measured_target scales its signed defocus by configuration
 * byte 0x519f at two call sites. tools/bringup/locators/xp5_af_defocus_scale.py
 * finds them from the code's shape and records them in each firmware's ledger.
 * Both call read_config_byte with the key in w0 and the defocus in the
 * callee-saved w21; the entry in defocus_scale_entry.S passes both on. Writes
 * nothing to the flash-backed configuration. */
#include <stddef.h>
#include <stdint.h>

#include "api.h"
#include "x70mod.h"
#include "../../include/fm_focus_defocus_scale.h"
#include "af_defocus_scale.h"
#include "fm_payload_hooks.h"

extern uint8_t read_config_byte(uint64_t key);
extern const char af_defocus_scale_first_read_site;
extern const char af_defocus_scale_second_read_site;
extern void FM_FocusDefocusScaleXp5_entry(void);
uint32_t FM_FocusDefocusScaleXp5_hook(uint32_t key, int32_t defocus);

struct FM_FocusDefocusScaleXp5State {
    FM_AfDefocusScaleState policy; /* 0x00..0x27 */
    uint32_t starts;               /* 0x28 */
    uint32_t idles;                /* 0x2c */
};

_Static_assert(sizeof(struct FM_FocusDefocusScaleXp5State) == 0x30, "state layout");
_Static_assert(offsetof(struct FM_FocusDefocusScaleXp5State, starts) == 0x28, "starts offset");

struct FM_FocusDefocusScaleXp5State FM_FocusDefocusScaleXp5_state;

FM_EVENT_DEFINE(FM_FocusDefocusScaleAsked);

uint32_t FM_FocusDefocusScaleXp5_hook(uint32_t key, int32_t defocus)
{
    if (FM_FocusDefocusScaleXp5_state.policy.magic != FM_AF_DEFOCUS_SCALE_MAGIC) {
        bool wanted = false;
        FM_FocusDefocusScaleAsked_emit(&(struct FM_FocusDefocusScaleAsked){&wanted});
        FM_AfDefocusScale_init(&FM_FocusDefocusScaleXp5_state.policy, wanted);
    }
    return FM_AfDefocusScale_apply(&FM_FocusDefocusScaleXp5_state.policy, defocus, read_config_byte(key));
}

FM_HOOK_BL((uintptr_t)&af_defocus_scale_first_read_site, FM_FocusDefocusScaleXp5_entry);
FM_HOOK_BL((uintptr_t)&af_defocus_scale_second_read_site, FM_FocusDefocusScaleXp5_entry);

int FM_FocusDefocusScale_start(uint32_t ticks, const void *services)
{
    (void)ticks;
    FM_AfDefocusScale_init(&FM_FocusDefocusScaleXp5_state.policy, services != NULL ? 1u : 0u);
    FM_FocusDefocusScaleXp5_state.starts++;
    (void)FM_PayloadHooks_install(); /* fm_payload_hooks_result holds the outcome */
    return 0;
}

int FM_FocusDefocusScale_event(uint32_t id, uint32_t param, uint32_t ticks)
{
    (void)id;
    (void)param;
    (void)ticks;
    return 0;
}

int FM_FocusDefocusScale_idle(uint32_t ticks)
{
    (void)ticks;
    FM_FocusDefocusScaleXp5_state.idles++;
    return 0;
}
