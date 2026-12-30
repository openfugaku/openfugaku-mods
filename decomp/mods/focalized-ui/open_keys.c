/* Who gets a key while an app is open: the app, or stock for the few keys
 * listed here. A key left to stock under the open menu moved stock's own
 * menu beneath it, so every other key the app does not use is
 * dropped and counted. */
#include "target_facts.generated.h"
#include "input_profile.h"
#include "fm_input.h"
#include "fm_log.h"

unsigned int Focalized_inputKeysDropped;

/* The keys stock keeps while an app is open: the power switch, the
 * shutter's two stages (the body's and both remotes'), PLAYBACK and Q, whose
 * presses leave the app for stock; and the eye sensor and VIEW MODE, which
 * pick the panel. A full press arrives right after its half-press, before
 * the app has closed. The codes that are no key (FM_Input_codeKind) are
 * stock's too: its notifications, and the states of the body it keeps its
 * own record of (the focus switch, the SD card, the lens). */
static const unsigned short stock_keys[] = {
    FOCALIZED_INPUT_KEY_POWER,
    FOCALIZED_INPUT_KEY_S1,
    FOCALIZED_INPUT_KEY_S2,
    FOCALIZED_INPUT_KEY_R1_S1,
    FOCALIZED_INPUT_KEY_R1_S2,
    FOCALIZED_INPUT_KEY_R2_S1,
    FOCALIZED_INPUT_KEY_R2_S2,
    FOCALIZED_INPUT_KEY_PLAY,
    FOCALIZED_INPUT_KEY_Q,
    FOCALIZED_INPUT_KEY_EYE_SENSOR,
    FOCALIZED_INPUT_KEY_VIEW,
};

unsigned int Focalized_inputHalfPress(unsigned int key)
{
    switch (key) {
    case FOCALIZED_INPUT_KEY_S2: return FOCALIZED_INPUT_KEY_S1;
    case FOCALIZED_INPUT_KEY_R1_S2: return FOCALIZED_INPUT_KEY_R1_S1;
    case FOCALIZED_INPUT_KEY_R2_S2: return FOCALIZED_INPUT_KEY_R2_S1;
    default: return FM_INPUT_KEY_NOTIFICATION_MIN;
    }
}

int Focalized_inputKeptFromStockScreen(unsigned int key)
{
    unsigned int i;
    if (FM_Input_codeKind(key) != FM_INPUT_CODE_KEY) return 0;
    for (i = 0; i < sizeof stock_keys / sizeof stock_keys[0]; ++i)
        if (stock_keys[i] == key) return 0;
    return 1;
}

void Focalized_inputDropKey(unsigned int key)
{
    ++Focalized_inputKeysDropped;
    FM_LOG_TEXT("FUI key dropped", key);
}

int Focalized_inputOpenAppKey(unsigned int key, unsigned int phase, int taken)
{
    if (taken) return 1;
    if (!Focalized_inputKeptFromStockScreen(key)) return 0;
    Focalized_inputDropKey(phase << 16 | key);
    return 1;
}
