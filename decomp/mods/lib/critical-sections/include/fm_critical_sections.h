#ifndef FM_CRITICAL_SECTIONS_H
#define FM_CRITICAL_SECTIONS_H

/* The selected platform must place each shared lock and the data it protects
 * in memory visible to every participating core. A lock starts zeroed and
 * is not recursive. These operations never sleep. */
typedef struct { volatile unsigned int word; } FM_CriticalLock;
typedef unsigned int FM_CriticalToken;

FM_CriticalToken FM_Critical_localEnter(void);
void FM_Critical_localLeave(FM_CriticalToken token);
FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock);
int FM_Critical_tryLock(FM_CriticalLock *lock, FM_CriticalToken *token);
void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token);
void FM_Critical_publish(void);
unsigned int FM_Critical_coreCount(void);

/* Spin on a lock word whose caller has already masked interrupts on this
 * core, and release it. A release build spins exactly as before. A debug
 * build (X70MOD_DEBUG) stores the holder's core in the word: a spin on a word
 * this core holds, or one that outlasts FM_CRITICAL_SPIN_LIMIT attempts,
 * reports a fault through the provider instead of hanging silently. */
#ifndef FM_CRITICAL_SPIN_LIMIT
#define FM_CRITICAL_SPIN_LIMIT (1u << 28)
#endif

enum FM_CriticalFaultKind {
    FM_CRITICAL_FAULT_RECURSION = 1,
    FM_CRITICAL_FAULT_TIMEOUT = 2,
};

#ifdef X70MOD_DEBUG
void FM_Critical_spinChecked(volatile unsigned int *word, const void *caller);
#define FM_Critical_spin(word) FM_Critical_spinChecked((word), __builtin_return_address(0))
#else
#define FM_Critical_spin(word) do { while (__sync_lock_test_and_set((word), 1)) {} } while (0)
#endif
#define FM_Critical_spinRelease(word) __sync_lock_release(word)

#endif
