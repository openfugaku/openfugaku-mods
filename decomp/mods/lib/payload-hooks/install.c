#include "fm_late_hooks.h"
#include "fm_code_cache.h"
#include "fm_payload_hooks.h"

/* Filled after linking by decomp/tools/mod_aarch64.py. In an ELF image the
 * table is in .data, so its zeros are image bytes the builder can replace
 * rather than BSS; host tests (Mach-O) take the default section. */
#ifdef __ELF__
#define FM_PAYLOAD_HOOKS_DATA __attribute__((used, section(".data.fm_payload_hooks"), aligned(16)))
#else
#define FM_PAYLOAD_HOOKS_DATA __attribute__((used, aligned(16)))
#endif
FM_PayloadHookWord fm_payload_hook_words[FM_PAYLOAD_HOOK_CAPACITY] FM_PAYLOAD_HOOKS_DATA;
unsigned int fm_payload_hook_words_count FM_PAYLOAD_HOOKS_DATA;
FM_PayloadHooksResult fm_payload_hooks_result;

static unsigned int refuse(FM_PayloadHooksResult *result, unsigned int status, unsigned int index,
                           unsigned int word)
{
    result->status = status;
    result->index = index;
    result->word = word;
    return status;
}

unsigned int FM_PayloadHooks_install(void)
{
    FM_PayloadHooksResult *result = &fm_payload_hooks_result;
    const volatile FM_PayloadHookWord *words = fm_payload_hook_words;
    const unsigned int count = *(const volatile unsigned int *)&fm_payload_hook_words_count;
    result->written = 0;
    result->par = 0;
    if (count > FM_PAYLOAD_HOOK_CAPACITY)
        return refuse(result, FM_PayloadHooksStatus_TOO_MANY, count, 0);
    unsigned long checked_page = 1; /* no page is odd */
    unsigned int pending = 0;
    for (unsigned int index = 0; index < count; ++index) {
        const unsigned long address = words[index].address;
        const unsigned long page = address & ~4095ul;
        if (page != checked_page) {
            const unsigned long par = FM_LateHook_translate(page);
            if ((par & 1) || (par & 0x0000fffffffff000ul) != page || (address & 3)) {
                result->par = par;
                return refuse(result, FM_PayloadHooksStatus_NOT_WRITABLE, index, 0);
            }
            checked_page = page;
        }
        const unsigned int held = *(const volatile unsigned int *)address;
        if (held == words[index].old && held != words[index].value)
            ++pending;
        else if (held != words[index].value)
            return refuse(result, FM_PayloadHooksStatus_UNEXPECTED_WORD, index, held);
    }
    if (pending == 0)
        return refuse(result, FM_PayloadHooksStatus_ALREADY_INSTALLED, count, 0);
    for (unsigned int index = 0; index < count; ++index) {
        volatile unsigned int *word = (volatile unsigned int *)words[index].address;
        const unsigned int value = words[index].value;
        if (*word == value)
            continue;
        *word = value;
        FM_Caches_syncCode(words[index].address, 4);
        if (*word != value)
            return refuse(result, FM_PayloadHooksStatus_WRITE_FAILED, index, *word);
        ++result->written;
    }
    return refuse(result, FM_PayloadHooksStatus_INSTALLED, count, 0);
}
