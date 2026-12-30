#include "fm_critical_sections.h"
#include "target/fm_critical_provider.h"

FM_CriticalToken FM_Critical_localEnter(void)
{ return FM_CriticalProvider_mask(); }

void FM_Critical_localLeave(FM_CriticalToken token)
{ FM_CriticalProvider_restore(token); }

FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock)
{
    FM_CriticalToken token = FM_CriticalProvider_mask();
    FM_Critical_spin(&lock->word);
    return token;
}

#ifdef X70MOD_DEBUG
/* The word holds its holder's core, so a spin can tell a holder on this core,
 * which can never release while this core spins with interrupts masked, from
 * one on another core. */
void FM_Critical_spinChecked(volatile unsigned int *word, const void *caller)
{
    unsigned int self = FM_CriticalProvider_core(), spins = 0, owner;
    while ((owner = __sync_val_compare_and_swap(word, 0u, self)) != 0) {
        if (owner == self) {
            FM_CriticalProvider_fault(FM_CRITICAL_FAULT_RECURSION, word, owner, caller);
            return;
        }
        if (++spins == FM_CRITICAL_SPIN_LIMIT) {
            FM_CriticalProvider_fault(FM_CRITICAL_FAULT_TIMEOUT, word, owner, caller);
            return;
        }
    }
}
#endif

int FM_Critical_tryLock(FM_CriticalLock *lock, FM_CriticalToken *token)
{
    FM_CriticalToken saved = FM_CriticalProvider_mask();
#ifdef X70MOD_DEBUG
    if (__sync_val_compare_and_swap(&lock->word, 0u, FM_CriticalProvider_core()) != 0) {
#else
    if (__sync_lock_test_and_set(&lock->word, 1)) {
#endif
        FM_CriticalProvider_restore(saved);
        return 0;
    }
    *token = saved;
    return 1;
}

void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token)
{
    FM_Critical_spinRelease(&lock->word);
    FM_CriticalProvider_restore(token);
}

void FM_Critical_publish(void) { __sync_synchronize(); }
unsigned int FM_Critical_coreCount(void) { return FM_CriticalProvider_coreCount(); }
