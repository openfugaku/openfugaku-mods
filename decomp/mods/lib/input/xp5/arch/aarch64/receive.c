/* The UI loop's key read. The site (UI_KEY_RECEIVE_SITE) is the instruction
 * after the `bl` with which the UI loop's message step receives the next UI
 * message: x0 holds the receive's status and x19 the UI message the receive
 * filled (the message word, then its argument). Its word
 * (UI_KEY_RECEIVE_WORD) copies the status into a callee-saved register and
 * is position independent, so the thunk replays it. A key the filters keep
 * never reaches stock: the thunk goes back to UI_KEY_RECEIVE_AGAIN, the
 * instruction that loads the receive's argument before the same `bl`, and
 * stock waits for the next message. The one exception is a kept message
 * whose filter made stock's UI loop wait for the camera side (keys.h,
 * FM_InputXp5_afterFilters; the loop's mark is the byte at
 * UI_LOOP_WAITING): the thunk then resumes the step at UI_KEY_RECEIVE_LEAVE
 * with a status that is not zero in x0 and in the word's register, and the
 * step returns it as it returns a failed receive, so the loop starts its
 * next pass without a message. The leave address is the body's: the
 * instruction after the site where the step only tests the status, or the
 * step's return of the status where it would first report a failed receive. At the return of a call the
 * caller-saved registers other than x0 are dead, x30 included (the step
 * reloads it from its frame), and x19..x28 pass through untouched. */
#include <stdint.h>
#include "x70mod.h"
#include "../../keys.h"
#include "../../../include/target/fm_input_provider.h"
#include "input_xp5_target.generated.h"

#define STRING_(value) #value
#define STRING(value) STRING_(value)

const unsigned long FM_InputXp5_receiveResume = INPUT_XP5_UI_KEY_RECEIVE_SITE + 4;
const unsigned long FM_InputXp5_receiveAgain = INPUT_XP5_UI_KEY_RECEIVE_AGAIN;
const unsigned long FM_InputXp5_receiveLeave = INPUT_XP5_UI_KEY_RECEIVE_LEAVE;

/* FM_INPUT_XP5_KEEP_AND_YIELD for the thunk's assembly, and the status it
 * hands the step then: any value but zero means no message was received. */
#define RECEIVE_KEEP_AND_YIELD 2
#define RECEIVE_NO_MESSAGE 1
_Static_assert(RECEIVE_KEEP_AND_YIELD == FM_INPUT_XP5_KEEP_AND_YIELD, "the thunk compares this value");

static volatile unsigned int busy;

unsigned int FM_Input_providerEnter(void)
{
    unsigned long state;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(state) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return (unsigned int)state;
}

void FM_Input_providerLeave(unsigned int token)
{
    __sync_lock_release(&busy);
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)token) : "memory");
}

static int waiting(void)
{
    return *(const volatile uint8_t *)(uintptr_t)INPUT_XP5_UI_LOOP_WAITING != 0;
}

/* What becomes of the received message (enum FM_InputXp5Receive). A failed
 * receive is stock's to report. */
int FM_InputXp5_received(int status, const uint32_t *message)
{
    int before, kept;
    if (status)
        return FM_INPUT_XP5_PASS;
    before = waiting();
    kept = FM_InputXp5_deliver(message[0], message[1]);
    return FM_InputXp5_afterFilters(kept, before, waiting());
}

void FM_InputXp5_receive(void);
__asm__(
    ".section .text.FM_InputXp5_receive, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_InputXp5_receive\n"
    ".type FM_InputXp5_receive, %function\n"
    "FM_InputXp5_receive:\n"
    "    stp x0, x1, [sp, #-16]!\n"
    "    mov x1, x19\n"
    "    bl FM_InputXp5_received\n"
    "    cbnz w0, 1f\n"
    "    ldp x0, x1, [sp], #16\n"
    "    .inst " STRING(INPUT_XP5_UI_KEY_RECEIVE_WORD) "\n"
    "    adrp x16, FM_InputXp5_receiveResume\n"
    "    ldr x16, [x16, :lo12:FM_InputXp5_receiveResume]\n"
    "    br x16\n"
    "1:\n"
    "    add sp, sp, #16\n"
    "    cmp w0, #" STRING(RECEIVE_KEEP_AND_YIELD) "\n"
    "    b.eq 2f\n"
    "    adrp x16, FM_InputXp5_receiveAgain\n"
    "    ldr x16, [x16, :lo12:FM_InputXp5_receiveAgain]\n"
    "    br x16\n"
    "2:\n"
    "    mov w0, #" STRING(RECEIVE_NO_MESSAGE) "\n"
    "    .inst " STRING(INPUT_XP5_UI_KEY_RECEIVE_WORD) "\n"
    "    adrp x16, FM_InputXp5_receiveLeave\n"
    "    ldr x16, [x16, :lo12:FM_InputXp5_receiveLeave]\n"
    "    br x16\n"
    ".size FM_InputXp5_receive, . - FM_InputXp5_receive\n");

FM_HOOK_INSN(INPUT_XP5_UI_KEY_RECEIVE_SITE, FM_InputXp5_receive, INPUT_XP5_UI_KEY_RECEIVE_WORD);
