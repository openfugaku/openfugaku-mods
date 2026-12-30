/* The input provider parts of an X-Processor Pro or X-Processor 4 body.
 * The filter storage and the empty control list: ../xp5/keys-only. */
#include "../include/target/fm_input_provider.h"
#include "fm_critical_sections.h"
#include "input_xpp_target.generated.h"

static FM_CriticalLock tables;

unsigned int FM_Input_providerEnter(void) { return FM_Critical_lock(&tables); }
void FM_Input_providerLeave(unsigned int token) { FM_Critical_unlock(&tables, token); }

/* Stock numbers some buttons above the notification line, among codes that
 * report the body's states and its one-shot messages: UI_HIGH_KEYS lists the
 * body's buttons there. */
enum FM_InputCodeKind FM_Input_providerCodeKind(unsigned int code)
{
    unsigned int index;
    if (code < FM_INPUT_KEY_NOTIFICATION_MIN) return FM_INPUT_CODE_KEY;
    for (index = 0; index < INPUT_XPP_UI_HIGH_KEYS_COUNT; ++index)
        if (INPUT_XPP_UI_HIGH_KEYS[index] == code) return FM_INPUT_CODE_KEY;
    return FM_INPUT_CODE_OTHER;
}
