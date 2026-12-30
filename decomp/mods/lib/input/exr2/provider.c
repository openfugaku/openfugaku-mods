#include "x70mod.h"
#include "api.h"
#include "../include/target/fm_input_provider.h"
#include "input_positions_target.h"

int FM_InputExr2Touch_take(unsigned int control);
void FM_InputExr2Touch_give(unsigned int control);
int FM_InputExr2Touch_decide(unsigned int identity, int claimed);
int FM_InputExr2Touch_present(void);
int FM_InputExr2Touch_stockEnabled(void);

static X70_SHARED volatile unsigned int busy;
static X70_SHARED unsigned char taken[FM_INPUT_TARGET_CONTROL_COUNT];
static FM_InputKeyPacketFn key_packet;

extern void ui_record_dispatch_loop_candidate(void);

/* The key filter chain's storage: filters and their feature keys, each live
 * press's reached-filter mask, and the result observers. lib/input orders
 * and dispatches them; lib/menu's packet processing calls the dispatch. */
X70_SHARED static struct FM_InputKeyFilterEntry key_filter_entries[FM_INPUT_KEY_FILTER_LIMIT];
X70_SHARED static unsigned int key_filter_count;
X70_SHARED static struct FM_InputKeyEvent key_filter_events[FM_INPUT_KEY_EVENT_LIMIT];
X70_SHARED static FM_InputKeyFilterResultFn key_filter_results[FM_INPUT_KEY_FILTER_LIMIT];
X70_SHARED static unsigned int key_filter_result_count;
static const struct FM_InputKeyFilterStore key_filter_store = {
    key_filter_entries, &key_filter_count, key_filter_events,
    key_filter_results, &key_filter_result_count,
};

const struct FM_InputKeyFilterStore *FM_Input_providerKeyFilters(void)
{
    return &key_filter_store;
}

static int input_key_read(void *packet)
{
    if (key_packet) return key_packet(packet);
    return ui_caller_00f87a9c_helper_4(packet);
}

int FM_Input_providerKeyPacket(FM_InputKeyPacketFn fn)
{
    key_packet = fn;
    return fn ? 0 : -1;
}

/* Both UI packet reads of the dispatch loop: the first and second direct
 * calls to the packet reader. The provider owns the sites; the UI consumer
 * receives each packet through FM_Input_providerKeyPacket. */
FM_HOOK_CALL(ui_record_dispatch_loop_candidate, ui_caller_00f87a9c_helper_4, 1, input_key_read);
FM_HOOK_CALL(ui_record_dispatch_loop_candidate, ui_caller_00f87a9c_helper_4, 2, input_key_read);

unsigned int FM_Input_providerEnter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return cpsr;
}

void FM_Input_providerLeave(unsigned int cpsr)
{
    __sync_lock_release(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

struct FM_InputCapabilities FM_Input_providerCapabilities(void)
{
    return (struct FM_InputCapabilities){fm_input_capabilities.touch, fm_input_capabilities.control_ring,
        fm_input_capabilities.eye_sensor, fm_input_capabilities.levers, fm_input_capabilities.controls};
}

unsigned int FM_Input_providerControlCount(void)
{
    return FM_INPUT_TARGET_CONTROL_COUNT;
}

int FM_Input_providerControl(unsigned int index, struct FM_InputControl *out)
{
    if (!out || index >= FM_INPUT_TARGET_CONTROL_COUNT) return 0;
    out->id = index;
    switch (fm_input_controls[index].kind) {
    case FM_INPUT_TARGET_BUTTON: out->kind = FM_INPUT_BUTTON; break;
    case FM_INPUT_TARGET_DIAL: out->kind = FM_INPUT_DIAL; break;
    case FM_INPUT_TARGET_LEVER: out->kind = FM_INPUT_LEVER; break;
    case FM_INPUT_TARGET_RING: out->kind = FM_INPUT_RING; break;
    case FM_INPUT_TARGET_TOUCH: out->kind = FM_INPUT_TOUCH; break;
    default: out->kind = FM_INPUT_EYE_SENSOR; break;
    }
    out->name = fm_input_controls[index].name;
    out->positions = fm_input_controls[index].positions;
    return 1;
}

int FM_Input_providerTake(unsigned int control)
{
    unsigned int token;
    if (control >= FM_INPUT_TARGET_CONTROL_COUNT) return 0;
    token = FM_Input_providerEnter();
    if (taken[control] != 255u) ++taken[control];
    FM_Input_providerLeave(token);
    if (fm_input_controls[control].kind == FM_INPUT_TARGET_TOUCH)
        (void)FM_InputExr2Touch_take(control);
    return 1;
}

void FM_Input_providerGive(unsigned int control)
{
    unsigned int token;
    if (control >= FM_INPUT_TARGET_CONTROL_COUNT) return;
    token = FM_Input_providerEnter();
    if (taken[control]) --taken[control];
    FM_Input_providerLeave(token);
    if (fm_input_controls[control].kind == FM_INPUT_TARGET_TOUCH)
        FM_InputExr2Touch_give(control);
}

void FM_Input_providerSendToStock(const struct FM_InputEvent *event)
{
    (void)event;
}

static const struct FM_InputTargetPosition *position_fact(unsigned int control)
{
    unsigned int index;
    if (control >= FM_INPUT_TARGET_CONTROL_COUNT) return 0;
    index = fm_input_position_index[control];
    return index < fm_input_position_count ? &fm_input_positions[index] : 0;
}

static int stored_flag(unsigned int key)
{
    return (((volatile const unsigned int *)FM_INPUT_MODE_FLAGS_ADDRESS)[
                ui_setting_bitset_word_index(key)] & ui_setting_bitset_bit_mask(key)) != 0;
}

static const struct FM_InputTargetNotch *notch_fact(unsigned int key)
{
    unsigned int low = 0, high = fm_input_notch_count;
    while (low < high) {
        unsigned int middle = low + (high - low) / 2;
        if (fm_input_notches[middle].key < key) low = middle + 1;
        else high = middle;
    }
    return low < fm_input_notch_count && fm_input_notches[low].key == key ? &fm_input_notches[low] : 0;
}

static int nearest_notch(const int *codes, unsigned int count, int code, int first)
{
    int best = first, distance = -1;
    unsigned int notch;
    for (notch = (unsigned int)first; notch < count; ++notch) {
        int gap = codes[notch] - code;
        if (gap < 0) gap = -gap;
        if (distance < 0 || gap < distance) { best = (int)notch; distance = gap; }
    }
    return best;
}

static int shutter_notch(const struct FM_InputTargetPosition *position)
{
    int best = position->first, distance = -1, base, notch;
    if (stored_flag(position->keys[0])) return 0;
    base = *(volatile const int *)FM_INPUT_SHUTTER_CODE_ADDRESS -
        ((ui_setting_get_current_profile_value_forward(FM_INPUT_SHUTTER_STEP_SETTING, 0) & 0xff) - 0x7f);
    for (notch = 1; notch < (int)position->count; ++notch) {
        int gap, value;
        if (position->codes[notch] == -1 || position->codes[notch] == -200) {
            if (stored_flag(position->keys[notch])) return notch;
            continue;
        }
        value = configuration_encode_numeric_setting((unsigned int)position->codes[notch]);
        gap = value - base;
        if (gap < 0) gap = -gap;
        if (distance < 0 || gap < distance) { best = notch; distance = gap; }
    }
    return best;
}

static int virtual_position(unsigned int control)
{
    const struct FM_InputTargetPosition *position = position_fact(control);
    if (!position || !taken[control]) return -1;
    switch (position->source) {
    case FM_INPUT_TARGET_MANUAL:
        return position->first;
    case FM_INPUT_TARGET_SHUTTER:
        return shutter_notch(position);
    case FM_INPUT_TARGET_APERTURE:
        return stored_flag(position->keys[0]) ? 0 : nearest_notch(position->codes, position->count,
            ui_setting_get_current_profile_value_forward(FM_INPUT_APERTURE_SETTING, 0), 1);
    case FM_INPUT_TARGET_FOCUS:
        return *(volatile const int *)FM_INPUT_FOCUS_ADDRESS == 0 ? 2 :
            *(volatile const int *)FM_INPUT_FOCUS_ADDRESS <= 4 ? 0 : 1;
    default:
        return nearest_notch(position->codes, position->count,
            ui_setting_get_current_profile_value_forward(position->setting, 0), 0);
    }
}

/* Stock's mode-flag reader, with a taken position control answering from the
 * position it currently represents instead of its physical notch. */
int ui_setting_mode_flag_is_set(unsigned int key)
{
    const struct FM_InputTargetNotch *notch;
    int position;
    if (key >= 0x600) return 0;
    notch = notch_fact(key);
    if (notch) {
        position = virtual_position(notch->control);
        if (position >= 0) return notch->notch == position;
    }
    return stored_flag(key);
}
FM_OVERRIDE(ui_setting_mode_flag_is_set);

int FM_Input_providerPosition(unsigned int control)
{
    const struct FM_InputTargetPosition *position = position_fact(control);
    unsigned int notch;
    if (!position) return -1;
    for (notch = 0; notch < position->count; ++notch)
        if (stored_flag(position->keys[notch])) return (int)notch;
    return -1;
}

void FM_Input_providerHandPosition(unsigned int control, int position)
{
    const struct FM_InputTargetPosition *fact = position_fact(control);
    unsigned int notch;
    if (!fact || position < 0 || position >= (int)fact->count) return;
    for (notch = 0; notch < fact->count; ++notch)
        ui_setting_mode_flag_clear(fact->keys[notch]);
    ui_setting_mode_flag_set(fact->keys[position]);
}

int FM_Input_providerTouchDecide(unsigned int identity, int claimed)
{
    return FM_InputExr2Touch_decide(identity, claimed);
}

int FM_Input_providerTouchPresent(void) { return FM_InputExr2Touch_present(); }

int FM_Input_providerTouchStockEnabled(void) { return FM_InputExr2Touch_stockEnabled(); }
