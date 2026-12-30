/* Placement and hook macros, empty for the host check. */
#ifndef STILL_RECORD_TEST_X70MOD_H
#define STILL_RECORD_TEST_X70MOD_H
#define X70_SHARED
#define FM_HOOK_CALL(caller, stock, count, replacement) typedef int still_record_hook_##caller
#endif
