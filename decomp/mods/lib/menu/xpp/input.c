/* lib/menu on the X-Processor Pro and X-Processor 4: the UI events the key filters and the
 * input observer see. The filter chain is lib/input's (fm_input.h); this body's event and
 * limits: README.md ("Key filters").
 *
 * The `ui` task's event step (post.c's ui_next_event hook) calls xpp_menu_input after stock
 * split the event: the code is the key or event code, the argument the X70's operation
 * identity, and the flags halfword the key phase (0 press, 0x400 repeat, 0x800 release),
 * given to filters in fm_input.h's phase values. */
#include "x70_menu.h"
#include "fm_input.h"

void (*x70_menu_input_observer)(unsigned int, unsigned int, unsigned int);
int (*x70_menu_presenter_open)(void);
int (*x70_menu_key_reassigned)(unsigned int);

static unsigned int phase_of(unsigned int flags)
{
    if (flags & 0x800u) return FM_INPUT_KEY_RELEASE;
    if (flags & 0x400u) return FM_INPUT_KEY_REPEAT;
    return FM_INPUT_KEY_PRESS;
}

/* post.c's ui_next_event hook, for an event stock received, in REC, PLAY and the set-up
 * modes only: the input observer, then the filters. The answer is
 * FM_Input_keyFilterDispatch's: 1 taken, FM_INPUT_KEY_TO_STOCK(code) for stock to receive
 * the event as the key `code`, 0 unchanged. */
int xpp_menu_input(unsigned int code, unsigned int argument, unsigned int flags)
{
    void (*observer)(unsigned int, unsigned int, unsigned int) = x70_menu_input_observer;
    unsigned int phase = phase_of(flags);
    if (observer) observer(code, argument, phase);
    return FM_Input_keyFilterDispatch(code, argument, phase);
}
