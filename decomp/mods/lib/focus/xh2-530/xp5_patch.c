#include "xp5_patch.h"

__attribute__((noinline)) uint64_t FM_FocusPatch_translate(uint64_t page)
{
    uint64_t saved, par;
    __asm__ volatile("mrs %0, par_el1" : "=r"(saved));
    __asm__ volatile("at s1e1w, %0\n\tisb" : : "r"(page) : "memory");
    __asm__ volatile("mrs %0, par_el1" : "=r"(par));
    __asm__ volatile("msr par_el1, %0" : : "r"(saved) : "memory");
    return par;
}

__attribute__((noinline)) void FM_FocusPatch_syncCode(uint64_t start, uint64_t bytes)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    const uint64_t data_line = 4ul << ((ctr >> 16) & 15u);
    const uint64_t instruction_line = 4ul << (ctr & 15u);
    for (uint64_t line = start & ~(data_line - 1ul); line < start + bytes; line += data_line)
        __asm__ volatile("dc cvac, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
    for (uint64_t line = start & ~(instruction_line - 1ul); line < start + bytes; line += instruction_line)
        __asm__ volatile("ic ivau, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy\n\tisb" : : : "memory");
}

__attribute__((noinline)) void FM_FocusPatch_flushData(uint64_t start, uint64_t bytes)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    const uint64_t data_line = 4ul << ((ctr >> 16) & 15u);
    for (uint64_t line = start & ~(data_line - 1ul); line < start + bytes; line += data_line)
        __asm__ volatile("dc civac, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}

void FM_FocusPatch_apply(const FM_FocusPatchHook *hook, FM_FocusPatchResult *result)
{
    const uint64_t page = hook->site & ~4095ul;
    const int64_t offset = (int64_t)(hook->target - hook->site);
    result->word = 0u;
    result->par = FM_FocusPatch_translate(page);
    if ((result->par & 1ul) || (result->par & 0x0000fffffffff000ul) != page) {
        result->result = FM_FOCUS_PATCH_NOT_WRITABLE;
        return;
    }
    if ((hook->site & 3ul) || hook->link > 1u || offset < -(1l << 27) ||
        offset >= (1l << 27) || (offset & 3l)) {
        result->result = FM_FOCUS_PATCH_OUT_OF_RANGE;
        return;
    }
    const uint32_t branch = (hook->link ? 0x94000000u : 0x14000000u) |
                            (uint32_t)(((uint64_t)offset >> 2) & ((1ul << 26) - 1ul));
    volatile uint32_t *word = (volatile uint32_t *)(uintptr_t)hook->site;
    result->word = *word;
    if (result->word == branch) {
        result->result = FM_FOCUS_PATCH_ALREADY_WRITTEN;
        return;
    }
    if (result->word != hook->old) {
        result->result = FM_FOCUS_PATCH_UNEXPECTED_WORD;
        return;
    }
    *word = branch;
    FM_FocusPatch_syncCode(hook->site, 4ul);
    result->word = *word;
    result->result = result->word == branch ? FM_FOCUS_PATCH_WRITTEN : FM_FOCUS_PATCH_WRITE_FAILED;
}
