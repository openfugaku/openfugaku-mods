/* Stock's HDMI policy and the retained experimental switch-path hooks.
 * Following the panel refuses the stock AV switch in every mode; follow.c
 * brings up HDMI beside the LCD. The legacy format/preview hooks require AV
 * output and therefore do not act during follow. Off forwards stock. */
#include "api.h"
#include "x70mod.h"
#include "drivers/display/output_configuration_state.h"
#include "fm_native_state.h"
#include "hdmi_rec_abi.generated.h"
#include "hdmi_rec.h"

/* ---------------------------------------------------------- stock globals
 * Views of the stock objects the hooks read, at the offsets the stock code
 * uses. */

/* operation_preview_state: the MOVDC (through/preview producer) state block,
 * the base register of the start handlers (`ldr r3,[r3,#0x128]`). */
struct hdmi_rec_movdc_state {
    unsigned int words_000[7];
    unsigned int state;                 /* +0x1c: 1 stopped, 3 starting, 4 running */
    unsigned int words_020[28];         /* +0x20 .. +0x8c; +0x90 is invariant */
    unsigned int display_reconfigured;  /* +0x90: start payload +0xd0; defers the frame job */
    unsigned int words_094[(FUJIMOD_HDMI_REC_MOVDC_TV_TYPE_OFFSET - 0x94) / 4];
    unsigned int tv_type;               /* +0x124, X100T +0x11c: start payload copy */
    unsigned int panel;                 /* +0x128, X100T +0x120: start payload copy */
};
extern struct hdmi_rec_movdc_state operation_preview_state;

#define FIELD_CHECK(type, field, expected) \
    _Static_assert(__builtin_offsetof(struct type, field) == (expected), #type "." #field)
FIELD_CHECK(hdmi_rec_movdc_state, state, FUJIMOD_HDMI_REC_MOVDC_STATE_OFFSET);
FIELD_CHECK(hdmi_rec_movdc_state, display_reconfigured, FUJIMOD_HDMI_REC_MOVDC_DISPLAY_RECONFIGURED_OFFSET);
FIELD_CHECK(hdmi_rec_movdc_state, tv_type, FUJIMOD_HDMI_REC_MOVDC_TV_TYPE_OFFSET);
FIELD_CHECK(hdmi_rec_movdc_state, panel, FUJIMOD_HDMI_REC_MOVDC_PANEL_OFFSET);
FIELD_CHECK(DisplayConfigurationSelection, bridge_mode, FUJIMOD_HDMI_REC_DISPLAY_BRIDGE_MODE_OFFSET);

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

/* ---------------------------------------------------------- options and logs */

X70_SHARED unsigned int hdmi_rec_enabled;  /* FM_Screen_followPanel */
X70_SHARED unsigned int hdmi_rec_options = HDMI_REC_DEFAULT_OPTIONS;

X70_SHARED struct hdmi_rec_policy_log hdmi_rec_policy_log;
X70_SHARED struct hdmi_rec_format_log hdmi_rec_format_log;
X70_SHARED struct hdmi_rec_movdc_log hdmi_rec_movdc_log;
X70_SHARED struct hdmi_rec_immediate_log hdmi_rec_immediate_log;
X70_SHARED struct hdmi_rec_cold_log hdmi_rec_cold_log;
X70_SHARED struct hdmi_rec_movdc_alt_log hdmi_rec_movdc4003_log;
X70_SHARED struct hdmi_rec_movdc_alt_log hdmi_rec_movdc4004_log;

static unsigned int cpu_identity(void)
{
    unsigned int value;
    __asm__ volatile("mrc p14, 0, %0, c2, c0, 0" : "=r"(value));
    return value;
}

static int active(void)
{
    return READ(hdmi_rec_enabled) == 1;
}

static int option(unsigned int bit)
{
    return (READ(hdmi_rec_options) & bit) != 0;
}

/* ---------------------------------------------------------- policy */

/* Following keeps the stock AV switch off in every UI mode. Disabled is
 * stock: UI 4/6 only, unless the inhibit word is 1. */
int ui_hdmi_allowed_in_current_mode(void)
{
    struct hdmi_rec_policy_log *log = &hdmi_rec_policy_log;
    unsigned int ui = (unsigned int)FM_NativeState_mode();
    unsigned int inhibit = *(volatile unsigned int *)(FUJIMOD_HDMI_REC_FRAME_POLICY_ADDRESS +
        FUJIMOD_HDMI_REC_FRAME_POLICY_INHIBIT_OFFSET);
    int result = 0;

    if (inhibit != 1 && !active()) {
        if (ui == 4 || ui == 6)
            result = 1;
    }
    log->calls++;
    log->granted += result;
    log->last_ui_mode = ui;
    log->last_inhibit = inhibit;
    log->last_result = result;
    log->last_key = *(volatile unsigned int *)(FUJIMOD_HDMI_REC_FRAME_POLICY_ADDRESS +
        FUJIMOD_HDMI_REC_POLICY_KEY_OFFSET);
    log->last_key_state = *(volatile unsigned short *)(FUJIMOD_HDMI_REC_FRAME_POLICY_ADDRESS +
        FUJIMOD_HDMI_REC_POLICY_KEY_STATE_OFFSET);
    log->last_cpu = cpu_identity();
    return result;
}
FM_OVERRIDE(ui_hdmi_allowed_in_current_mode);

/* ---------------------------------------------------------- REC display builder */

/* index = UI format - 0xd3 (outside 0..7: the stock default keeps the current
 * driver format); output = the configuration being built (+0xc AV output).
 * Returns the driver format to store, or -1 for the stock default. */
int hdmi_rec_record_format(unsigned int index, const unsigned int *output, unsigned int rec_mode)
{
    struct hdmi_rec_format_log *log = &hdmi_rec_format_log;
    unsigned int av = output[3];

    log->entries++;
    log->last_index = index;
    log->last_rec_mode = rec_mode;
    log->last_av_output = av;
    log->last_movdc_state = READ(operation_preview_state.state);
    if ((index != 8 && index != 9) || av != 1 || !active())
        return -1;
    log->mapped++;
    return option(HDMI_REC_OPT_FORMAT8) ? 8 : (int)index;   /* 0xdb -> 8, 0xdc -> 9 */
}

/* ---------------------------------------------------------- MOVDC starts */

/* 0x4002 start, panel = start payload panel (r3). Returns 1 when the start
 * must proceed although the panel is 0 (the thunk then sets NE). */
int hdmi_rec_movdc_start(unsigned int panel)
{
    struct hdmi_rec_movdc_log *log = &hdmi_rec_movdc_log;
    unsigned int av = READ(display_configuration_selection.bridge_mode);

    log->calls++;
    log->last_panel = panel;
    log->last_tv_type = READ(operation_preview_state.tv_type);
    log->movdc_state_before = READ(operation_preview_state.state);
    log->last_av_output = av;
    if (panel != 0 || av == 0 || !active())
        return 0;
    log->accepted++;
    hdmi_rec_immediate_log.last_flag = READ(operation_preview_state.display_reconfigured);
    if (option(HDMI_REC_OPT_IMMEDIATE)) {
        WRITE(operation_preview_state.display_reconfigured, 0);
        hdmi_rec_immediate_log.cleared++;
    }
    return 1;
}

static int movdc_start_alt(struct hdmi_rec_movdc_alt_log *log, unsigned int panel)
{
    log->calls++;
    log->last_panel = panel;
    log->movdc_state_before = READ(operation_preview_state.state);
    if (panel != 0 || READ(display_configuration_selection.bridge_mode) == 0 || !active()
            || !option(HDMI_REC_OPT_MOVDCALL))
        return 0;
    log->accepted++;
    return 1;
}

int hdmi_rec_movdc_start_4003(unsigned int panel)
{
    return movdc_start_alt(&hdmi_rec_movdc4003_log, panel);
}

int hdmi_rec_movdc_start_4004(unsigned int panel)
{
    return movdc_start_alt(&hdmi_rec_movdc4004_log, panel);
}

/* ---------------------------------------------------------- SACLAC cold restart */

/* request = the through-start request copy (r4); word +0xc is its warm/cold
 * value (HDMI insertion: 2, warm). The thunk reloads it afterwards. */
void hdmi_rec_cold_start(unsigned int *request)
{
    struct hdmi_rec_cold_log *log = &hdmi_rec_cold_log;
    unsigned int value = READ(request[3]);
    unsigned int av = READ(display_configuration_selection.bridge_mode);

    log->calls++;
    log->last_value = value;
    log->last_av_output = av;
    if (value == 0 || av == 0 || !active() || !option(HDMI_REC_OPT_COLD))
        return;
    WRITE(request[3], 0);
    log->made_cold++;
}
