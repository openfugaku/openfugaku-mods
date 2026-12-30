/* A whole key a mod posts for stock (FM_Input_keyToStock) on the host:
 * stock's sender gets the key's press and then its release, as the key's own
 * UI messages, and a refusal of either is answered. */
#include <stdint.h>
#include <stdio.h>
#include "fm_input_keys.h"
#include "keys.h"
#include "target/fm_input_provider.h"

enum { OK = 0x01, BACK = 0x09, RELEASE = 0x800 };

const uint32_t check_key_table[] = {95, OK, 0, 96, BACK, 0};
const unsigned int check_key_table_rows = sizeof check_key_table / sizeof check_key_table[0] / 3;

unsigned int FM_Input_providerEnter(void) { return 0; }
void FM_Input_providerLeave(unsigned int token) { (void)token; }

/* Stock's sender: records each message; refuses the one numbered `refuse`. */
static uint32_t sent_code[8], sent_argument[8];
static unsigned int sent, refuse = ~0u;

int check_ui_event_send(uint32_t code, uint32_t argument)
{
    const unsigned int index = sent++;
    if (index == refuse) return 1;
    if (index < 8) {
        sent_code[index] = code;
        sent_argument[index] = argument;
    }
    return 0;
}

static int expect(const char *name, int condition)
{
    if (!condition) printf("FAIL %s\n", name);
    return condition;
}

int main(void)
{
    int ok = 1;
    ok &= expect("a key posts", FM_Input_keyToStock(FM_InputKey_MENU_OK) == 0);
    ok &= expect("press then release, argument 0", sent == 2 && sent_code[0] == OK &&
                 sent_code[1] == (OK | RELEASE) && !sent_argument[0] && !sent_argument[1]);
    ok &= expect("counted whole", FM_InputXp5_state.posted_keys == 1 && FM_InputXp5_state.half_keys == 0);
    ok &= expect("a key the body lacks is refused", FM_Input_keyToStock(FM_InputKey_PLAY) == -22 && sent == 2);
    refuse = 2;
    ok &= expect("a refused press sends nothing more", FM_Input_keyToStock(FM_InputKey_DISP_BACK) == -5 &&
                 sent == 3);
    refuse = 4;
    ok &= expect("a refused release is counted", FM_Input_keyToStock(FM_InputKey_DISP_BACK) == -5 &&
                 sent == 5 && sent_code[3] == BACK && FM_InputXp5_state.half_keys == 1 &&
                 FM_InputXp5_state.posted_keys == 1);
    refuse = ~0u;
    ok &= expect("a key posts by its code", FM_Input_codeToStock(BACK) == 0 && sent == 7 &&
                 sent_code[5] == BACK && sent_code[6] == (BACK | RELEASE));
    ok &= expect("a code that is no key of the body is refused", FM_Input_codeToStock(0x2e) == -22 &&
                 FM_Input_codeToStock(0) == -22 && sent == 7);
    printf("%s: %u messages\n", ok ? "ok" : "failed", sent);
    return ok ? 0 : 1;
}
