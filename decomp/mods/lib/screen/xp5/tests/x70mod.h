/* Call the registered hook through the stock signature. */
#define FM_HOOK_CALL(caller, callee, count, replacement) \
    static __typeof__(&callee) const submit = replacement
