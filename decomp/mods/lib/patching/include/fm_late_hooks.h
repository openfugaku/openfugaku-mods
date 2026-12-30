#ifndef FM_LATE_HOOKS_H
#define FM_LATE_HOOKS_H
/* A late hook replaces one stock instruction with a B or BL to mod code, as
 * FM_HOOK_BL does, but at run time: the card image keeps the stock
 * instruction, and a loader writes the branch once the mod code it reaches
 * can run. On the X-H2 card boot, stock code in region 4 runs from early
 * boot, before region 5, which holds the card region, is mapped executable;
 * a branch into region 5 written into the image faults there (O220, D7).
 * Each declaration puts one entry in .x70mod.late_hooks, which the linker
 * keeps between __fm_late_hooks_start and __fm_late_hooks_end. The loader
 * writes an entry only when the site's page translates to itself for writes
 * and the site still holds old. */
typedef struct FM_LateHook {
    __UINTPTR_TYPE__ site;   /* the instruction to replace */
    __UINTPTR_TYPE__ target; /* where the branch goes */
    unsigned int old;     /* the instruction the site must hold */
    unsigned int link;    /* 1: BL, 0: B */
} FM_LateHook;

extern const FM_LateHook __fm_late_hooks_start[], __fm_late_hooks_end[];

enum FM_LateHookStatus {
    FM_LateHookStatus_WRITTEN = 1, FM_LateHookStatus_NOT_WRITABLE, FM_LateHookStatus_UNEXPECTED_WORD,
    FM_LateHookStatus_OUT_OF_RANGE, FM_LateHookStatus_ALREADY_WRITTEN, FM_LateHookStatus_WRITE_FAILED,
};
typedef struct FM_LateHookResult {
    unsigned int result, word; /* result: an FM_LateHookStatus */
    __UINTPTR_TYPE__ par;
} FM_LateHookResult;
/* A late word edit changes selected bits of one stock word at run time, as
 * FM_LateHook_apply does for a branch: the word's bits under expected_mask must
 * equal expected, and its bits under value_mask become value (value has no bits
 * outside value_mask). Bits under neither mask, such as a register number, are
 * kept. An edit whose value bits already hold value, with every other expected bit
 * still stock, counts as written. */
typedef struct FM_LateWord {
    __UINTPTR_TYPE__ site;
    unsigned int expected, expected_mask, value, value_mask;
} FM_LateWord;
_Static_assert(sizeof(FM_LateWord) == sizeof(__UINTPTR_TYPE__) + 16, "late word layout");

/* Check the current address space without changing translation tables or
 * permissions. A rejected page is never dereferenced. Existing identical
 * branches are accepted, making application idempotent. */
void FM_LateHook_apply(const FM_LateHook *, FM_LateHookResult *);
/* The same checked, idempotent write for a FM_LateWord. UNEXPECTED_WORD: the
 * stock bits differ; OUT_OF_RANGE: unaligned site or a value outside its mask. */
void FM_LateHook_applyWord(const FM_LateWord *, FM_LateHookResult *);
__UINTPTR_TYPE__ FM_LateHook_translate(__UINTPTR_TYPE__ page);
/* Undo FM_LateHook_apply: a site that still holds the record's branch gets old
 * back, with the same checks and cache maintenance. WRITTEN: restored;
 * ALREADY_WRITTEN: the site already holds old; UNEXPECTED_WORD: the site holds
 * neither, so it does not branch to the record's target and is left alone. */
void FM_LateHook_restore(const FM_LateHook *, FM_LateHookResult *);
/* Restore count records, the last one first. 0 when a site could not be
 * written and may still branch to the mod; call again later. */
int FM_LateHook_restoreAll(const FM_LateHook *, unsigned int count);
/* Undo FM_LateHook_applyWord: a word whose value bits hold value gets the stock
 * bits of expected back under value_mask; other bits are kept. ALREADY_WRITTEN:
 * the value bits are stock; UNEXPECTED_WORD: they hold neither. */
void FM_LateHook_restoreWord(const FM_LateWord *, FM_LateHookResult *);
#define FM_LATE_HOOK_CAT_(a, b) a##b
#define FM_LATE_HOOK_CAT(a, b) FM_LATE_HOOK_CAT_(a, b)
#define FM_LATE_HOOK_(link, site, old, target)                                          \
    static const FM_LateHook FM_LATE_HOOK_CAT(FM_LateHook_entry_, __COUNTER__)         \
        __attribute__((used, section(".x70mod.late_hooks"), aligned(8))) = {             \
            (__UINTPTR_TYPE__)(site), (__UINTPTR_TYPE__)(target), (old), (link)}
/* Replaces the instruction old at site with a BL to target. */
#define FM_LATE_HOOK_BL(site, old, target) FM_LATE_HOOK_(1u, site, old, target)
/* Replaces the instruction old at site with a B to target. */
#define FM_LATE_HOOK_B(site, old, target) FM_LATE_HOOK_(0u, site, old, target)
#endif
