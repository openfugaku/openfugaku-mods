/* presence.c's hooks have no host form: the test calls what they call. */
#ifndef X70MOD_H
#define X70MOD_H
#define X70_SHARED
#define FM_HOOK_INSN(where, function, word) _Static_assert(1, "")
#define __asm__(...) _Static_assert(1, "")
#endif
