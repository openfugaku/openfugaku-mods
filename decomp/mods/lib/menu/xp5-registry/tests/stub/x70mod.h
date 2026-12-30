#define FM_OVERRIDE(function)
#define FM_HOOK_CALL(caller, callee, ordinal, target) \
    __attribute__((used)) static __typeof__(&target) const target##_hook = &target
