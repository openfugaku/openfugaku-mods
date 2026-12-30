/* lib/menu/xp4-text: the id guard thunks a body's site list instantiates (sites/<firmware>.c).
 * See text.c for what the guards do; each body names its own sites and id registers. */
#ifndef XP4_TEXT_GUARDS_H
#define XP4_TEXT_GUARDS_H
#include "x70mod.h"
#include "fm_hook.h"

/* A guard site compares the id in `reg` with the stock bound 0x1140 in its two displaced words.
 * An id of the mod gap leaves the compare with the carry clear (lower), as an id below the bound
 * does, so the stock bhs after the pair falls through; every other id re-runs both stock words.
 * The first displaced word is a compare or the load of the id, harmless to run twice. */
#define ID_GUARD(site, reg) \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            "cmp " #reg ", #0xfe000000\n" \
            "bls 1f\n" \
            "cmp " #reg ", #0xff000000\n" \
            "bhs 1f\n" \
            FM_RESUME_AT(site, 8) \
            "1:\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

/* The same guard where the displaced pair is cmp rN,#0x1140; b<cond> target: the thunk re-runs the
 * stock compare and then the branch, which it cannot copy (it is relative to its address and the
 * target is out of reach of the region): `ldr<cond> pc, [pc]` to a literal of the target followed by
 * `ldr pc, [pc]` to a literal of the word after the pair. For an id of the mod gap the flags are
 * lower, so the stock branch (bhs: the id is not a message id) is not taken. */
#define ID_GUARD_BRANCH(site, reg) \
    _Static_assert((FM_STOCK_WORD_NEXT(site) & 0x0f000000u) == 0x0a000000u && \
                   (FM_STOCK_WORD_NEXT(site) >> 28) != 0xfu, #site ": the second word is not a b<cond>"); \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            "cmp " #reg ", #0xfe000000\n" \
            "bls 1f\n" \
            "cmp " #reg ", #0xff000000\n" \
            "bhs 1f\n" \
            FM_RESUME_AT(site, 8) \
            "1:\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            ".word (" FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) " >> 28 << 28) | 0x059ff000\n" \
            "ldr pc, [pc, #0]\n" \
            ".word " #site " + 12 + (((" FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) " & 0xffffff) ^ 0x800000) - 0x800000) * 4\n" \
            ".word " #site " + 8\n"); \
    } \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

/* A repeated compare of the id with the bound whose second word is a compare conditional on ls (X-T4
 * 2.12 0x3979520: `cmp r4, r3; cmpls r6, #4; bne`): a stock id below the bound runs that second
 * compare, so for an id of the mod gap the thunk leaves the flags lower and runs it too; every other
 * id re-runs both stock words. */
#define ID_GUARD_LS(site, reg) \
    _Static_assert((FM_STOCK_WORD_NEXT(site) >> 28) == 0x9u && \
                   (FM_STOCK_WORD_NEXT(site) & 0x0df00000u) == 0x01500000u, \
                   #site ": the second word is not a cmpls"); \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            "cmp " #reg ", #0xfe000000\n" \
            "bls 1f\n" \
            "cmp " #reg ", #0xff000000\n" \
            "bhs 1f\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8) \
            "1:\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

/* Entry guards of the functions that answer for an id at their start, and the id bounds inside the
 * widget code that decides how to draw a text word: a mod id is a message id in all of them. */

/* A site that compares the id in r0 with the dynamic id 0xfe000000 in its first displaced word
 * and acts on the second, conditional on equal (the measure's scale of 100 percent, the line count of
 * 0x36d0998): an id of the mod gap leaves the compare equal, as the dynamic id does; every other id
 * re-runs both stock words. */
#define DYNAMIC_GUARD(site) \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            "bls 1f\n" \
            "cmp r0, #0xff000000\n" \
            "bhs 1f\n" \
            "cmp r0, r0\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8) \
            "1:\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

/* The text measure sets the scale (r1 = 0x64, then stored for width and height) of the dynamic id
 * to 100 percent and of every other id from 0x1140 to 0: moveq r1,#0x64 after the compare. A mod id
 * gets 100 percent through DYNAMIC_GUARD, whose second word then runs on equal flags. */

/* The line count of any text word (X-T3 5.11 0x36d0998, X-T4 2.12 0x3d2ad4c): stock ids go to
 * uilib_text_lines, the dynamic id and the icons are one line, any other value 0xff (unknown). The
 * pair is cmp r0,#0xfe000000; cmpne r3,r2 (X-T30 II: cmpne r3,#0xf40), in the frameless part (lr the
 * caller's). For an id of the mod gap the thunk returns the lines of its text to the caller
 * (xp4_text_lines); every other id re-runs both stock words. Its one line from the stock code
 * cut the two-line NEUTRAL description of film-sims (X-T4 2.12 camera, 2026-11-28). */
#define LINES_GUARD(site) \
    _Static_assert(FM_STOCK_WORD(site) == 0xe35004feu && \
                   (FM_STOCK_WORD_NEXT(site) == 0x11530002u || FM_STOCK_WORD_NEXT(site) == 0x13530d3du), \
                   #site ": expected dynamic id test followed by the stock icon bound"); \
    FM_ARM32_THUNK __attribute__((used)) static void site##_thunk(void) \
    { \
        __asm__ volatile( \
            "cmp r0, #0xfe000000\n" \
            "bls 1f\n" \
            "cmp r0, #0xff000000\n" \
            "bhs 1f\n" \
            "ldr r12, =xp4_text_lines\n"   /* bx interworks when the mods are Thumb */ \
            "bx r12\n" \
            ".ltorg\n" \
            "1:\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(site)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(site, site##_thunk)

/* text.c: the lines of the text an id of the mod gap names ('\n'-separated), one when it names none. */
unsigned int xp4_text_lines(unsigned int id);

#endif
