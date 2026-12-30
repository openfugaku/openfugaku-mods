/* Shared FujiMod hook declarations (decomp/mods/HOOKS.md).
 *
 * AArch64 uses the same names with LP64 record v2 (GENERATIONS.md); the
 * A32 records and generated code remain unchanged.
 * Every macro emits one record into the .x70mod.hooks section, which
 * tools/mod.py reads from the linked ELF. A record is five little-endian
 * words: kind, address, value, expected, name (a pointer to a NUL-terminated
 * string in .x70mod.strings). Both sections are linked outside every image
 * (0x7f000000) and never loaded.
 *
 *   kind 1  FM_HOOK_BL(address, fn)            bl at address calls fn
 *   kind 2  FM_HOOK_B(address, fn)             b at address branches to fn
 *   kind 3  FM_HOOK_WORD(address, value, expected, phase)
 *                                               data word becomes value
 *   kind 4  FM_OVERRIDE(name)                  the mod's name replaces stock;
 *                                               mod.py resolves the stock address
 *                                               from the symbol files by name
 *   kind 5  FM_HOOK_INSN(address, thunk, expected)
 *                                               instruction at address becomes
 *                                               b thunk; thunk re-executes it
 *                                               and ends with b <address + 4>
 *   kind 12 FM_HOOK_LONG_BRANCH(address, thunk, expected, expected_next)
 *                                               the two words at address become
 *                                               ldr pc, [pc, #-4] and the address of
 *                                               thunk, so the thunk is reachable from
 *                                               anywhere in the address space; the thunk
 *                                               re-executes both words and resumes at
 *                                               address + 8 (image builds of the
 *                                               A32 SD card bodies only)
 *
 * address is a constant expression and should use stock names, e.g.
 * (u32)&s53c_initialize_diagnostics + 0x60; the link resolves it.
 *
 * Assembly (.S) files get the same records from the fm_hook_* macros below,
 * and a thunk resumes with an ordinary branch to symbol + offset, which the
 * assembler emits as a relocation that the link resolves through the stock
 * symbol table:
 *
 *     #include "fm_hook.h"
 *     fm_hook_insn operation_start_through_4002+0x288, movdc_thunk, 0xe1530002
 *     movdc_thunk:
 *         cmp r3, r2                   @ the replaced instruction
 *         b operation_start_through_4002+0x28c         @ resume after it
 *
 * This holds only when the operand names a symbol. A target field is a
 * number, and a number as the operand of a branch assembles as a displacement
 * from the branch with no relocation, so `b SITE + 4` lands SITE bytes past
 * the thunk. A resume address that comes from a target field needs a symbol
 * defined in another object, as lib/menu/xp5-registry/draw-sites.S does.
 */
#ifndef FM_HOOK_H
#define FM_HOOK_H

#include "fm_mod_declarations.h"

#define X70MOD_KIND_BL 1
#define X70MOD_KIND_B 2
#define X70MOD_KIND_WORD 3
#define X70MOD_KIND_OVERRIDE 4
#define X70MOD_KIND_INSN 5
#define X70MOD_KIND_INSN_CALL 11
#define X70MOD_KIND_CALL 8
#define X70MOD_KIND_PTR 9
#define X70MOD_KIND_FINI 10
#define X70MOD_KIND_LONG_BRANCH 12
#define X70MOD_KIND_ENTRY 13

#ifndef __ASSEMBLER__

struct x70mod_hook {
#ifdef __aarch64__
    unsigned int kind, reserved;
    unsigned long address, value, expected;
#else
    unsigned int kind;
    unsigned int address;
    unsigned int value;
    unsigned int expected;
#endif
    const char *name;
};

#ifdef __aarch64__
_Static_assert(sizeof(void *) == 8 && sizeof(long) == 8, "LP64 required");
_Static_assert(sizeof(struct x70mod_hook) == 40, "AArch64 hook record v2");
#define X70MOD_ADDRESS unsigned long
#define X70MOD_RESERVED 0,
#define X70MOD_ALIGN 8
#else
#define X70MOD_ADDRESS unsigned int
#define X70MOD_RESERVED
#define X70MOD_ALIGN 4
#endif

/* Naked XPP thunks contain ARM instructions and replay stock ARM words. */
#if defined(XPP_THUMB_MODS) && defined(__thumb__)
#define FM_ARM32_THUNK __attribute__((naked, target("arm")))
#else
#define FM_ARM32_THUNK __attribute__((naked))
#endif

/* A short entry thunk ends in one branch back to the stock function, which reaches 32 MB. The
 * SD card linker script puts this section before all other code, so no mod's code or link order
 * can push a thunk out of reach. */
#ifdef XPP_THUMB_MODS
#define FM_ARM32_THUNK_NEAR __attribute__((section(".text.xpp.entry_chain")))
#else
#define FM_ARM32_THUNK_NEAR
#endif

#define X70MOD_CAT_(a, b) a##b
#define X70MOD_CAT(a, b) X70MOD_CAT_(a, b)
#define X70MOD_RECORD_(id, kind, address, value, expected, label)                      \
    static const char X70MOD_CAT(x70mod_name_, id)[]                                \
        __attribute__((section(".x70mod.strings"), used)) = label;                  \
    static const struct x70mod_hook X70MOD_CAT(x70mod_hook_, id)                    \
        __attribute__((section(".x70mod.hooks"), used, aligned(X70MOD_ALIGN))) = {    \
        (kind), X70MOD_RESERVED (X70MOD_ADDRESS)(address), (X70MOD_ADDRESS)(value),  \
        (X70MOD_ADDRESS)(expected), X70MOD_CAT(x70mod_name_, id)}
#define X70MOD_RECORD(kind, address, value, expected, label) \
    X70MOD_RECORD_(__COUNTER__, kind, address, value, expected, label)

/* Optional code phases defer the hook beyond its containing unit's load. */
#define X70MOD_SELECT_2(_1, _2, NAME, ...) NAME
#define X70MOD_SELECT_3(_1, _2, _3, NAME, ...) NAME
#define X70MOD_SELECT_4(_1, _2, _3, _4, NAME, ...) NAME
#define X70MOD_SELECT_5(_1, _2, _3, _4, _5, NAME, ...) NAME
#define X70MOD_CODE_(id, kind, address, value, expected, label, phase) \
    X70MOD_RECORD_(id, kind, address, value, expected, label); \
    X70MOD_PHASE_(id, 0x100u | (phase))
#define X70MOD_OVERRIDE_1(name) X70MOD_RECORD(X70MOD_KIND_OVERRIDE, 0, &(name), 0, #name)
#define X70MOD_OVERRIDE_2(name, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_OVERRIDE, 0, &(name), 0, #name, phase)
#define FM_OVERRIDE(...) X70MOD_SELECT_2(__VA_ARGS__, X70MOD_OVERRIDE_2, X70MOD_OVERRIDE_1)(__VA_ARGS__)
#define X70MOD_BL_2(address, fn) X70MOD_RECORD(X70MOD_KIND_BL, address, &(fn), 0, #fn)
#define X70MOD_BL_3(address, fn, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_BL, address, &(fn), 0, #fn, phase)
#define FM_HOOK_BL(...) X70MOD_SELECT_3(__VA_ARGS__, X70MOD_BL_3, X70MOD_BL_2)(__VA_ARGS__)
#define X70MOD_B_2(address, fn) X70MOD_RECORD(X70MOD_KIND_B, address, &(fn), 0, #fn)
#define X70MOD_B_3(address, fn, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_B, address, &(fn), 0, #fn, phase)
#define FM_HOOK_B(...) X70MOD_SELECT_3(__VA_ARGS__, X70MOD_B_3, X70MOD_B_2)(__VA_ARGS__)
/* One-based Nth direct BL from the paired caller to the paired callee. */
#define X70MOD_CALL_4(caller, callee, n, fn) \
    X70MOD_RECORD(X70MOD_KIND_CALL, (X70MOD_ADDRESS)&(caller) + (n), &(fn), &(callee), #fn)
#define X70MOD_CALL_5(caller, callee, n, fn, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_CALL, (X70MOD_ADDRESS)&(caller) + (n), &(fn), &(callee), #fn, phase)
#define FM_HOOK_CALL(...) X70MOD_SELECT_5(__VA_ARGS__, X70MOD_CALL_5, X70MOD_CALL_4)(__VA_ARGS__)
/* Phase metadata is kept outside the hook ABI and is not loaded. */
struct x70mod_hook_phase {
    const struct x70mod_hook *hook;
    unsigned int phase;
};
#define X70MOD_PHASE_(id, phase) \
    static const struct x70mod_hook_phase X70MOD_CAT(x70mod_phase_, id) \
        __attribute__((section(".x70mod.hook_phases"), used, aligned(X70MOD_ALIGN))) = { \
        &X70MOD_CAT(x70mod_hook_, id), (phase) }
#define X70MOD_WORD_(id, address, value, expected, phase) \
    X70MOD_RECORD_(id, X70MOD_KIND_WORD, address, value, expected, #address); \
    X70MOD_PHASE_(id, phase)
/* The stock word must equal expected. Phase is that of its stock reader. */
#define FM_HOOK_WORD(address, value, expected, phase) \
    X70MOD_WORD_(__COUNTER__, address, value, expected, phase)
/* A literal instruction replacement defaults to the containing unit's phase. */
#define X70MOD_CODE_WORD_3(address, value, expected) \
    X70MOD_RECORD(X70MOD_KIND_WORD, address, value, expected, #address)
#define X70MOD_CODE_WORD_4(address, value, expected, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_WORD, address, value, expected, #address, phase)
#define FM_HOOK_CODE_WORD(...) \
    X70MOD_SELECT_4(__VA_ARGS__, X70MOD_CODE_WORD_4, X70MOD_CODE_WORD_3)(__VA_ARGS__)
/* The same mapped data table can place a field at different byte offsets.
 * Both sites retain stock-symbol relocations. The builder checks the source
 * and selected target words independently; this never selects instructions. */
struct x70mod_word_site {
    const struct x70mod_hook *hook;
    X70MOD_ADDRESS target;
};
#define X70MOD_WORD_AT_(id, source, target, value, expected, phase) \
    X70MOD_RECORD_(id, X70MOD_KIND_WORD, source, value, expected, #source); \
    X70MOD_PHASE_(id, phase); \
    static const struct x70mod_word_site X70MOD_CAT(x70mod_word_site_, id) \
        __attribute__((section(".x70mod.word_sites"), used, aligned(X70MOD_ALIGN))) = { \
        &X70MOD_CAT(x70mod_hook_, id), (X70MOD_ADDRESS)(target)}
#define FM_HOOK_WORD_AT(source, target, value, expected, phase) \
    X70MOD_WORD_AT_(__COUNTER__, source, target, value, expected, phase)
#ifdef __aarch64__
#define X70MOD_PTR_(id, address, fn, expected, phase) \
    X70MOD_RECORD_(id, X70MOD_KIND_PTR, address, &(fn), expected, #fn); \
    X70MOD_PHASE_(id, phase)
#define FM_HOOK_PTR(address, fn, expected, phase) \
    X70MOD_PTR_(__COUNTER__, address, fn, expected, phase)
#else
#define FM_HOOK_PTR(address, fn, expected, phase) FM_HOOK_WORD(address, &(fn), expected, phase)
#endif
/* The word at the address of a stock symbol in the reference X70 image. The builder
 * finds each FM_STOCK_WORD(symbol) use (the symbol is a plain identifier of the
 * target's symbol table), reads the reference word there and defines
 * FM_STOCK_WORD_<symbol> before compiling. FM_TARGET_STOCK_WORD(symbol) is the same
 * symbol's word in the selected target's image. A source hook's expected word uses the
 * reference word; a thunk that replays a displaced instruction uses the target word. */
#define FM_STOCK_WORD(symbol) FM_STOCK_WORD_##symbol
/* The stock word after the one at the symbol, defined with it: the second word a long
 * branch (FM_HOOK_LONG_BRANCH) displaces. */
#define FM_STOCK_WORD_NEXT(symbol) FM_STOCK_WORD_NEXT_##symbol
/* The same symbol's first word in the selected target's image. The builder defines it
 * with FM_STOCK_WORD_<symbol> for every arm32 build; a thunk that replays a displaced
 * entry instruction uses this word, while the hook's expected word stays the source
 * word FM_STOCK_WORD(symbol). */
#define FM_TARGET_STOCK_WORD(symbol) FM_TARGET_STOCK_WORD_##symbol
/* The stock word at address must equal expected; it becomes b thunk. */
#define X70MOD_INSN_3(address, thunk, expected) \
    X70MOD_RECORD(X70MOD_KIND_INSN, address, &(thunk), expected, #thunk)
#define X70MOD_INSN_4(address, thunk, expected, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_INSN, address, &(thunk), expected, #thunk, phase)
#define FM_HOOK_INSN(...) X70MOD_SELECT_4(__VA_ARGS__, X70MOD_INSN_4, X70MOD_INSN_3)(__VA_ARGS__)
/* A whole-function-entry instruction hook whose thunk replays the target's own first
 * word. The X70 word still guards the source site; the paired record names the word
 * the target stores there, which the builder checks against the target image. */
struct x70mod_insn_target {
    const struct x70mod_hook *hook;
    unsigned int word;
};
#define X70MOD_INSN_TARGET_(id, symbol, thunk) \
    X70MOD_RECORD_(id, X70MOD_KIND_INSN, (X70MOD_ADDRESS)&(symbol), &(thunk), \
                   FM_STOCK_WORD(symbol), #thunk); \
    static const struct x70mod_insn_target X70MOD_CAT(x70mod_insn_target_, id) \
        __attribute__((section(".x70mod.insn_targets"), used, aligned(X70MOD_ALIGN))) = { \
        &X70MOD_CAT(x70mod_hook_, id), FM_TARGET_STOCK_WORD(symbol)}
#define FM_HOOK_INSN_TARGET(symbol, thunk) X70MOD_INSN_TARGET_(__COUNTER__, symbol, thunk)
/* A mapped data word hook whose stock word differs between the reference and
 * the selected image. The source addend and expected word come from X70; the
 * target addend and word are checked against the selected image. */
#define X70MOD_WORD_AT_TARGET_(id, source, target, value, expected, target_expected, phase) \
    X70MOD_WORD_AT_(id, source, target, value, expected, phase); \
    static const struct x70mod_insn_target X70MOD_CAT(x70mod_word_target_, id) \
        __attribute__((section(".x70mod.insn_targets"), used, aligned(X70MOD_ALIGN))) = { \
        &X70MOD_CAT(x70mod_hook_, id), (target_expected)}
#define FM_HOOK_WORD_AT_TARGET(source, target, value, expected, target_expected, phase) \
    X70MOD_WORD_AT_TARGET_(__COUNTER__, source, target, value, expected, target_expected, phase)
/* A BL-returning instruction hook at the caller's unique MOVW/MOVT
 * materialization of a data symbol's address. The thunk re-executes that MOVW
 * with the symbol's resolved low half and returns through its own link
 * register, so no body offset is baked into it. */
#define X70MOD_INSN_CALL_3(caller, data, thunk) \
    X70MOD_RECORD(X70MOD_KIND_INSN_CALL, (X70MOD_ADDRESS)&(caller), &(thunk), &(data), #thunk)
#define X70MOD_INSN_CALL_4(caller, data, thunk, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_INSN_CALL, (X70MOD_ADDRESS)&(caller), &(thunk), &(data), #thunk, phase)
#define FM_HOOK_INSN_CALL(...) \
    X70MOD_SELECT_4(__VA_ARGS__, X70MOD_INSN_CALL_4, X70MOD_INSN_CALL_3)(__VA_ARGS__)

/* The two stock words at address (expected, expected_next) become `ldr pc, [pc, #-4]` and
 * the address of thunk: a branch with no range limit. The caller of the macro has
 * to put both displaced words into the thunk (or replace them) and end with a load of
 * pc from a literal holding address + 8. The record pair is planned as a kind 12
 * instruction word and a kind 3 data word, so each is verified against the image. */
#define FM_HOOK_LONG_BRANCH_4(address, thunk, expected, expected_next) \
    X70MOD_RECORD(X70MOD_KIND_LONG_BRANCH, address, &(thunk), expected, #thunk); \
    X70MOD_RECORD(X70MOD_KIND_WORD, (X70MOD_ADDRESS)(address) + 4, &(thunk), expected_next, #thunk)


#define FM_HOOK_LONG_BRANCH(...) \
    X70MOD_SELECT_4(__VA_ARGS__, FM_HOOK_LONG_BRANCH_4, FM_HOOK_LONG_BRANCH_INVALID_ARITY, \
                     FM_HOOK_LONG_BRANCH_2)(__VA_ARGS__)

#define FM_STOCK(function) \
    ({ extern __typeof__(function) fm_stock_##function; &fm_stock_##function; })

#define FM_ENTRY_CHECK_TYPE(function, handler) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(function), __typeof__(handler)), \
                   "FM_HOOK_ENTRY handler must have the stock function's prototype")

#define FM_ENTRY_RECORD_2(function, handler) \
    X70MOD_RECORD(X70MOD_KIND_ENTRY, &(function), &(handler), &fm_stock_##function, #function)
#define FM_ENTRY_RECORD_3(function, handler, phase) \
    X70MOD_CODE_(__COUNTER__, X70MOD_KIND_ENTRY, &(function), &(handler), \
                 &fm_stock_##function, #function, phase)
#define FM_ENTRY_RECORD(...) \
    X70MOD_SELECT_3(__VA_ARGS__, FM_ENTRY_RECORD_3, FM_ENTRY_RECORD_2)(__VA_ARGS__)


#ifndef __aarch64__
/* The builder fills these four words after link placement determines whether
 * stock needs one or two displaced words. Keep the symbol callable from Thumb. */
#define FM_ARM32_STOCK_ENTRY(function) \
    extern __typeof__(function) fm_stock_##function; \
    __asm__(".pushsection .text.fm_stock_" #function ",\"ax\",%progbits\n" \
            ".arm\n.balign 4\n.global fm_stock_" #function "\n" \
            ".type fm_stock_" #function ",%function\nfm_stock_" #function ":\n" \
            ".inst 0xe7f000f0, 0xe7f000f0, 0xe7f000f0, 0xe7f000f0\n" \
            ".size fm_stock_" #function ", . - fm_stock_" #function "\n.popsection\n");

#define FM_HOOK_ENTRY(function, handler, ...) \
    FM_ENTRY_CHECK_TYPE(function, handler); \
    FM_ARM32_STOCK_ENTRY(function) \
    FM_ENTRY_RECORD(function, handler, ##__VA_ARGS__)

/* A guarded entry tail-calls either C or the stock trampoline with the
 * incoming flags, registers and stack arguments intact. */
#define FM_HOOK_ENTRY_WHEN_BYTE(function, handler, guard, value) \
    FM_ENTRY_CHECK_TYPE(function, handler); \
    _Static_assert(sizeof(guard) == 1 && (value) >= 0 && (value) <= 255, \
                   "entry guard requires a byte and an unsigned byte value"); \
    FM_ARM32_STOCK_ENTRY(function) \
    FM_ARM32_THUNK __attribute__((used)) static void fm_guard_##function(void) \
    { \
        __asm__ volatile("push {r4, ip}\n" \
                         "mrs r4, cpsr\n" \
                         "ldr ip, 1f\n" \
                         "ldrb ip, [ip]\n" \
                         "cmp ip, #%c[expected]\n" \
                         "bne 2f\n" \
                         "msr cpsr_f, r4\n" \
                         "pop {r4, ip}\n" \
                         "ldr pc, 3f\n" \
                         "2: msr cpsr_f, r4\n" \
                         "pop {r4, ip}\n" \
                         "b fm_stock_" #function "\n" \
                         ".balign 4\n1: .word %c[guard_byte]\n3: .word %c[apply]\n" \
                         : : [guard_byte] "i" (&(guard)), [apply] "i" (&(handler)), \
                             [expected] "i" (value)); \
    } \
    FM_ENTRY_RECORD_2(function, fm_guard_##function)

/* AAPCS32 core registers are forwarded automatically. A prototype with stack
 * arguments supplies its stack footprint in bytes as the third argument. */
#define FM_ARM32_TYPED_OBSERVER(function, observer, stack_bytes) \
    _Static_assert((stack_bytes) >= 0 && (stack_bytes) % 4 == 0 && (stack_bytes) <= 256, \
                   "entry observer stack arguments must occupy 0 to 256 whole bytes"); \
    FM_ARM32_STOCK_ENTRY(function) \
    FM_ARM32_THUNK __attribute__((used)) static void fm_observe_##function(void) \
    { \
        __asm__ volatile("push {r0-r6, lr}\n" \
                         "mov r4, sp\nmrs r5, cpsr\n" \
                         "bic ip, r4, #7\n" \
                         "sub sp, ip, #%c[rounded_bytes]\n" \
                         "mov r6, #0\n" \
                         ".rept %c[stack_words]\n" \
                         "add ip, r4, #32\nldr lr, [ip, r6]\nstr lr, [sp, r6]\nadd r6, r6, #4\n" \
                         ".endr\n" \
                         "bl %c[observe]\n" \
                         "msr cpsr_f, r5\nmov sp, r4\npop {r0-r6, lr}\n" \
                         "b fm_stock_" #function "\n" \
                         : : [observe] "i" (&(observer)), [rounded_bytes] "i" (((stack_bytes) + 7) & -8), \
                             [stack_words] "i" ((stack_bytes) / 4)); \
    } \
    FM_ENTRY_RECORD_2(function, fm_observe_##function)
#define FM_ARM32_TYPED_OBSERVER_2(function, observer) FM_ARM32_TYPED_OBSERVER(function, observer, 0)
#define FM_HOOK_ENTRY_OBSERVER(...) \
    X70MOD_SELECT_3(__VA_ARGS__, FM_ARM32_TYPED_OBSERVER, FM_ARM32_TYPED_OBSERVER_2)(__VA_ARGS__)


/* Entry hooks for X-Processor Pro (ARMv7-A, ARM state) stock functions.
 * Contract, supported instructions and limits: decomp/mods/HOOKS.md.
 *
 * FM_HOOK_ENTRY_ARGS(target, handler[, phase]) replaces the first instruction of target
 * (position independent, such as a push) with a branch to a thunk. The
 * displaced instruction is the target's stock word in the selected target's
 * image: the builder reads it at the symbol's address, defines
 * FM_STOCK_WORD_<target> (FM_STOCK_WORD) before compiling and checks the
 * hook record against the image again at planning. A body whose first
 * instruction FM_ARM32_ENTRY_SUPPORTED rejects fails the build for that target. The thunk saves r0-r3 and calls
 * int handler(unsigned int *args), where args[0..3] are the caller's r0-r3.
 * A handler that returns nonzero answers the call itself: the stock function
 * returns args[0] to its caller without running. A handler that returns 0
 * lets the stock function run with args[0..3], which the handler may change.
 * args[-1] is the caller's return address (the thunk saved it below r0-r3);
 * args[4] onwards are the caller's stack arguments.
 * handler##_stock is the stock function itself (the displaced instruction,
 * then the rest of the body): a handler may call it through
 * FM_ENTRY_ARGS_STOCK(handler, type) to wrap the stock result.
 *
 * The displaced instruction must be one FM_ARM32_ENTRY_SUPPORTED accepts; anything
 * else fails the build. */
#include "fm_arm32_entry_words.h"

/* The stock function of a hook as a pointer to the function type `type`, a bare
 * function type or a typedef, for example
 * FM_ENTRY_ARGS_STOCK(sum_hook, unsigned int (unsigned int, unsigned int))(a, b).
 * handler##_stock is declared by FM_HOOK_ENTRY_ARGS; a use before that line needs
 * `void handler_stock(void);` first. The register move hides the cast from GCC,
 * which otherwise rejects a call through a type that differs from
 * handler##_stock's placeholder void(void). */
#define FM_ENTRY_ARGS_STOCK(handler, type) \
    ({ __typeof__(type) *xpp_stock_; __asm__("" : "=r"(xpp_stock_) : "0"(handler##_stock)); xpp_stock_; })

#define FM_HOOK_STRINGIFY_(x) #x
#define FM_HOOK_STRINGIFY(x) FM_HOOK_STRINGIFY_(x)

/* Stock enters some hooked functions, and calls some callbacks, with sp 4 mod 8: the
 * display interrupt path on the X-T20 does (an emulator run faulted there with sp
 * 0x80ea4), like the software-timer dispatcher.
 * GCC places NEON copies with a :64 alignment qualifier on the AAPCS assumption, and
 * those fault on a 4 mod 8 stack whatever SCTLR.A says; stock's abort vector then parks
 * the core. Every thunk that enters C therefore aligns sp to 8 after saving r4 and lr,
 * keeps the entry sp in r4 (callee-saved) and restores it after the call. */
#define FM_ARM32_ALIGN_SP_ "mov r4, sp\n" "bic lr, r4, #7\n" "mov sp, lr\n"
#define FM_ARM32_RESTORE_SP_ "mov sp, r4\n"

/* A function stock calls directly (a registered callback, not a hook): name runs impl
 * with r0-r3 and the result passed through, on an 8-byte aligned sp. */
#define FM_ALIGNED_CALLBACK(name, impl) \
    FM_ARM32_THUNK __attribute__((used)) void name(void) \
    { \
        __asm__ volatile( \
            "push {r4, lr}\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #impl "\n" \
            FM_ARM32_RESTORE_SP_ \
            "pop {r4, pc}\n"); \
    }
#define FM_ARM32_ENTRY_ARGS_THUNKS(target, handler, expected) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(expected), \
                   "FM_HOOK_ENTRY_ARGS " #target ": unsupported displaced instruction " #expected); \
    extern char target[]; \
    int handler(unsigned int *args); \
    FM_ARM32_THUNK FM_ARM32_THUNK_NEAR __attribute__((used)) static void handler##_entry(void) \
    { \
        __asm__ volatile( \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "add r0, sp, #8\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #handler "\n" \
            FM_ARM32_RESTORE_SP_ \
            "cmp r0, #0\n" \
            "pop {r4, lr}\n" \
            "ldrne r0, [sp]\n" \
            "addne sp, sp, #16\n" \
            "bxne lr\n" \
            "pop {r0-r3}\n" \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            "b " #target " + 4\n"); \
    } \
    FM_ARM32_THUNK FM_ARM32_THUNK_NEAR __attribute__((used)) void handler##_stock(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            "b " #target " + 4\n"); \
    }

#define FM_ARM32_SHORT_ENTRY_ARGS(target, handler, ...) \
    FM_ARM32_ENTRY_ARGS_THUNKS(target, handler, FM_STOCK_WORD(target)) \
    FM_HOOK_INSN(target, handler##_entry, FM_STOCK_WORD(target), ##__VA_ARGS__)

/* Observation-only entry. The callback receives the original r0-r3 by value;
 * the thunk restores those registers, sp and lr before replaying the displaced
 * prologue and continuing into stock. There is no answer/skip path and no
 * handler_stock stub, so this API cannot alter the native call's argument frame. */
#define FM_ARM32_SHORT_ENTRY_ARGS_OBSERVER(target, observer, expected) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(expected), \
                   "FM_HOOK_ENTRY_ARGS_OBSERVER " #target ": unsupported displaced instruction " #expected); \
    extern char target[]; \
    void observer(unsigned int, unsigned int, unsigned int, unsigned int); \
    FM_ARM32_THUNK __attribute__((used)) static void observer##_entry(void) \
    { \
        __asm__ volatile( \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "ldr r0, [sp, #8]\n" \
            "ldr r1, [sp, #12]\n" \
            "ldr r2, [sp, #16]\n" \
            "ldr r3, [sp, #20]\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #observer "\n" \
            FM_ARM32_RESTORE_SP_ \
            "pop {r4, lr}\n" \
            "pop {r0-r3}\n" \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            "b " #target " + 4\n"); \
    } \
    FM_HOOK_INSN(target, observer##_entry, expected)

/* The same hook for a function out of reach of a branch (more than 32 MiB from the thunk).
 * The first two stock words become `ldr pc, [pc, #-4]` and the thunk's address; the thunk
 * runs both unchanged and resumes at target + 8 through a literal. FM_ARM32_ENTRY_SUPPORTED must
 * accept the first word and FM_ARM32_ENTRY_NEXT_SUPPORTED the second. */
#define FM_RESUME_AT(target, offset) \
    "ldr pc, [pc, #-4]\n" \
    ".word " #target " + " #offset "\n"
#define FM_ARM32_LONG_ENTRY_ARGS_THUNKS(target, handler) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(FM_STOCK_WORD(target)), \
                   "FM_ARM32_LONG_ENTRY_ARGS " #target ": unsupported first displaced instruction"); \
    _Static_assert(FM_ARM32_ENTRY_NEXT_SUPPORTED(FM_STOCK_WORD(target), FM_STOCK_WORD_NEXT(target)), \
                   "FM_ARM32_LONG_ENTRY_ARGS " #target ": unsupported second displaced instruction"); \
    extern char target[]; \
    int handler(unsigned int *args); \
    FM_ARM32_THUNK __attribute__((used)) static void handler##_entry(void) \
    { \
        __asm__ volatile( \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "add r0, sp, #8\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #handler "\n" \
            FM_ARM32_RESTORE_SP_ \
            "cmp r0, #0\n" \
            "pop {r4, lr}\n" \
            "ldrne r0, [sp]\n" \
            "addne sp, sp, #16\n" \
            "bxne lr\n" \
            "pop {r0-r3}\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(target)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(target)) "\n" \
            FM_RESUME_AT(target, 8)); \
    } \
    FM_ARM32_THUNK __attribute__((used)) void handler##_stock(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(target)) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(target)) "\n" \
            FM_RESUME_AT(target, 8)); \
    }

#define FM_ARM32_LONG_ENTRY_ARGS(target, handler) \
    FM_ARM32_LONG_ENTRY_ARGS_THUNKS(target, handler) \
    FM_HOOK_LONG_BRANCH(target, handler##_entry, FM_STOCK_WORD(target), FM_STOCK_WORD_NEXT(target))

/* FM_HOOK_ENTRY_ARGS_OBSERVER's form for a function out of reach of a branch: the same two-word
 * displacement as FM_ARM32_LONG_ENTRY_ARGS. */
#define FM_ARM32_LONG_ENTRY_ARGS_OBSERVER(target, observer, expected) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(expected), \
                   "FM_HOOK_ENTRY_ARGS_OBSERVER " #target ": unsupported displaced instruction " #expected); \
    _Static_assert(FM_ARM32_ENTRY_NEXT_SUPPORTED(expected, FM_STOCK_WORD_NEXT(target)), \
                   "FM_HOOK_ENTRY_ARGS_OBSERVER " #target ": unsupported second displaced instruction"); \
    extern char target[]; \
    void observer(unsigned int, unsigned int, unsigned int, unsigned int); \
    FM_ARM32_THUNK __attribute__((used)) static void observer##_entry(void) \
    { \
        __asm__ volatile( \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "ldr r0, [sp, #8]\n" \
            "ldr r1, [sp, #12]\n" \
            "ldr r2, [sp, #16]\n" \
            "ldr r3, [sp, #20]\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #observer "\n" \
            FM_ARM32_RESTORE_SP_ \
            "pop {r4, lr}\n" \
            "pop {r0-r3}\n" \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(target)) "\n" \
            FM_RESUME_AT(target, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(target, observer##_entry, expected, FM_STOCK_WORD_NEXT(target))

/* FM_ARM32_LONG_ENTRY_ARGS_OBSERVER, then chain(r0..r3) in place of the stock body when chain is
 * linked (a weak reference; without it the stock body runs, exactly as the observer form). The
 * thunk has popped its own frame first, so chain runs as the stock function would: on the
 * caller's stack, with the caller's return address in lr. chain must end in the stock body: both
 * displaced words, then target + 8 (lib/stock-display xp4: its filters, then that resume). The
 * X-Processor 4 form of FM_HOOK_ENTRY_ARGS_CHAIN for the owner of a hook that also observes. */
#define FM_ARM32_LONG_ENTRY_ARGS_OBSERVER_CHAIN(target, observer, expected, chain) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(expected), \
                   "FM_HOOK_ENTRY_ARGS_OBSERVER " #target ": unsupported displaced instruction " #expected); \
    _Static_assert(FM_ARM32_ENTRY_NEXT_SUPPORTED(expected, FM_STOCK_WORD_NEXT(target)), \
                   "FM_HOOK_ENTRY_ARGS_OBSERVER " #target ": unsupported second displaced instruction"); \
    extern char target[]; \
    void observer(unsigned int, unsigned int, unsigned int, unsigned int); \
    FM_ARM32_THUNK __attribute__((used)) static void observer##_entry(void) \
    { \
        __asm__ volatile( \
            ".weak " #chain "\n" \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "ldr r0, [sp, #8]\n" \
            "ldr r1, [sp, #12]\n" \
            "ldr r2, [sp, #16]\n" \
            "ldr r3, [sp, #20]\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #observer "\n" \
            FM_ARM32_RESTORE_SP_ \
            "pop {r4, lr}\n" \
            "pop {r0-r3}\n" \
            "movw ip, #:lower16:" #chain "\n" \
            "movt ip, #:upper16:" #chain "\n" \
            "cmp ip, #0\n" \
            "bxne ip\n" \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(target)) "\n" \
            FM_RESUME_AT(target, 8)); \
    } \
    FM_HOOK_LONG_BRANCH(target, observer##_entry, expected, FM_STOCK_WORD_NEXT(target))

/* FM_HOOK_ENTRY_ARGS and FM_HOOK_ENTRY_ARGS_OBSERVER take the long forms on a target whose mod region
 * lies out of branch reach of the stock code it hooks (the target's "branch_reach": "long",
 * which defines XPP_LONG_BRANCHES and compiles calls into stock as -mlong-calls). The long
 * forms take no phase. */
#ifdef XPP_LONG_BRANCHES
#define FM_HOOK_ENTRY_ARGS(target, handler, ...) \
    _Static_assert(sizeof((int[]){0, ##__VA_ARGS__}) == sizeof(int), \
                   "FM_HOOK_ENTRY_ARGS " #target ": a long entry hook takes no phase"); \
    FM_ARM32_LONG_ENTRY_ARGS(target, handler)
#define FM_HOOK_ENTRY_ARGS_OBSERVER(target, observer, expected) FM_ARM32_LONG_ENTRY_ARGS_OBSERVER(target, observer, expected)
#else
#define FM_HOOK_ENTRY_ARGS(target, handler, ...) FM_ARM32_SHORT_ENTRY_ARGS(target, handler, ##__VA_ARGS__)
#define FM_HOOK_ENTRY_ARGS_OBSERVER(target, observer, expected) FM_ARM32_SHORT_ENTRY_ARGS_OBSERVER(target, observer, expected)
#endif

/* A long branch to a thunk the mod writes, for a site inside a function (a guard or a
 * compare the stock code makes mid-body). The two stock words at target are displaced; the
 * thunk must reproduce both (or deliberately replace them) and end with
 * FM_RESUME_AT(target, 8) in its asm, so it must not use stock words that read pc. The
 * builder verifies both words against the image and takes them from the target. */
#define FM_HOOK_LONG_BRANCH_2(target, thunk) \
    extern char target[]; \
    FM_HOOK_LONG_BRANCH_4(target, thunk, FM_STOCK_WORD(target), FM_STOCK_WORD_NEXT(target))

/* An ARM instruction a thunk can replay at another address: condition AL, no branch,
 * and none of its register fields (Rn, Rd/Rt, Rm) is the pc. Immediate forms whose low
 * nibble is 15 are refused too, which errs on the safe side. In SXTB, SXTH, UXTB, UXTH,
 * SXTB16 and UXTB16, Rn = 15 means no addend, not the pc. */
#define FM_ARM32_EXTEND_NO_ADD_(w) (((w) & 0x0f8f03f0u) == 0x068f0070u)
#define FM_ARM32_REPLAYABLE(w) \
    (((w) >> 28) == 0xeu && (((w) >> 25) & 7u) != 5u && (((w) >> 25) & 7u) != 4u && \
     (FM_ARM32_REGISTER_(w, 16) != 15 || FM_ARM32_EXTEND_NO_ADD_(w)) && \
     FM_ARM32_REGISTER_(w, 12) != 15 && ((w) & 15u) != 15u)

/* A hook on a stock BL site, which then calls fn in place of its callee. Where the mod
 * region lies out of branch reach (XPP_LONG_BRANCHES), the BL and the word after it
 * become `ldr pc, [pc, #-4]` and a thunk's address; the thunk calls fn as the BL did,
 * replays the displaced word and resumes at site + 8. That word must be replayable
 * (checked here) and no branch target (the XPP SD card build refuses one that a stock
 * branch reaches: decomp/tools/mod.py check_displaced_words).
 * FM_HOOK_BL_SITE_AFTER displaces the word before the BL instead (previous, a target
 * symbol at site - 4), for a site whose next word is a branch target. */
#ifdef XPP_LONG_BRANCHES
#define FM_HOOK_BL_SITE(site, fn) FM_HOOK_BL_SITE_LONG_(site, fn, X70MOD_CAT(fm_bl_site_, site))
#define FM_HOOK_BL_SITE_LONG_(site, fn, thunk) \
    _Static_assert(FM_ARM32_REPLAYABLE(FM_STOCK_WORD_NEXT(site)), \
                   "FM_HOOK_BL_SITE " #site ": the word after the BL cannot be replayed"); \
    __attribute__((used)) static const void *const X70MOD_CAT(thunk, _callee) = (const void *)&(fn); \
    FM_ARM32_THUNK __attribute__((used)) static void thunk(void) \
    { \
        __asm__ volatile( \
            "bl " #fn "\n" \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(site)) "\n" \
            FM_RESUME_AT(site, 8)); \
    } \
    FM_HOOK_LONG_BRANCH_4(site, thunk, FM_STOCK_WORD(site), FM_STOCK_WORD_NEXT(site))
#define FM_HOOK_BL_SITE_AFTER(previous, site, fn) \
    FM_HOOK_BL_SITE_AFTER_LONG_(previous, fn, X70MOD_CAT(fm_bl_site_, site))
#define FM_HOOK_BL_SITE_AFTER_LONG_(previous, fn, thunk) \
    _Static_assert(FM_ARM32_REPLAYABLE(FM_STOCK_WORD(previous)), \
                   "FM_HOOK_BL_SITE_AFTER " #previous ": the word before the BL cannot be replayed"); \
    _Static_assert((FM_STOCK_WORD_NEXT(previous) & 0xff000000u) == 0xeb000000u, \
                   "FM_HOOK_BL_SITE_AFTER " #previous ": the next word is not a BL"); \
    extern char previous[]; \
    __attribute__((used)) static const void *const X70MOD_CAT(thunk, _callee) = (const void *)&(fn); \
    FM_ARM32_THUNK __attribute__((used)) static void thunk(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(previous)) "\n" \
            "bl " #fn "\n" \
            FM_RESUME_AT(previous, 8)); \
    } \
    FM_HOOK_LONG_BRANCH_4(previous, thunk, FM_STOCK_WORD(previous), FM_STOCK_WORD_NEXT(previous))
#else
#define FM_HOOK_BL_SITE(site, fn) FM_HOOK_BL(site, fn)
#define FM_HOOK_BL_SITE_AFTER(previous, site, fn) FM_HOOK_BL(site, fn)
#endif

/* Decide whether to enter C using only the native prologue's saved registers
 * and stack footprint. The displaced PUSH must save r4/r5 first and LR, and
 * contain neither SP nor PC. No C handler or extra stack frame runs when the
 * byte differs. Restore flags and every register before continuing stock.
 * `guard` is a target-bound byte symbol; value is an unsigned byte constant.
 */
#define FM_ARM32_GUARDED_ENTRY_(target, handler, guard, value, continuation) \
    _Static_assert(((FM_STOCK_WORD(target)) & 0xffff003fu) == 0xe92d0030u && \
                   ((FM_STOCK_WORD(target)) & 0x4000u) && \
                   FM_ARM32_ENTRY_SUPPORTED(FM_STOCK_WORD(target)), \
                   "FM_HOOK_ENTRY_ARGS_WHEN_BYTE: PUSH must save r4/r5 first and LR"); \
    _Static_assert((value) >= 0 && (value) <= 255, \
                   "FM_HOOK_ENTRY_ARGS_WHEN_BYTE: guard value must fit a byte"); \
    FM_ARM32_THUNK __attribute__((used)) static void handler##_guarded_entry(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD(target)) "\n" \
            "mrs r5, cpsr\n" \
            "movw r4, :lower16:" #guard "\n" \
            "movt r4, :upper16:" #guard "\n" \
            "ldrb r4, [r4]\n" \
            "cmp r4, #" FM_HOOK_STRINGIFY(value) "\n" \
            "beq 1f\n" \
            "msr cpsr_f, r5\n" \
            "ldm sp, {r4, r5}\n" \
            continuation \
            "1: msr cpsr_f, r5\n" \
            ".word (" FM_HOOK_STRINGIFY(FM_STOCK_WORD(target)) " ^ 0x01900000)\n" \
            "b " #handler "_entry\n"); \
    }

#define FM_ARM32_SHORT_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value, ...) \
    FM_ARM32_ENTRY_ARGS_THUNKS(target, handler, FM_STOCK_WORD(target)) \
    FM_ARM32_GUARDED_ENTRY_(target, handler, guard, value, "b " #target " + 4\n") \
    FM_HOOK_INSN(target, handler##_guarded_entry, FM_STOCK_WORD(target), ##__VA_ARGS__)

/* The two-word form preserves the native prologue's stack footprint outside the guard,
 * replays the second displaced instruction and resumes through an absolute PC
 * literal. It is also usable explicitly when only some stock sites are out of
 * reach of the selected mod region. */
#define FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value) \
    FM_ARM32_LONG_ENTRY_ARGS_THUNKS(target, handler) \
    FM_ARM32_GUARDED_ENTRY_(target, handler, guard, value, \
        ".word " FM_HOOK_STRINGIFY(FM_STOCK_WORD_NEXT(target)) "\n" FM_RESUME_AT(target, 8)) \
    FM_HOOK_LONG_BRANCH(target, handler##_guarded_entry, FM_STOCK_WORD(target), FM_STOCK_WORD_NEXT(target))

#ifdef XPP_LONG_BRANCHES
#define FM_HOOK_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value, ...) \
    _Static_assert(sizeof((int[]){0, ##__VA_ARGS__}) == sizeof(int), \
                   "FM_HOOK_ENTRY_ARGS_WHEN_BYTE: a long entry hook takes no phase"); \
    FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value)
#else
#define FM_HOOK_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value, ...) \
    FM_ARM32_SHORT_ENTRY_ARGS_WHEN_BYTE(target, handler, guard, value, ##__VA_ARGS__)
#endif

/* FM_HOOK_ENTRY_ARGS, but a handler that returns 0 continues with chain(args[0..3])
 * instead of the stock body, when chain is linked (a weak reference: without it
 * the stock body runs, exactly as FM_HOOK_ENTRY_ARGS). The thunk has popped its own
 * frame first, so chain runs as the stock function would: on the caller's stack,
 * with the caller's return address in lr. chain must end in the stock body
 * (lib/stock-display: its filters, then the displaced word and target + 4). */
#define FM_HOOK_ENTRY_ARGS_CHAIN(target, handler, expected, chain) \
    _Static_assert(FM_ARM32_ENTRY_SUPPORTED(expected), \
                   "FM_HOOK_ENTRY_ARGS " #target ": unsupported displaced instruction " #expected); \
    extern char target[]; \
    int handler(unsigned int *args); \
    FM_ARM32_THUNK __attribute__((used, section(".text.xpp.entry_chain"))) static void handler##_entry(void) \
    { \
        __asm__ volatile( \
            ".weak " #chain "\n" \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "add r0, sp, #8\n" \
            FM_ARM32_ALIGN_SP_ \
            "bl " #handler "\n" \
            FM_ARM32_RESTORE_SP_ \
            "cmp r0, #0\n" \
            "pop {r4, lr}\n" \
            "ldrne r0, [sp]\n" \
            "addne sp, sp, #16\n" \
            "bxne lr\n" \
            "pop {r0-r3}\n" \
            "movw ip, #:lower16:" #chain "\n" \
            "movt ip, #:upper16:" #chain "\n" \
            "cmp ip, #0\n" \
            "bxne ip\n" \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            "b " #target " + 4\n"); \
    } \
    FM_ARM32_THUNK __attribute__((used, section(".text.xpp.entry_chain"))) void handler##_stock(void) \
    { \
        __asm__ volatile( \
            ".word " FM_HOOK_STRINGIFY(expected) "\n" \
            "b " #target " + 4\n"); \
    } \
    FM_HOOK_INSN(target, handler##_entry, expected)

/* Replace the movw/movt pair at `address` that materializes the address of a stock function in
 * register `reg` with a long branch to a thunk that loads the address of `wrapper` instead, so
 * the stock function's entry stays unpatched for every other caller. `expected` and
 * `expected_next` are the stock movw and movt words, verified by the builder. `reg` is a
 * register name string such as "r3". */
#define FM_HOOK_POINTER_REG(address, reg, wrapper, expected, expected_next) \
    FM_ARM32_THUNK __attribute__((used)) static void wrapper##_pointer_thunk(void) \
    { \
        __asm__ volatile( \
            "ldr " reg ", [pc, #4]\n" \
            FM_RESUME_AT(address, 8) \
            ".word " #wrapper "\n"); \
    } \
    FM_HOOK_LONG_BRANCH(address, wrapper##_pointer_thunk, expected, expected_next)

/* The function a pointer hook installs: calls int handler(unsigned int *args) with the caller's
 * r0-r3 (args[4] onwards are its stack arguments), then, as the entry thunk does, answers the
 * call itself with args[0] when the handler returns nonzero and otherwise continues into the
 * stock function `stock` unchanged (including stack arguments and lr). */
#define FM_CALLBACK_WRAPPER(wrapper, handler, stock) \
    extern char stock[]; \
    int handler(unsigned int *args); \
    FM_ARM32_THUNK __attribute__((used)) void wrapper(void) \
    { \
        __asm__ volatile( \
            "push {r0-r3}\n" \
            "push {r4, lr}\n" \
            "add r0, sp, #8\n" \
            "bl " #handler "\n" \
            "cmp r0, #0\n" \
            "pop {r4, lr}\n" \
            "ldrne r0, [sp]\n" \
            "addne sp, sp, #16\n" \
            "bxne lr\n" \
            "pop {r0-r3}\n" \
            "ldr pc, 1f\n" \
            "1: .word " #stock "\n"); \
    }

#else /* __aarch64__ */

/* Eight words hold four displaced instructions and an absolute continuation. */
#define FM_AARCH64_STOCK_ENTRY(function) \
    extern __typeof__(function) fm_stock_##function; \
    __asm__(".pushsection .text.fm_stock_" #function ",\"ax\",%progbits\n" \
            ".balign 4\n.global fm_stock_" #function "\n" \
            ".type fm_stock_" #function ",%function\nfm_stock_" #function ":\n" \
            ".rept 8\n.inst 0xd4200000\n.endr\n" \
            ".size fm_stock_" #function ", . - fm_stock_" #function "\n.popsection\n");

#define FM_HOOK_ENTRY(function, handler, ...) \
    FM_ENTRY_CHECK_TYPE(function, handler); \
    FM_AARCH64_STOCK_ENTRY(function) \
    FM_ENTRY_RECORD(function, handler, ##__VA_ARGS__)

#define FM_HOOK_ENTRY_WHEN_BYTE(function, handler, guard, value) \
    FM_ENTRY_CHECK_TYPE(function, handler); \
    _Static_assert(sizeof(guard) == 1 && (value) >= 0 && (value) <= 255, \
                   "entry guard requires a byte and an unsigned byte value"); \
    FM_AARCH64_STOCK_ENTRY(function) \
    __attribute__((used, naked)) static void fm_guard_##function(void) \
    { \
        __asm__ volatile("stp x16, x17, [sp, #-16]!\n" \
                         "mrs x17, nzcv\n" \
                         "adrp x16, %c[guard_byte]\n" \
                         "ldrb w16, [x16, :lo12:%c[guard_byte]]\n" \
                         "cmp w16, #%c[expected]\n" \
                         "b.ne 1f\n" \
                         "msr nzcv, x17\nldp x16, x17, [sp], #16\n" \
                         "b %c[apply]\n" \
                         "1: msr nzcv, x17\nldp x16, x17, [sp], #16\n" \
                         "b fm_stock_" #function "\n" \
                         : : [guard_byte] "i" (&(guard)), [apply] "i" (&(handler)), \
                             [expected] "i" (value)); \
    } \
    FM_ENTRY_RECORD_2(function, fm_guard_##function)

#define FM_AARCH64_TYPED_OBSERVER(function, observer, stack_bytes) \
    _Static_assert((stack_bytes) >= 0 && (stack_bytes) % 8 == 0 && (stack_bytes) <= 256, \
                   "entry observer stack arguments must occupy 0 to 256 bytes in 8-byte slots"); \
    FM_AARCH64_STOCK_ENTRY(function) \
    __attribute__((used, naked)) static void fm_observe_##function(void) \
    { \
        __asm__ volatile("sub sp, sp, #224\n" \
                         "stp x0, x1, [sp, #0]\nstp x2, x3, [sp, #16]\n" \
                         "stp x4, x5, [sp, #32]\nstp x6, x7, [sp, #48]\n" \
                         "stp x8, x19, [sp, #64]\nstp x20, x30, [sp, #80]\n" \
                         "stp q0, q1, [sp, #96]\nstp q2, q3, [sp, #128]\n" \
                         "stp q4, q5, [sp, #160]\nstp q6, q7, [sp, #192]\n" \
                         "mov x19, sp\nmrs x20, nzcv\n" \
                         "sub sp, sp, #%c[rounded_bytes]\n" \
                         "add x10, x19, #224\nmov x9, #0\n" \
                         ".rept %c[stack_words]\n" \
                         "ldr x11, [x10, x9]\nstr x11, [sp, x9]\nadd x9, x9, #8\n" \
                         ".endr\n" \
                         "bl %c[observe]\n" \
                         "mov sp, x19\nmsr nzcv, x20\n" \
                         "ldp q0, q1, [sp, #96]\nldp q2, q3, [sp, #128]\n" \
                         "ldp q4, q5, [sp, #160]\nldp q6, q7, [sp, #192]\n" \
                         "ldp x0, x1, [sp, #0]\nldp x2, x3, [sp, #16]\n" \
                         "ldp x4, x5, [sp, #32]\nldp x6, x7, [sp, #48]\n" \
                         "ldp x8, x19, [sp, #64]\nldp x20, x30, [sp, #80]\n" \
                         "add sp, sp, #224\n" \
                         "b fm_stock_" #function "\n" \
                         : : [observe] "i" (&(observer)), [rounded_bytes] "i" (((stack_bytes) + 15) & -16), \
                             [stack_words] "i" ((stack_bytes) / 8)); \
    } \
    FM_ENTRY_RECORD_2(function, fm_observe_##function)
#define FM_AARCH64_TYPED_OBSERVER_2(function, observer) FM_AARCH64_TYPED_OBSERVER(function, observer, 0)
#define FM_HOOK_ENTRY_OBSERVER(...) \
    X70MOD_SELECT_3(__VA_ARGS__, FM_AARCH64_TYPED_OBSERVER, FM_AARCH64_TYPED_OBSERVER_2)(__VA_ARGS__)

#endif /* !__aarch64__ */

#else /* __ASSEMBLER__ */

/* Stock-word literals are C preprocessor tokens in assembly too; the builder
 * defines the per-symbol names from the reference and target images. */
#define FM_STOCK_WORD(symbol) FM_STOCK_WORD_##symbol
#define FM_STOCK_WORD_NEXT(symbol) FM_STOCK_WORD_NEXT_##symbol
#define FM_TARGET_STOCK_WORD(symbol) FM_TARGET_STOCK_WORD_##symbol

.macro x70mod_record kind, address, value, expected, label, phase=0
    .pushsection .x70mod.strings, "a"
.Lx70mod_name\@:
    .asciz "\label"
    .popsection
    .pushsection .x70mod.hooks, "a"
.Lx70mod_hook\@:
#ifdef __aarch64__
    .balign 8
    .word \kind, 0
    .quad \address, \value, \expected, .Lx70mod_name\@
#else
    .balign 4
    .word \kind, \address, \value, \expected, .Lx70mod_name\@
#endif
    .popsection
    .if \phase
    .pushsection .x70mod.hook_phases, "a"
#ifdef __aarch64__
    .balign 8
    .quad .Lx70mod_hook\@
    .word \phase, 0
#else
    .balign 4
    .word .Lx70mod_hook\@, \phase
#endif
    .popsection
    .endif
.endm
.macro x70mod_code_record kind, address, value, expected, label, phase=0
    .if \phase
    x70mod_record \kind, \address, \value, \expected, \label, (0x100 | \phase)
    .else
    x70mod_record \kind, \address, \value, \expected, \label
    .endif
.endm
.macro fm_override name, phase=0
    x70mod_code_record X70MOD_KIND_OVERRIDE, 0, \name, 0, \name, \phase
.endm
.macro fm_hook_bl address, fn, phase=0
    x70mod_code_record X70MOD_KIND_BL, \address, \fn, 0, \fn, \phase
.endm
.macro fm_hook_call caller, callee, n, fn, phase=0
    x70mod_code_record X70MOD_KIND_CALL, \caller + \n, \fn, \callee, \fn, \phase
.endm
.macro fm_hook_b address, fn, phase=0
    x70mod_code_record X70MOD_KIND_B, \address, \fn, 0, \fn, \phase
.endm
.macro fm_hook_word address, value, expected, phase:req
    x70mod_record X70MOD_KIND_WORD, \address, \value, \expected, \address, \phase
.endm
.macro fm_hook_code_word address, value, expected, phase=0
    x70mod_code_record X70MOD_KIND_WORD, \address, \value, \expected, \address, \phase
.endm
.macro fm_hook_ptr address, fn, expected, phase:req
#ifdef __aarch64__
    x70mod_record X70MOD_KIND_PTR, \address, \fn, \expected, \fn, \phase
#else
    fm_hook_word \address, \fn, \expected, \phase
#endif
.endm
.macro fm_hook_insn address, thunk, expected, phase=0
    x70mod_code_record X70MOD_KIND_INSN, \address, \thunk, \expected, \thunk, \phase
.endm
#ifdef __aarch64__
/* Assemble the replay instruction into the expected field of the hook record.
 * Use a single location-independent instruction. */
.macro fm_hook_insn_replay address, thunk, instruction:vararg
    .pushsection .x70mod.strings, "a"
.Lx70mod_replay_name\@:
    .asciz "\thunk"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 8
    .word X70MOD_KIND_INSN, 0
    .quad \address, \thunk
    \instruction
    .word 0
    .quad .Lx70mod_replay_name\@
    .popsection
.endm
#endif
/* FM_HOOK_LONG_BRANCH: the two stock words at address (expected, expected_next) become
 * `ldr pc, [pc, #-4]` and the address of thunk. */
.macro fm_hook_long_branch address, thunk, expected, expected_next
    x70mod_record X70MOD_KIND_LONG_BRANCH, \address, \thunk, \expected, \thunk
    x70mod_record X70MOD_KIND_WORD, (\address + 4), \thunk, \expected_next, \thunk
.endm
.macro fm_hook_insn_target symbol, thunk, expected, target_word, phase=0
    .pushsection .x70mod.strings, "a"
.Lx70mod_insn_name\@:
    .asciz "\thunk"
    .popsection
    .pushsection .x70mod.hooks, "a"
    .balign 4
.Lx70mod_insn_hook\@:
    .word X70MOD_KIND_INSN, \symbol, \thunk, \expected, .Lx70mod_insn_name\@
    .popsection
    .if \phase
    .pushsection .x70mod.hook_phases, "a"
    .balign 4
    .word .Lx70mod_insn_hook\@, (0x100 | \phase)
    .popsection
    .endif
    .pushsection .x70mod.insn_targets, "a"
    .balign 4
.word .Lx70mod_insn_hook\@, \target_word
    .popsection
.endm
#endif /* __ASSEMBLER__ */
#endif /* FM_HOOK_H */
