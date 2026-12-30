/* The X-Processor Pro and X-Processor 4 provider with the shared chain: a
 * button stock numbers above the notification line is a key with a lifetime,
 * and one key goes on to stock as the other for the whole press. */
#include <assert.h>
#include "fm_input.h"
#include "target/fm_input_provider.h"
#include "fm_critical_sections.h"

enum { KEY_AE_LOCK = 0x2023, KEY_Q = 0x2a, KEY_DOOR = 0x202d };

FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock) { return lock->word++; }
void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token) { lock->word = token; }

extern void (*check_boot_handler)(void);
static unsigned int posted, posts;

int xpp_menu_post_given_back_key(unsigned int code)
{
    posted = code;
    ++posts;
    return 0;
}

static void send(unsigned int code, enum FM_InputPhase phase)
{
    struct FM_InputEvent event = {0};
    event.control = code;
    event.phase = phase;
    FM_Input_sendToStock(&event);
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (phase != FM_INPUT_KEY_PRESS) return 0;
    if (code == KEY_AE_LOCK) return FM_INPUT_KEY_TO_STOCK(KEY_Q);
    /* A state of the body is no key: it cannot go on as one. */
    if (code == KEY_DOOR) return FM_INPUT_KEY_TO_STOCK(KEY_Q);
    return 0;
}

int main(void)
{
    assert(FM_Input_codeKind(1) == FM_INPUT_CODE_KEY);
    assert(FM_Input_codeKind(KEY_AE_LOCK) == FM_INPUT_CODE_KEY);
    assert(FM_Input_codeKind(KEY_DOOR) == FM_INPUT_CODE_OTHER);
    assert(FM_Input_codeKind(0x8034) == FM_INPUT_CODE_OTHER);
    assert(FM_Input_keyFilterRegister(filter) == 0);
    assert(FM_Input_keyFilterDispatch(KEY_AE_LOCK, 0, FM_INPUT_KEY_PRESS) == FM_INPUT_KEY_TO_STOCK(KEY_Q));
    assert(FM_Input_keyHeld(KEY_AE_LOCK) && FM_Input_keyHeld(KEY_Q));
    assert(FM_Input_keyFilterDispatch(KEY_AE_LOCK, 0, FM_INPUT_KEY_REPEAT) == FM_INPUT_KEY_TO_STOCK(KEY_Q));
    assert(FM_Input_keyFilterDispatch(KEY_AE_LOCK, 0, FM_INPUT_KEY_RELEASE) == FM_INPUT_KEY_TO_STOCK(KEY_Q));
    assert(!FM_Input_keyHeld(KEY_AE_LOCK) && !FM_Input_keyHeld(KEY_Q));
    assert(FM_Input_keyFilterDispatch(KEY_DOOR, 0, FM_INPUT_KEY_PRESS) == 0);
    assert(!FM_Input_keyHeld(KEY_DOOR));
    /* A key given back to stock goes to lib/menu's poster, once it has been
     * handed over at boot: a press posts the whole key, and a code past the
     * notification line posts nothing. */
    send(KEY_Q, FM_INPUT_PRESS);
    assert(posts == 0);
    check_boot_handler();
    send(KEY_Q, FM_INPUT_PRESS);
    send(KEY_Q, FM_INPUT_RELEASE);
    send(KEY_DOOR, FM_INPUT_PRESS);
    send(KEY_AE_LOCK, FM_INPUT_PRESS);
    assert(posts == 1 && posted == KEY_Q);
    return 0;
}
