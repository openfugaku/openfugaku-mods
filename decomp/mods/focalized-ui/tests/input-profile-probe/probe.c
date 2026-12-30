/* Compile the production profile into this menu-only emulator fixture. */
#include "../../input_profile_x70_110.c"
#include "x70_menu.h"
#include "focal_ui.h"

/* The menu app is not in this fixture: it is never open and pins no key. */
int Focalized_sessionAppOpen(void) { return 0; }
#ifdef FM_MENU_my_menu
int Focalized_myMenuPinKey(unsigned int key) { (void)key; return 0; }
#endif

enum { INPUT_PROFILE_PROBE_EVENTS = 16 };

X70_SHARED unsigned int Focalized_inputProfileProbeEventCount;
X70_SHARED unsigned int Focalized_inputProfileProbeEvents
    [INPUT_PROFILE_PROBE_EVENTS][3];
X70_SHARED struct Focal_Event Focalized_inputProfileProbeOutput;

static void (*previous_input_observer)(unsigned int, unsigned int,
                                       unsigned int);

static void input_profile_probe_observe(unsigned int key,
                                        unsigned int identity,
                                        unsigned int phase)
{
    unsigned int count = READ(Focalized_inputProfileProbeEventCount);

    if (count < INPUT_PROFILE_PROBE_EVENTS) {
        WRITE(Focalized_inputProfileProbeEvents[count][0], key);
        WRITE(Focalized_inputProfileProbeEvents[count][1], identity);
        WRITE(Focalized_inputProfileProbeEvents[count][2], phase);
        WRITE(Focalized_inputProfileProbeEventCount, count + 1);
    }
    if (READ(previous_input_observer))
        READ(previous_input_observer)(key, identity, phase);
}

__attribute__((section(".text.x70mod_runtime")))
int Focalized_inputProfileProbeStart(void)
{
    previous_input_observer = READ(x70_menu_input_observer);
    WRITE(Focalized_inputProfileProbeEventCount, 0);
    WRITE(x70_menu_input_observer, input_profile_probe_observe);
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
int Focalized_inputProfileProbeReset(void)
{
    WRITE(Focalized_inputProfileProbeEventCount, 0);
    return 0;
}

__attribute__((section(".text.x70mod_runtime")))
int Focalized_inputProfileProbeMap(unsigned int key, unsigned int phase)
{
    return Focalized_inputEvent(key, phase, &Focalized_inputProfileProbeOutput);
}

__attribute__((section(".text.x70mod_runtime")))
int Focalized_inputProfileProbeEnters(unsigned int key, unsigned int phase,
                                    enum Focalized_InputFocus focus)
{
    return Focalized_inputEntersMenu(key, phase, focus);
}
