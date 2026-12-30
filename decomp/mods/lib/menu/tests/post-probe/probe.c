#include "api.h"
#include "x70_menu.h"
#include "fm_input.h"

X70_SHARED unsigned int probe_calls;
X70_SHARED unsigned int probe_key_calls;
static void callback(void) { probe_calls++; }
static int observe_key(unsigned int code,unsigned int operation,unsigned int phase)
{
    (void)code;(void)operation;(void)phase;
    probe_key_calls++;
    return 0;
}
__attribute__((section(".text.x70mod_runtime")))
int probe_track_keys(void) { return FM_Input_keyFilterRegister(observe_key); }

__attribute__((section(".text.x70mod_runtime")))
int probe_post(void) { return x70_menu_post_continuation(callback); }

__attribute__((section(".text.x70mod_runtime")))
int probe_post_once(void) { return x70_menu_post(callback); }
