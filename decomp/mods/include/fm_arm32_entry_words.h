/* Which ARM (A32) instruction words an entry hook can displace: they run unchanged
 * from its thunk. Arithmetic on the words only, so a host check of any processor
 * can use it; fm_hook.h applies it to the stock words. */
#ifndef FM_ARM32_ENTRY_WORDS_H
#define FM_ARM32_ENTRY_WORDS_H

/* Unconditional, position-independent instructions that run unchanged from the thunk:
 * push/stmdb sp! without sp or pc, str rt,[sp,#-imm]! with rt neither sp nor pc,
 * mov ip,sp, sub rd,rn,#imm and cmp rn,#imm with neither register pc, and
 * movw rd,#imm16 with rd not pc. */
#define FM_ARM32_REGISTER_(w, shift) (((w) >> (shift)) & 0xfu)
#define FM_ARM32_ENTRY_SUPPORTED(w) \
    ((((w) & 0xffffa000u) == 0xe92d0000u && ((w) & 0xffffu) != 0) || \
     (((w) & 0xffff0000u) == 0xe52d0000u && FM_ARM32_REGISTER_(w, 12) != 13 && FM_ARM32_REGISTER_(w, 12) != 15) || \
     (((w) & 0xfff00000u) == 0xe2400000u && FM_ARM32_REGISTER_(w, 16) != 15 && FM_ARM32_REGISTER_(w, 12) != 15) || \
     (((w) & 0xfff0f000u) == 0xe3500000u && FM_ARM32_REGISTER_(w, 16) != 15) || \
     (((w) & 0xfff00000u) == 0xe3000000u && FM_ARM32_REGISTER_(w, 12) != 15) || \
     ((w) == 0xe1a0c00du))

/* The second word a long entry hook displaces: any of the above, a vpush, movt rd,#imm16 with rd
 * not pc (the other half of a movw), or an arithmetic or logical data-processing instruction
 * whose registers and shifter operand are not pc,
 * with the immediate or register operand 2 (not a register-shifted multiply or the
 * miscellaneous space: a test or compare opcode needs S set). Conditional forms are
 * accepted only after a first word that sets the flags (cmp), because the thunk
 * destroys the caller's flags before the first displaced word runs. */
#define FM_ARM32_DATA_PROCESSING_(w) \
    (((((w) >> 25) & 7u) == 1u) || \
     (((((w) >> 25) & 7u) == 0u) && (((w) >> 4) & 9u) != 9u && FM_ARM32_REGISTER_(w, 0) != 15 && \
      (!((w) & 0x10u) || FM_ARM32_REGISTER_(w, 8) != 15))) && \
    (((((w) >> 21) & 0xcu) != 0x8u) || ((w) & 0x100000u)) && \
    FM_ARM32_REGISTER_(w, 16) != 15 && FM_ARM32_REGISTER_(w, 12) != 15
/* vpush (vstmdb sp!, {s/d registers}), unconditional: a prologue's floating-point save. */
#define FM_ARM32_VPUSH_(w) (((w) & 0xffbf0e00u) == 0xed2d0a00u)
#define FM_ARM32_MOVT_(w) (((w) & 0xfff00000u) == 0xe3400000u && FM_ARM32_REGISTER_(w, 12) != 15)
#define FM_ARM32_ENTRY_NEXT_SUPPORTED(first, w) \
    (FM_ARM32_ENTRY_SUPPORTED(w) || FM_ARM32_VPUSH_(w) || FM_ARM32_MOVT_(w) || \
     ((((w) >> 28) == 0xeu || ((first) & 0xfff0f000u) == 0xe3500000u) && \
      (((w) >> 28) != 0xfu) && FM_ARM32_DATA_PROCESSING_(w)))

#endif
