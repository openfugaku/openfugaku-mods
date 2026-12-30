#ifndef FM_PAYLOAD_HOOKS_H
#define FM_PAYLOAD_HOOKS_H
/* Stock words a payload-mode build patches. A payload is loaded after boot,
 * so its hooks cannot be part of a firmware image: decomp/tools/mod_aarch64.py
 * fills fm_payload_hook_words after linking, and the payload's start calls
 * FM_PayloadHooks_install once. A hook or FM_OVERRIDE whose site cannot
 * branch to the payload directly reaches it through a veneer in the target's
 * payload island (stock zero padding near the code). The table lists every
 * veneer word before the branch words that reach those veneers. */
typedef struct FM_PayloadHookWord {
    unsigned long address;
    unsigned int old;   /* what stock holds there */
    unsigned int value; /* what the payload writes */
} FM_PayloadHookWord;
_Static_assert(sizeof(FM_PayloadHookWord) == 16, "payload hook word layout");
#define FM_PAYLOAD_HOOK_CAPACITY 128u
extern FM_PayloadHookWord fm_payload_hook_words[FM_PAYLOAD_HOOK_CAPACITY];
extern unsigned int fm_payload_hook_words_count;
enum FM_PayloadHooksStatus {
    FM_PayloadHooksStatus_INSTALLED = 1,
    FM_PayloadHooksStatus_ALREADY_INSTALLED,
    FM_PayloadHooksStatus_NOT_WRITABLE,    /* a page does not translate to itself for EL1 writes */
    FM_PayloadHooksStatus_UNEXPECTED_WORD, /* a word holds neither its stock nor its payload value */
    FM_PayloadHooksStatus_WRITE_FAILED,    /* a written word did not read back */
    FM_PayloadHooksStatus_TOO_MANY,        /* the count exceeds the table */
};
typedef struct FM_PayloadHooksResult {
    unsigned int status;  /* an FM_PayloadHooksStatus */
    unsigned int index;   /* the table entry that decided a refusal or a failed write */
    unsigned int word;    /* what that entry's address held */
    unsigned int written; /* words this call wrote */
    unsigned long par;    /* PAR_EL1 for a page that did not translate */
} FM_PayloadHooksResult;
_Static_assert(sizeof(FM_PayloadHooksResult) == 24, "payload hooks result layout");
/* The last install's result. A loader that starts the payload reads it by
 * symbol from the build's manifest. */
extern FM_PayloadHooksResult fm_payload_hooks_result;
/* Checks every word first: its page translates to itself for writes, and it
 * holds its stock or its payload value. Writes nothing when one fails. Then
 * writes, in table order, each word that still holds its stock value, reads it
 * back and synchronizes it for instruction fetch, so no branch is written
 * before the veneer it reaches. A second call finds every word written and
 * changes nothing.
 *
 * An override replaces a function's first instruction, which is not a branch.
 * The Arm architecture defines concurrent modification and execution only
 * when both the old and new instructions are branches, NOP, BRK, SVC, HVC,
 * SMC or ISB, so install an override when no other core can be running that
 * function's entry. */
unsigned int FM_PayloadHooks_install(void); /* returns fm_payload_hooks_result.status */
#endif
