#include "x70mod.h"

/* Thumb-aware UNDEF return for Thumb mod builds (X-T20 2.11).
 *
 * Stock's UNDEF entry subtracts 4 from lr_und before it calls the handlers; the lazy-FP handler
 * then retries the faulting instruction. That is right for A32 (lr_und = fault + 4) and wrong
 * for Thumb (lr_und = fault + 2), so a Thumb VFP/NEON instruction that traps would resume one
 * halfword early. The entry below adds 2 back when the saved T bit is set.
 *
 * The code lives in xt20_vector_padding, the seven unused words before the vector table, in the
 * kernel segment. That segment stays executable through the whole boot. The mod region does not:
 * between the slot-4 and slot-7 permission calls of root_thread it is mapped without execute,
 * so an entry that branched there would take a prefetch abort on any UNDEF in that window.
 *
 * The SUB at xt20_undefined_retry_site stays; its PUSH {ip, lr} becomes a branch into the
 * padding, where two stores write exactly the slots that PUSH wrote, with lr corrected. The
 * branch and the return are fixed A32 encodings for these two addresses. */
#ifdef XPP_THUMB_MODS
.syntax unified
.arm

fm_hook_code_word xt20_undefined_retry_site + 4, 0xea000063, 0xe92d5000  @ b xt20_vector_padding
fm_hook_code_word xt20_vector_padding + 0, 0xe52dc008, 0    @ str ip, [sp, #-8]!
fm_hook_code_word xt20_vector_padding + 4, 0xe14fc000, 0    @ mrs ip, spsr
fm_hook_code_word xt20_vector_padding + 8, 0xe20cc020, 0    @ and ip, ip, #0x20
fm_hook_code_word xt20_vector_padding + 12, 0xe08ee22c, 0   @ add lr, lr, ip, lsr #4
fm_hook_code_word xt20_vector_padding + 16, 0xe58de004, 0   @ str lr, [sp, #4]
fm_hook_code_word xt20_vector_padding + 20, 0xe59dc000, 0   @ ldr ip, [sp]
fm_hook_code_word xt20_vector_padding + 24, 0xeaffff94, 0   @ b xt20_undefined_retry_site + 8
#endif
