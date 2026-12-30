/* The hooks the X70 adapter declares, kept for the check to run. */
#define HOST_CAT_(a, b) a##b
#define HOST_CAT(a, b) HOST_CAT_(a, b)
void host_hook_call(void *caller, void *callee, unsigned int occurrence, void (*handler)(void));
#define FM_HOOK_CALL(caller, callee, occurrence, handler) \
    __attribute__((constructor)) static void HOST_CAT(host_hook_, __COUNTER__)(void) \
    { host_hook_call((void *)(caller), (void *)(callee), (occurrence), (handler)); } \
    _Static_assert((occurrence) > 0, "one-based call")
