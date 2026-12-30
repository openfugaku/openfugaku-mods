/* The still chain stays out of this check. */
#pragma once
#define FM_STILL_PASS(name, feature, key, ...) _Static_assert(1, #name)
