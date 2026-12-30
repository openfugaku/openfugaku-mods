/* Each Film Simulation BKT clone has its own development record. Use the
 * RAW CONVERSION gain sources and the stock still/WB BKT gain adjustments,
 * then publish the result while the native RECC resource is held. */
#include "x70mod.h"
#include "fm_hook.h"
#include "bracket.h"

enum {
    AUTO_WB = 0,
    FIRST_CUSTOM_WB = 8,
    KELVIN_WB = 11,
    DAYLIGHT_MODE = 5,
    CURRENT_CONTEXT = 7,
    META_WHITE_BALANCE = 0xa4,
    WB_SHIFT_CENTER = 9,
    WB_DESCRIPTOR_FIRST_WORD = 4,
    WB_GAIN_MASK = 0x7fff,
};

struct GainTriplet {
    unsigned short green, red, blue;
};

struct GainInput {
    signed char red_shift, blue_shift;
    unsigned char calibration, correction;
    struct GainTriplet gains;
    unsigned char kind;
};

struct FrameWhiteBalance {
    const unsigned char *request;
    struct GainTriplet gains;
};

extern void bkt_wb_preset_gains(unsigned int, int, struct GainTriplet *) __attribute__((long_call));
extern void bkt_wb_kelvin_gains(unsigned int, int, struct GainTriplet *) __attribute__((long_call));
extern void bkt_wb_custom_gains(unsigned int, unsigned int, unsigned short *, unsigned short *,
                                unsigned short *, void *, void *) __attribute__((long_call));
extern void bkt_wb_shift_gains(const struct GainInput *, struct GainTriplet *,
                               void *, unsigned int) __attribute__((long_call));
extern void bkt_wb_adjust_gains(unsigned int, const struct GainTriplet *, unsigned int,
                                 struct GainTriplet *, void *, int, void *, unsigned int,
                                 unsigned int) __attribute__((long_call));
extern void bkt_wb_finalize_gains(struct GainTriplet *, unsigned int, struct GainTriplet *,
                                   void *, unsigned int) __attribute__((long_call));
extern unsigned int bkt_wb_calibration_code(unsigned int) __attribute__((long_call));
extern void colour_unit_descriptor_write(const void *, const void *, unsigned int) __attribute__((long_call));
extern const unsigned char bkt_white_balance_descriptors[];
extern const volatile unsigned int colour_unit_shadow[];
extern void *volatile tx_current_threads[];
extern const volatile unsigned int tx_interrupt_states[];

static struct FrameWhiteBalance frame_white_balance[2];
static void *white_balance_owner;

/* c2 of SETPARAM WB indexes RAW CONVERSION's mode switch. Its resulting
 * metadata values also select the stock preset gain producer. */
static const unsigned char native_modes[] = {0, 5, 6, 7, 8, 9, 10, 25, 11, 12, 13, 34};

static int stock_shift(unsigned int mode, struct FM_BracketShift *shift)
{
    if (mode >= sizeof native_modes) return 0;
    unsigned int red = bracket_read(XPP_BKT_WB_RED_FIRST + mode, CURRENT_CONTEXT);
    unsigned int blue = bracket_read(XPP_BKT_WB_BLUE_FIRST + mode, CURRENT_CONTEXT);
    if (red > 2 * WB_SHIFT_CENTER || blue > 2 * WB_SHIFT_CENTER) return 0;
    *shift = (struct FM_BracketShift){
        .mode_plus_one = mode + 1,
        .red = WB_SHIFT_CENTER - (int)red,
        .blue = WB_SHIFT_CENTER - (int)blue,
    };
    return 1;
}

FM_EVENT_DEFINE(FM_BracketShiftAsked)

struct FM_BracketShift FM_Development_bracketShiftNow(unsigned int custom)
{
    struct FM_BracketShift shift = {0};
    if (custom < CURRENT_CONTEXT)
        (void)stock_shift(bracket_read(XPP_SETP_WB, custom), &shift);
    return shift;
}

static int valid_gains(struct GainTriplet gains)
{
    return gains.green && gains.red && gains.blue &&
           (gains.green | gains.red | gains.blue) <= WB_GAIN_MASK;
}

static void unshifted_gains(const unsigned char *request, int mode, unsigned int kelvin,
                            int exposure, struct GainTriplet *gains)
{
    if (mode == AUTO_WB) {
        *gains = *(const struct GainTriplet *)(request + XPP_BKT_REQUEST_WB_AUTO_GAINS_OFFSET);
    } else if (mode == KELVIN_WB) {
        bkt_wb_kelvin_gains(kelvin, exposure, gains);
    } else if (mode >= FIRST_CUSTOM_WB) {
        bkt_wb_custom_gains(mode, 0, &gains->red, &gains->green, &gains->blue, 0, 0);
        if (!valid_gains(*gains))
            bkt_wb_preset_gains(DAYLIGHT_MODE, exposure, gains);
    } else {
        bkt_wb_preset_gains(native_modes[mode], exposure, gains);
    }
}

void bracket_prepare_white_balance(unsigned char *meta, const unsigned char *request,
                                             unsigned int frame, int context)
{
    struct FrameWhiteBalance *output = &frame_white_balance[frame - 2];
    output->request = 0;
    if (context < 0) return;

    int mode = bracket_developer_code(XPP_SETP_WB, context);
    if ((unsigned int)mode >= sizeof native_modes) return;
    unsigned int stored_mode = bracket_read(XPP_SETP_WB, context);
    unsigned int kelvin = 0;
    int kelvin_index = 0;
    if (mode == KELVIN_WB) {
        kelvin_index = bracket_developer_code(XPP_SETP_KELVIN, context);
        if (kelvin_index < 0) return;
        /* Stock Kelvin c0 counts down from 10000 K while c2 counts up. */
        extern const unsigned int *const setp_conv_tables[];
        unsigned int stored = bracket_read(XPP_SETP_KELVIN, context);
        if (stored > 30) return;
        kelvin = setp_conv_tables[XPP_SETP_KELVIN][stored * 4 + 3];
    }

    int same_mode = request[XPP_BKT_REQUEST_WB_MODE_OFFSET] == native_modes[mode] &&
        (mode != KELVIN_WB || request[XPP_BKT_REQUEST_WB_KELVIN_OFFSET] == kelvin_index);
    const signed char *as_shot_shift = (const signed char *)request + XPP_BKT_REQUEST_WB_SHIFT_OFFSET;
    struct FM_BracketShift shift = {0};
    FM_BracketShiftAsked_emit(&(struct FM_BracketShiftAsked){(unsigned int)context, &shift});
    if (shift.mode_plus_one != stored_mode + 1) {
        /* The native slots have no independent shift. Old slots inherit the
         * stock shift for their WB mode until saved with this mod. */
        if (same_mode) {
            shift.red = as_shot_shift[0];
            shift.blue = as_shot_shift[1];
        } else if (!stock_shift(stored_mode, &shift)) {
            return;
        }
    }
    if (same_mode && shift.red == as_shot_shift[0] && shift.blue == as_shot_shift[1]) return;

    int exposure = *(const short *)(request + XPP_BKT_REQUEST_WB_EXPOSURE_OFFSET);
    struct GainInput input = {
        .red_shift = shift.red,
        .blue_shift = shift.blue,
        .calibration = bkt_wb_calibration_code(request[XPP_BKT_REQUEST_WB_CALIBRATION_OFFSET]),
        .correction = request[XPP_BKT_REQUEST_WB_CORRECTION_OFFSET],
    };
    unshifted_gains(request, mode, kelvin, exposure, &input.gains);
    if (!valid_gains(input.gains)) return;

    struct GainTriplet shifted, adjusted;
    bkt_wb_shift_gains(&input, &shifted, 0, 0);
    bkt_wb_adjust_gains(native_modes[mode], &shifted,
                        request[XPP_BKT_REQUEST_WB_SENSITIVITY_OFFSET],
                        &adjusted, 0, exposure, 0, 0, 0);
    bkt_wb_finalize_gains(&adjusted, 0, &output->gains, 0, 0);
    if (!valid_gains(output->gains)) return;

    meta[META_WHITE_BALANCE] = native_modes[mode];
    output->request = request;
}

static void *current_thread(void)
{
    unsigned int cpu;
    __asm__ volatile ("mrc p15, 0, %0, c0, c0, 5" : "=r"(cpu));
    cpu &= 1;
    return tx_interrupt_states[cpu] ? 0 : tx_current_threads[cpu];
}

void bracket_configure_white_balance_stock(void);
int bracket_configure_white_balance(unsigned int *args)
{
    const unsigned char *request = (const unsigned char *)args[0];
    if (request[XPP_BKT_REQUEST_DRIVE_OFFSET] != XPP_BKT_FILM_DRIVE ||
        !bracket_settings().on) return 0;
    unsigned int frame = *(const unsigned short *)(request + XPP_BKT_REQUEST_FRAME_OFFSET);
    if (frame < 2 || frame > 3) return 0;
    struct FrameWhiteBalance *output = &frame_white_balance[frame - 2];
    if (output->request != request) return 0;
    void *owner = current_thread();
    if (!owner || __atomic_load_n(&white_balance_owner, __ATOMIC_ACQUIRE)) return 0;

    /* Native configuration can restore the stock color block first. Under
     * the same processing lease, publish our triplet before RECC starts. */
    FM_ENTRY_ARGS_STOCK(bracket_configure_white_balance,
              void(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int))(
                  args[0], args[1], args[2], args[3], args[4], args[5]);
    struct GainTriplet gains = output->gains;
    output->request = 0;
    unsigned int words[WB_DESCRIPTOR_FIRST_WORD + 2];
    words[WB_DESCRIPTOR_FIRST_WORD] =
        (colour_unit_shadow[WB_DESCRIPTOR_FIRST_WORD] & ~(WB_GAIN_MASK | (WB_GAIN_MASK << 16))) |
        gains.red | (unsigned int)gains.green << 16;
    words[WB_DESCRIPTOR_FIRST_WORD + 1] =
        (colour_unit_shadow[WB_DESCRIPTOR_FIRST_WORD + 1] & ~WB_GAIN_MASK) | gains.blue;
    __atomic_store_n(&white_balance_owner, owner, __ATOMIC_RELEASE);
    colour_unit_descriptor_write(words, bkt_white_balance_descriptors, 2);
    return 1;
}
FM_HOOK_ENTRY_ARGS(bkt_recc_configure, bracket_configure_white_balance);

int bracket_release_white_balance(unsigned int *args)
{
    (void)args;
    void *owner = __atomic_load_n(&white_balance_owner, __ATOMIC_ACQUIRE);
    if (owner && owner == current_thread()) {
        colour_unit_descriptor_write((const void *)colour_unit_shadow, bkt_white_balance_descriptors, 2);
        __atomic_store_n(&white_balance_owner, 0, __ATOMIC_RELEASE);
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(bkt_recc_release, bracket_release_white_balance);
