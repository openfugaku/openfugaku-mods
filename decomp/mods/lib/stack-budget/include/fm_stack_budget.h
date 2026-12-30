#ifndef FM_STACK_BUDGET_H
#define FM_STACK_BUDGET_H

/* A function that calls itself, at most `depth` frames deep under a guard of
 * its own. The stack budget check (decomp/tools/mod_stack_budget.py) counts
 * its frame that many times instead of failing the recursion. The record is
 * unloaded metadata of the object; the image link discards it. */
#define FM_STACK_RECURSION_STRING_(value) #value
#define FM_STACK_RECURSION_STRING(value) FM_STACK_RECURSION_STRING_(value)
#if defined(__APPLE__)
#define FM_STACK_RECURSION(function, depth)
#define FM_STACK_TASK(function, bytes)
#else
/* ARM assembly reads '@' as a comment; the other targets spell a type '@'. */
#if defined(__arm__)
#define FM_STACK_RECURSION_PROGBITS_ "%progbits"
#else
#define FM_STACK_RECURSION_PROGBITS_ "@progbits"
#endif
#define FM_STACK_RECURSION(function, depth) \
    __asm__(".pushsection .x70mod.stack_recursion,\"\"," FM_STACK_RECURSION_PROGBITS_ "\n" \
            ".balign 4\n.long " FM_STACK_RECURSION_STRING(depth) "\n.asciz \"" #function "\"\n" \
            ".popsection")
/* A task's entry and the bytes of the stack it is started on, FM_TaskConfig's
 * `stack_bytes`: write both from one constant, a plain number. The check fails
 * the build when the entry's deepest direct call path leaves less than 1 KiB
 * of that stack for stock's frames. Declared in the source that defines the
 * entry. A task that outgrows its stack writes over whatever lies below it. */
#define FM_STACK_TASK(function, bytes) \
    __asm__(".pushsection .x70mod.stack_task,\"\"," FM_STACK_RECURSION_PROGBITS_ "\n" \
            ".balign 4\n.long " FM_STACK_RECURSION_STRING(bytes) "\n.asciz \"" #function "\"\n" \
            ".popsection")
#endif

#endif
