#define FM_OVERRIDE(function)
#define FM_HOOK_NAME_(target, line) target##_hook_##line
#define FM_HOOK_NAME(target, line) FM_HOOK_NAME_(target, line)
#define FM_HOOK_CALL(caller, callee, ordinal, target) \
    __attribute__((used)) static __typeof__(&target) const FM_HOOK_NAME(target, __LINE__) = &target
#define FM_HOOK_INSN(site, target, old) _Static_assert((old) != 0, "instruction hook")
