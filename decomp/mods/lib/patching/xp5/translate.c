#include "../include/fm_late_hooks.h"

/* Kept out of line so rehearsals can declare translation and cache models. */
__attribute__((noinline)) unsigned long FM_LateHook_translate(unsigned long page)
{
    unsigned long saved, par;
    __asm__ volatile("mrs %0, par_el1" : "=r"(saved));
    __asm__ volatile("at s1e1w, %0\n\tisb" : : "r"(page) : "memory");
    __asm__ volatile("mrs %0, par_el1" : "=r"(par));
    __asm__ volatile("msr par_el1, %0" : : "r"(saved) : "memory");
    return par;
}
