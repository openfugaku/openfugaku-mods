/* The hook declarations of a films source on the host: which stock caller each one takes over. */
#pragma once
void host_hook(const char *caller, const char *callee, void (*handler)(int, int));
#define FM_HOOK_CALL(caller, callee, index, handler) \
    __attribute__((constructor)) static void hook_##caller(void) { host_hook(#caller, #callee, handler); }
