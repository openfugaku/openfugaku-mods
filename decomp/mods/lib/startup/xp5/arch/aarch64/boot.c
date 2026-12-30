/* X-Processor 5 image-mode startup provider: delivers Settings, ScreenOn and
 * Background boot events and applies main-phase hook words after
 * flashloader_action0 finishes loading section 5. */
#include "x70mod.h"
#include "startup_xp5_target.generated.h"
#include "fm_event.h"
#include "fm_late_hooks.h"
#include "fm_code_cache.h"

struct FM_StartupXp5Word {
    unsigned long address;
    unsigned int old;
    unsigned int value;
};
_Static_assert(sizeof(struct FM_StartupXp5Word) == 16, "startup word layout");

/* Populated in region.bin by mod_aarch64.py for deferred main-phase hooks.
 * Kept in .data (not .bss) so the builder's binary patches land in the image. */
struct FM_StartupXp5Word FM_StartupXp5_mainWords[64] __attribute__((section(".data"))) = {{0}};
unsigned int FM_StartupXp5_mainWordsCount __attribute__((section(".data"))) = 0;

volatile unsigned int FM_StartupXp5_settingsCount;
volatile unsigned int FM_StartupXp5_screenOnCount;
volatile unsigned int FM_StartupXp5_backgroundCount;
volatile unsigned int FM_StartupXp5_lateApplied;
volatile unsigned int FM_StartupXp5_lateFailed;

const unsigned long FM_StartupXp5_settingsCallee = STARTUP_XP5_STARTUP_SETTINGS_CALLEE;
const unsigned long FM_StartupXp5_flashloaderCallee = STARTUP_XP5_STARTUP_FLASHLOADER_CALLEE;

extern void FM_StartupXp5_settingsHook(void);
extern void FM_StartupXp5_flashloaderHook(void);
extern void FM_StartupXp5_runRange(const FM_Subscriber *first, const FM_Subscriber *end);

FM_HOOK_BL(STARTUP_XP5_STARTUP_SETTINGS_CALL_SITE, FM_StartupXp5_settingsHook);
FM_HOOK_BL(STARTUP_XP5_STARTUP_FLASHLOADER_CALL_SITE, FM_StartupXp5_flashloaderHook);

static int settings_done;
static int screen_on_done;
static int background_done;

static void apply_deferred_word(const struct FM_StartupXp5Word *entry)
{
    const unsigned long page = entry->address & ~4095ul;
    const unsigned long par = FM_LateHook_translate(page);
    if ((par & 1) || (par & 0x0000fffffffff000ul) != page || (entry->address & 3)) {
        FM_StartupXp5_lateFailed++;
        return;
    }
    volatile unsigned int *word = (volatile unsigned int *)entry->address;
    unsigned int current = *word;
    if (current == entry->value) {
        FM_StartupXp5_lateApplied++;
        return;
    }
    if (current != entry->old) {
        FM_StartupXp5_lateFailed++;
        return;
    }
    *word = entry->value;
    FM_Caches_syncCode(entry->address, 4);
    if (*word == entry->value)
        FM_StartupXp5_lateApplied++;
    else
        FM_StartupXp5_lateFailed++;
}

void FM_StartupXp5_onSettings(void)
{
    if (__atomic_exchange_n(&settings_done, 1, __ATOMIC_ACQ_REL))
        return;
    FM_StartupXp5_runRange(__start_fm_ev_FM_BootSettings, __stop_fm_ev_FM_BootSettings);
    FM_StartupXp5_settingsCount++;
}

void FM_StartupXp5_onScreenOn(void)
{
    if (__atomic_exchange_n(&screen_on_done, 1, __ATOMIC_ACQ_REL))
        return;
    FM_Event_dispatchState(__start_fm_ev_FM_BootScreenOn, __stop_fm_ev_FM_BootScreenOn);
    FM_StartupXp5_screenOnCount++;
}

void FM_StartupXp5_onAfterFlashloader(void)
{
    if (__atomic_exchange_n(&background_done, 1, __ATOMIC_ACQ_REL))
        return;
    for (const FM_LateHook *hook = __fm_late_hooks_start; hook < __fm_late_hooks_end; hook++) {
        FM_LateHookResult result;
        FM_LateHook_apply(hook, &result);
        if (result.result == FM_LateHookStatus_WRITTEN ||
            result.result == FM_LateHookStatus_ALREADY_WRITTEN)
            FM_StartupXp5_lateApplied++;
        else
            FM_StartupXp5_lateFailed++;
    }
    unsigned int count = FM_StartupXp5_mainWordsCount;
    if (count > sizeof(FM_StartupXp5_mainWords) / sizeof(FM_StartupXp5_mainWords[0]))
        count = sizeof(FM_StartupXp5_mainWords) / sizeof(FM_StartupXp5_mainWords[0]);
    for (unsigned int i = 0; i < count; i++)
        apply_deferred_word(&FM_StartupXp5_mainWords[i]);
    FM_Event_dispatchState(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
    FM_StartupXp5_backgroundCount++;
}
