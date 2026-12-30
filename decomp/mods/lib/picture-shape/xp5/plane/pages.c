#include "../../include/fm_still_pages.h"
#include "fm_late_hooks.h"

/* PAR_EL1 belongs to this core. Keep translation and readback together
 * across interrupts, then restore the caller's original interrupt mask. */
uint64_t FM_StillXP5TranslateWritable(uintptr_t address)
{
    uint64_t irq, par;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #15" : "=r"(irq) : : "memory");
    par = FM_LateHook_translate(address);
    __asm__ volatile("msr daif, %0" : : "r"(irq) : "memory");
    return par;
}

bool FM_StillXP5PageHasAttribute(uintptr_t address, uint8_t attribute)
{
    uint64_t par = FM_StillXP5TranslateWritable(address);
    return !(par & 1) && (par >> 56) == attribute &&
           ((par ^ address) & UINT64_C(0x0000fffffffff000)) == 0;
}
