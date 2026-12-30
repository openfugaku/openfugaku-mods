#ifndef FM_FOCUS_XP5_PATCH_H
#define FM_FOCUS_XP5_PATCH_H

#include <stdint.h>

typedef struct FM_FocusPatchHook {
    uint64_t site;
    uint64_t target;
    uint32_t old;
    uint32_t link;
} FM_FocusPatchHook;
_Static_assert(sizeof(FM_FocusPatchHook) == 24, "late hook layout");

enum {
    FM_FOCUS_PATCH_WRITTEN = 1,
    FM_FOCUS_PATCH_NOT_WRITABLE,
    FM_FOCUS_PATCH_UNEXPECTED_WORD,
    FM_FOCUS_PATCH_OUT_OF_RANGE,
    FM_FOCUS_PATCH_ALREADY_WRITTEN,
    FM_FOCUS_PATCH_WRITE_FAILED,
};

typedef struct FM_FocusPatchResult {
    uint32_t result;
    uint32_t word;
    uint64_t par;
} FM_FocusPatchResult;
_Static_assert(sizeof(FM_FocusPatchResult) == 16, "late hook result layout");

uint64_t FM_FocusPatch_translate(uint64_t page);
void FM_FocusPatch_syncCode(uint64_t start, uint64_t bytes);
void FM_FocusPatch_flushData(uint64_t start, uint64_t bytes);
void FM_FocusPatch_apply(const FM_FocusPatchHook *hook, FM_FocusPatchResult *result);

#endif
