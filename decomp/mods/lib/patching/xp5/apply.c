#include "../include/fm_late_hooks.h"
#include "fm_code_cache.h"

_Static_assert(sizeof(FM_LateHook) == 24, "late hook layout");

static int writable(unsigned long site, FM_LateHookResult *result)
{
    const unsigned long page = site & ~4095ul;
    result->word = 0;
    result->par = FM_LateHook_translate(page);
    if ((result->par & 1) || (result->par & 0x0000fffffffff000ul) != page) {
        result->result = FM_LateHookStatus_NOT_WRITABLE;
        return 0;
    }
    return 1;
}

/* Checks a record and gives its branch instruction; 0 when it is refused. */
static unsigned int branchOf(const FM_LateHook *hook, FM_LateHookResult *result)
{
    const long offset = (long)(hook->target - hook->site);
    if (!writable(hook->site, result))
        return 0;
    if ((hook->site & 3) || hook->link > 1 || offset < -(1l << 27) ||
        offset >= 1l << 27 || (offset & 3)) {
        result->result = FM_LateHookStatus_OUT_OF_RANGE;
        return 0;
    }
    return (hook->link ? 0x94000000u : 0x14000000u) |
           (unsigned int)(((unsigned long)offset >> 2) & ((1ul << 26) - 1));
}

/* Replaces from with to at site; from has been checked. */
static void replace(unsigned long site, unsigned int to, FM_LateHookResult *result)
{
    volatile unsigned int *word = (volatile unsigned int *)site;
    *word = to;
    FM_Caches_syncCode(site, 4);
    result->word = *word;
    result->result = result->word == to ? FM_LateHookStatus_WRITTEN : FM_LateHookStatus_WRITE_FAILED;
}

void FM_LateHook_apply(const FM_LateHook *hook, FM_LateHookResult *result)
{
    const unsigned int branch = branchOf(hook, result);
    if (!branch)
        return;
    result->word = *(volatile unsigned int *)hook->site;
    if (result->word == branch) {
        result->result = FM_LateHookStatus_ALREADY_WRITTEN;
        return;
    }
    if (result->word != hook->old) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    replace(hook->site, branch, result);
}

void FM_LateHook_restore(const FM_LateHook *hook, FM_LateHookResult *result)
{
    const unsigned int branch = branchOf(hook, result);
    if (!branch)
        return;
    result->word = *(volatile unsigned int *)hook->site;
    if (result->word == hook->old) {
        result->result = FM_LateHookStatus_ALREADY_WRITTEN;
        return;
    }
    if (result->word != branch) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    replace(hook->site, hook->old, result);
}

int FM_LateHook_restoreAll(const FM_LateHook *hooks, unsigned int count)
{
    int restored = 1;
    while (count--) {
        FM_LateHookResult result;
        FM_LateHook_restore(&hooks[count], &result);
        if (result.result == FM_LateHookStatus_NOT_WRITABLE || result.result == FM_LateHookStatus_WRITE_FAILED)
            restored = 0;
    }
    return restored;
}

void FM_LateHook_applyWord(const FM_LateWord *edit, FM_LateHookResult *result)
{
    if (!writable(edit->site, result))
        return;
    if ((edit->site & 3) || (edit->value & ~edit->value_mask)) {
        result->result = FM_LateHookStatus_OUT_OF_RANGE;
        return;
    }
    volatile unsigned int *word = (volatile unsigned int *)edit->site;
    const unsigned int current = *word;
    const unsigned int kept = edit->expected_mask & ~edit->value_mask;
    result->word = current;
    if ((current & kept) != (edit->expected & kept)) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    if ((current & edit->value_mask) == edit->value) {
        result->result = FM_LateHookStatus_ALREADY_WRITTEN;
        return;
    }
    if ((current & edit->expected_mask) != edit->expected) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    replace(edit->site, (current & ~edit->value_mask) | edit->value, result);
}

void FM_LateHook_restoreWord(const FM_LateWord *edit, FM_LateHookResult *result)
{
    if (!writable(edit->site, result))
        return;
    if ((edit->site & 3) || (edit->value & ~edit->value_mask)) {
        result->result = FM_LateHookStatus_OUT_OF_RANGE;
        return;
    }
    const unsigned int current = *(volatile unsigned int *)edit->site;
    const unsigned int kept = edit->expected_mask & ~edit->value_mask;
    const unsigned int stock = edit->expected & edit->value_mask;
    result->word = current;
    if ((current & kept) != (edit->expected & kept)) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    if ((current & edit->value_mask) == stock) {
        result->result = FM_LateHookStatus_ALREADY_WRITTEN;
        return;
    }
    if ((current & edit->value_mask) != edit->value) {
        result->result = FM_LateHookStatus_UNEXPECTED_WORD;
        return;
    }
    replace(edit->site, (current & ~edit->value_mask) | stock, result);
}
