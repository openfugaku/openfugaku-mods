/* The hooked entry becomes a pointer the check calls; stock's own function is the check's. */
#pragma once
#define FM_HOOK_ENTRY(function, handler) __typeof__(function) *hook_##function = handler
#define FM_STOCK(function) function
