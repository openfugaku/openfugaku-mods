/* Native descriptor order selects the bank; provider policy selects a look.
 * Policy predicates belong to their mods, not the copier mechanism. */
#include "api.h"
#include "x70mod.h"
#include "film_sims.h"
#include "film_live_bank.h"
#include "imaging/engine/image_engine_state.h"

void image_registers_read(unsigned int base, const struct ImageRegisterCopy *copies, int count)
{
    const struct film_live_override *selected = film_live_override_selected();
    struct film_live_override_state *p;
    int i, has_observers = film_live_override_has_observers();
    unsigned int j, address, value;
    for (i = 0; i < count; ++i) {
        const unsigned int *source = (const unsigned int *)(base + copies[i].offset);
        volatile unsigned int *destination = copies[i].buffer;
        unsigned int start = (unsigned int)destination;
        unsigned int end = start + copies[i].count * 4;
        /* Disabled policies and non-film descriptors are ordinary copies.
         * Keep word order and volatile hardware stores without checking the
         * bank and walking non-observing providers for every word. */
        if ((!selected && !has_observers) || end <= FILM_LIVE_BANK_START || start >= FILM_LIVE_BANK_END) {
            for (j = 0; j < copies[i].count; ++j) destination[j] = source[j];
            continue;
        }
        for (j = 0; j < copies[i].count; ++j) {
            address = (unsigned int)&destination[j];
            value = source[j];
            if (address >= FILM_LIVE_BANK_START && address < FILM_LIVE_BANK_END) {
                if (selected && selected->word) value = selected->word(address, value);
                if (has_observers)
                    for (p = film_live_override_first(); p; p = p->next)
                        if (p->policy->observe) p->policy->observe(address, value);
            }
            destination[j] = value;
        }
    }
}
FM_OVERRIDE(image_registers_read);

/* Both normal availability publication paths retain the stock input setter.
 * Policies change only its effective value, never the saved preference. */
void film_apply_live_dynamic_range(int value)
{
    const struct film_live_override *selected = 0;
    struct film_live_override_state *p;
    int candidate, effective = value;
    for (p = film_live_override_first(); p; p = p->next)
        if ((!selected || p->policy->priority > selected->priority) &&
            p->policy->dynamic_range && p->policy->dynamic_range(value, &candidate)) {
            selected = p->policy;
            effective = candidate;
        }
    ui_input_set_drange(effective);
}
FM_HOOK_CALL(ui_apply_available_dynamic_range, ui_input_set_drange, 1, film_apply_live_dynamic_range);
FM_HOOK_CALL(ui_reconcile_record_setting_availability, ui_input_set_drange, 1, film_apply_live_dynamic_range);

#include "settings/conversion_property_snapshot.h"
int conversion_signed_thirds(int);
int film_convert_exposure_compensation(int dial, const struct conversion_property_snapshot *snapshot)
{
    const struct film_live_override *selected = 0;
    struct film_live_override_state *p;
    int value = conversion_signed_thirds(dial), candidate, effective = value;
    for (p = film_live_override_first(); p; p = p->next)
        if ((!selected || p->policy->priority > selected->priority) &&
            p->policy->exposure_compensation &&
            p->policy->exposure_compensation(snapshot->category, value, &candidate)) {
            selected = p->policy;
            effective = candidate;
        }
    return effective;
}
/* Verified stock 009D7254 BL: r0 is the signed dial thirds, r5 is the
 * retained conversion snapshot. Carry its mode across the async handoff. */
__attribute__((naked)) void film_exposure_compensation_thunk(void)
{
    __asm__ volatile("mov r1,r5\n b film_convert_exposure_compensation");
}
FM_HOOK_CALL(conversion_apply_property_snapshot, conversion_signed_thirds, 1, film_exposure_compensation_thunk);
