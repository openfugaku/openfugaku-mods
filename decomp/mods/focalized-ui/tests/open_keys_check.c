/* Every key an open app does not take, pressed, repeated or released, is
 * the app's, dropped and counted, unless it is one of the few keys stock
 * keeps (open_keys.c): nothing else reaches stock's menu beneath the app.
 * Key codes are X70 1.10's. */
#include "target_facts.generated.h"
#include "input_profile.h"
#include "target/fm_input_provider.h"
#include "utest.h"

/* The body's real answer (lib/input/exr2/code_kind.c), not a stand-in. */
enum FM_InputCodeKind FM_Input_codeKind(unsigned int code) { return FM_Input_providerCodeKind(code); }

static unsigned int logged, last_logged;
void FM_Log_text(const char *text, unsigned int value)
{
    (void)text;
    ++logged;
    last_logged = value;
}

static const unsigned int phases[] = {
    FM_INPUT_KEY_PRESS, FM_INPUT_KEY_REPEAT, FM_INPUT_KEY_RELEASE,
};

/* The documented list, written out again so a change to it is deliberate. */
static int stock_keeps(unsigned int key)
{
    return FM_Input_codeKind(key) != FM_INPUT_CODE_KEY ||
        key == FOCALIZED_INPUT_KEY_POWER || key == FOCALIZED_INPUT_KEY_S1 ||
        key == FOCALIZED_INPUT_KEY_S2 || key == FOCALIZED_INPUT_KEY_R1_S1 ||
        key == FOCALIZED_INPUT_KEY_R1_S2 || key == FOCALIZED_INPUT_KEY_R2_S1 ||
        key == FOCALIZED_INPUT_KEY_R2_S2 || key == FOCALIZED_INPUT_KEY_PLAY ||
        key == FOCALIZED_INPUT_KEY_Q || key == FOCALIZED_INPUT_KEY_EYE_SENSOR ||
        key == FOCALIZED_INPUT_KEY_VIEW;
}

UTEST(open_keys, every_untaken_key_is_dropped_or_stocks_own)
{
    unsigned int key, p, stock = 0, dropped = 0, states = 0;
    for (key = 0; key < FM_INPUT_KEY_NOTIFICATION_MIN; ++key)
        states += FM_Input_codeKind(key) == FM_INPUT_CODE_STATE;
    EXPECT_GT(states, 0u);
    for (key = 0; key < 0x1000u; ++key) {
        for (p = 0; p < sizeof phases / sizeof phases[0]; ++p) {
            const unsigned int before = Focalized_inputKeysDropped, logs = logged;
            const int result = Focalized_inputOpenAppKey(key, phases[p], 0);
            if (stock_keeps(key)) {
                EXPECT_EQ(0, result);
                EXPECT_EQ(before, Focalized_inputKeysDropped);
                EXPECT_EQ(logs, logged);
                ++stock;
            } else {
                EXPECT_EQ(1, result);
                EXPECT_EQ(before + 1u, Focalized_inputKeysDropped);
                EXPECT_EQ(logs + 1u, logged);
                EXPECT_EQ(phases[p] << 16 | key, last_logged);
                ++dropped;
            }
        }
    }
    /* The eleven keys stock keeps, and the body's states, sit below its
     * notifications. */
    EXPECT_EQ((0x1000u - FM_INPUT_KEY_NOTIFICATION_MIN + 11u + states) * 3u, stock);
    EXPECT_EQ(dropped, Focalized_inputKeysDropped);
}

UTEST(open_keys, taken_keys_are_never_counted)
{
    unsigned int key, p;
    const unsigned int before = Focalized_inputKeysDropped;
    for (key = 0; key < 0x1000u; ++key)
        for (p = 0; p < sizeof phases / sizeof phases[0]; ++p)
            EXPECT_EQ(1, Focalized_inputOpenAppKey(key, phases[p], 1));
    EXPECT_EQ(before, Focalized_inputKeysDropped);
}

/* A full press reaches stock with its half-press, also under an open app: it
 * comes in the same key scan, before the app has closed. Without it the
 * photo is lost. */
UTEST(open_keys, both_shutter_stages_reach_stock)
{
    static const unsigned int shutters[][2] = {
        {FOCALIZED_INPUT_KEY_S1, FOCALIZED_INPUT_KEY_S2},
        {FOCALIZED_INPUT_KEY_R1_S1, FOCALIZED_INPUT_KEY_R1_S2},
        {FOCALIZED_INPUT_KEY_R2_S1, FOCALIZED_INPUT_KEY_R2_S2},
    };
    unsigned int i;
    for (i = 0; i < sizeof shutters / sizeof shutters[0]; ++i) {
        EXPECT_FALSE(Focalized_inputKeptFromStockScreen(shutters[i][0]));
        EXPECT_FALSE(Focalized_inputKeptFromStockScreen(shutters[i][1]));
        EXPECT_EQ(shutters[i][0], Focalized_inputHalfPress(shutters[i][1]));
        EXPECT_EQ(FM_INPUT_KEY_NOTIFICATION_MIN, Focalized_inputHalfPress(shutters[i][0]));
    }
}

/* Stock records these by the change alone: one kept from it under an open
 * app leaves its focus mode or its SD card wrong after the app closes. */
UTEST(open_keys, the_bodys_states_reach_stock)
{
    /* X70 1.10: SD card, USB, focus switch S, C and M, rotation. */
    static const unsigned int states[] = {0x10, 0xf, 0x1e, 0x1f, 0x20, 0x200, 0x201, 0x202, 0x203};
    unsigned int i;
    for (i = 0; i < sizeof states / sizeof states[0]; ++i) {
        EXPECT_EQ(FM_INPUT_CODE_STATE, FM_Input_codeKind(states[i]));
        EXPECT_FALSE(Focalized_inputKeptFromStockScreen(states[i]));
    }
}

/* The d-pad, OK, BACK, the dial and the Fn buttons are the app's. */
UTEST(open_keys, menu_keys_are_kept_from_stock)
{
    static const unsigned int menu_keys[] = {
        FOCALIZED_INPUT_KEY_OK, FOCALIZED_INPUT_KEY_UP, FOCALIZED_INPUT_KEY_DOWN,
        FOCALIZED_INPUT_KEY_LEFT, FOCALIZED_INPUT_KEY_RIGHT,
        FOCALIZED_INPUT_KEY_DISP_BACK, FOCALIZED_INPUT_KEY_CMDL_LEFT,
        FOCALIZED_INPUT_KEY_CMDL_RIGHT, FOCALIZED_INPUT_KEY_FUNCTION,
        FOCALIZED_INPUT_KEY_FUNCTION2, FOCALIZED_INPUT_KEY_DELETE,
        FOCALIZED_INPUT_KEY_DRIVE, FOCALIZED_INPUT_KEY_AF_AE_LOCK,
    };
    unsigned int i;
    for (i = 0; i < sizeof menu_keys / sizeof menu_keys[0]; ++i)
        EXPECT_TRUE(Focalized_inputKeptFromStockScreen(menu_keys[i]));
}

UTEST_MAIN();
