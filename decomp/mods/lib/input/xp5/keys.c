/* Stock's UI key messages for the key filter chain: decoding, the chain's
 * dispatch, and the rule that stock sees whole key lifetimes only. */
#include "keys.h"
#include "../include/fm_input_keys.h"
#include "../include/fm_input.h"
#include "../include/target/fm_input_provider.h"
#include "input_xp5_target.generated.h"

static struct FM_InputXp5Held held_presses;
static struct FM_InputKeyDelivery stats;

int FM_InputXp5_decode(uint32_t message, unsigned int *code, unsigned int *phase)
{
    uint32_t key = message & ~FM_INPUT_XP5_MESSAGE_PHASE;
    if (key > FM_INPUT_XP5_KEY_CODE_MAX)
        return 0;
    *code = key;
    /* A release that also carries the repeat bit is a release. */
    *phase = message & FM_INPUT_XP5_MESSAGE_RELEASE ? FM_INPUT_KEY_RELEASE
        : message & FM_INPUT_XP5_MESSAGE_REPEAT ? FM_INPUT_KEY_REPEAT : FM_INPUT_KEY_PRESS;
    return 1;
}

static int held_index(const struct FM_InputXp5Held *held, unsigned int code)
{
    int index;
    for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT; ++index)
        if (held->used[index] && held->code[index] == code)
            return index;
    return -1;
}

int FM_InputXp5_held(const struct FM_InputXp5Held *held, unsigned int code)
{
    return held_index(held, code) >= 0;
}

static void hold(struct FM_InputXp5Held *held, unsigned int code)
{
    int index;
    for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT && held->used[index]; ++index) {}
    if (index == FM_INPUT_XP5_HELD_LIMIT) {
        /* Full: one press is forgotten, and its release will pass. */
        index = held->next;
        held->next = (uint8_t)((held->next + 1) % FM_INPUT_XP5_HELD_LIMIT);
        ++held->evicted;
    }
    held->code[index] = (uint16_t)code;
    held->used[index] = 1;
}

int FM_InputXp5_route(struct FM_InputXp5Held *held, unsigned int code, unsigned int phase,
                      int taken)
{
    int index = held_index(held, code);
    if (phase == FM_INPUT_KEY_PRESS) {
        /* A new press ends whatever was recorded for the key: a release
         * that never came must not decide for this one. */
        if (index >= 0)
            held->used[index] = 0;
        if (taken)
            hold(held, code);
        return taken != 0;
    }
    if (index < 0)
        return 0;
    if (phase == FM_INPUT_KEY_RELEASE)
        held->used[index] = 0;
    return 1;
}

/* A row of stock's key table: UI_KEY_TABLE_ROWS of them at UI_KEY_TABLE. */
struct key_row {
    uint32_t physical_key, code, flag;
};

static int table_row(unsigned int code)
{
    const struct key_row *rows = (const struct key_row *)(uintptr_t)INPUT_XP5_UI_KEY_TABLE;
    unsigned int row;
    for (row = 0; row < INPUT_XP5_UI_KEY_TABLE_ROWS; ++row)
        if (rows[row].code == code)
            return 1;
    return 0;
}

enum FM_InputCodeKind FM_Input_providerCodeKind(unsigned int code)
{
    unsigned int index;
    /* Above the key codes the UI loop splits no phase off: one-shot
     * messages, even where stock's table names one (the flash's charge). */
    if (code > FM_INPUT_XP5_KEY_CODE_MAX || !table_row(code))
        return FM_INPUT_CODE_OTHER;
    if (code >= FM_INPUT_XP5_POSITION_CODE_MIN)
        return FM_INPUT_CODE_STATE;
    for (index = 0; index < INPUT_XP5_UI_KEY_STATES_COUNT; ++index)
        if (INPUT_XP5_UI_KEY_STATES[index] == code)
            return FM_INPUT_CODE_STATE;
    return FM_INPUT_CODE_KEY;
}

int FM_InputXp5_isKey(unsigned int code)
{
    return FM_Input_providerCodeKind(code) != FM_INPUT_CODE_OTHER;
}

int FM_InputXp5_isState(unsigned int code)
{
    return FM_Input_providerCodeKind(code) == FM_INPUT_CODE_STATE;
}

unsigned int FM_InputXp5_heldPresses(void)
{
    unsigned int index, count = 0;
    for (index = 0; index < FM_INPUT_XP5_HELD_LIMIT; ++index)
        count += held_presses.used[index] != 0;
    return count;
}

int FM_InputXp5_deliver(uint32_t message, uint32_t argument)
{
    unsigned int code, phase;
    enum FM_InputCodeKind kind;
    int taken, kept;
    ++stats.messages;
    if (!FM_InputXp5_decode(message, &code, &phase)) {
        /* No key message: a notification the filters may follow and
         * cannot keep. */
        (void)FM_Input_keyFilterDispatch(message, argument, FM_INPUT_KEY_PRESS);
        return 0;
    }
    ++stats.keys;
    kind = FM_Input_providerCodeKind(code);
    taken = FM_Input_keyFilterDispatch(code, argument, phase);
    if (kind == FM_INPUT_CODE_STATE) {
        /* A state of the body: stock keeps its own record of it and acts on
         * the change, so it goes on whatever the filters answered. */
        ++stats.passed;
        return 0;
    }
    /* No key of the body: nothing to pair, the filters' answer stands. */
    kept = kind == FM_INPUT_CODE_KEY ? FM_InputXp5_route(&held_presses, code, phase, taken)
                                     : taken != 0;
    stats.forgotten = held_presses.evicted;
    if (kept && kind == FM_INPUT_CODE_KEY)
        FM_InputXp5_keptActivity();
    if (kept) {
        ++stats.kept;
        if (!taken)
            ++stats.kept_with_press;
    } else {
        ++stats.passed;
        if (taken)
            ++stats.passed_with_press;
    }
    return kept;
}

struct FM_InputXp5State FM_InputXp5_state;

enum FM_InputXp5Receive FM_InputXp5_afterFilters(int kept, int waiting_before, int waiting_after)
{
    if (!kept)
        return FM_INPUT_XP5_PASS;
    if (waiting_before || !waiting_after)
        return FM_INPUT_XP5_KEEP;
    ++FM_InputXp5_state.yields;
    return FM_INPUT_XP5_KEEP_AND_YIELD;
}

const struct FM_InputKeyDelivery *FM_Input_keyDelivery(void)
{
    return &stats;
}

static const uint16_t codes[FM_InputKey_COUNT] = {
    [FM_InputKey_MENU_OK] = INPUT_XP5_UI_KEY_MENU_OK,
    [FM_InputKey_DISP_BACK] = INPUT_XP5_UI_KEY_DISP_BACK,
    [FM_InputKey_PLAY] = INPUT_XP5_UI_KEY_PLAY,
    [FM_InputKey_Q] = INPUT_XP5_UI_KEY_Q,
    [FM_InputKey_SHUTTER_HALF] = INPUT_XP5_UI_KEY_SHUTTER_HALF,
    [FM_InputKey_UP] = INPUT_XP5_UI_KEY_STICK_UP,
    [FM_InputKey_RIGHT] = INPUT_XP5_UI_KEY_STICK_RIGHT,
    [FM_InputKey_DOWN] = INPUT_XP5_UI_KEY_STICK_DOWN,
    [FM_InputKey_LEFT] = INPUT_XP5_UI_KEY_STICK_LEFT,
    [FM_InputKey_STICK_PUSH] = INPUT_XP5_UI_KEY_STICK_PUSH,
    [FM_InputKey_REAR_DIAL_LEFT] = INPUT_XP5_UI_KEY_REAR_DIAL_LEFT,
    [FM_InputKey_REAR_DIAL_RIGHT] = INPUT_XP5_UI_KEY_REAR_DIAL_RIGHT,
    [FM_InputKey_REAR_DIAL_PUSH] = INPUT_XP5_UI_KEY_REAR_DIAL_PUSH,
    [FM_InputKey_FRONT_DIAL_LEFT] = INPUT_XP5_UI_KEY_FRONT_DIAL_LEFT,
    [FM_InputKey_FRONT_DIAL_RIGHT] = INPUT_XP5_UI_KEY_FRONT_DIAL_RIGHT,
    [FM_InputKey_FRONT_DIAL_PUSH] = INPUT_XP5_UI_KEY_FRONT_DIAL_PUSH,
};

unsigned int FM_Input_buttonCode(enum FM_InputButton button)
{
    static const uint16_t buttons[FM_InputButton_COUNT] = {
        [FM_InputButton_AE_LOCK] = INPUT_XP5_UI_KEY_AE_LOCK,
        [FM_InputButton_MOVIE_REC] = INPUT_XP5_UI_KEY_MOVIE_REC,
    };
    return (unsigned int)button < FM_InputButton_COUNT ? buttons[button] : 0;
}

enum FM_InputKey FM_Input_keyRole(unsigned int code)
{
    int key;
    for (key = FM_InputKey_NONE + 1; code && key < FM_InputKey_COUNT; ++key)
        if (codes[key] == code)
            return (enum FM_InputKey)key;
    return FM_InputKey_NONE;
}

unsigned int FM_Input_keyCode(enum FM_InputKey key)
{
    return key > FM_InputKey_NONE && key < FM_InputKey_COUNT ? codes[key] : 0;
}
