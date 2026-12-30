/* The hook and its entry in ARM assembly stay out of the host build; test_still_header.py reads the bytes they rely on. */
#pragma once
#define FM_HOOK_BL(address, handler) _Static_assert(1, "hook")
#define __asm__(text)
#define naked
