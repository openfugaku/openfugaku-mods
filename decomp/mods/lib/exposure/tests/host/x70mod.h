#include "fm_mod_declarations.h"
#define FM_HOOK_CALL(caller, callee, occurrence, replacement) \
    _Static_assert(sizeof(&(caller)) && sizeof(&(callee)) && (occurrence) > 0 && sizeof(&(replacement)), "hook")
