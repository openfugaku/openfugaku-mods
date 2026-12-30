/* Still-engine words for the NOISE REDUCTION levels below -2. A pass uses the
 * selected level only when its own NR is -2 (scan option 0x198 = 0); the
 * level is latched where stock imports that option, before the pass's copies.
 * The rounding dither enables (FFF44300 bit 16, FFF4462c bit 24) are never
 * changed. */
#include "fm_film_noise.h"
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "fm_still_registers.h"
#include "../../include/target/fm_noise_floor_port.h"
#include "level.h"

struct scan_options;
void scan_set_option_198(struct scan_options *options, int value);

enum { LEVEL_NONE, LEVEL_LUMA_OFF, LEVEL_COLOR_LOW, LEVEL_SPECKLE, LEVEL_OFF };

X70_SHARED volatile unsigned int noise_reduction_pass_level;
X70_SHARED unsigned int noise_reduction_filter_status;

void noise_reduction_set_option_198(struct scan_options *options, int value)
{
    /* A hidden feature develops as stock -2. The level follows the menu's NR, before a film's offset. */
    noise_reduction_pass_level = value == 0 && !FM_NoiseFloor_hidden() ? (unsigned int)noise_reduction_level() : LEVEL_NONE;
    scan_set_option_198(options, FM_FilmEngine_noiseReduction(options, value));
}
FM_HOOK_CALL(scan_import_configuration, scan_set_option_198, 1, noise_reduction_set_option_198);
FM_HOOK_CALL(dcfu_import_scan_configuration, scan_set_option_198, 1, noise_reduction_set_option_198);
FM_HOOK_CALL(dcfu_import_scan_record, scan_set_option_198, 1, noise_reduction_set_option_198);

static int active(void)
{ return noise_reduction_pass_level != LEVEL_NONE; }

#define WIDE_FIELDS 0x3f3f3f3fu   /* FFF44634 fields 0-3: 63 is the weakest edge-aware smoothing */
#define MODE20 0x1u                /* FFF44500: small chroma blur */
#define MODE19 0x10u               /* FFF44500: chroma median, 5 horizontal then 5 vertical */
#define MODE13 0x70000000u         /* FFF44500: pulls bright, colorful samples toward neutral */

unsigned int noise_reduction_word(volatile unsigned int *address, unsigned int value)
{
    unsigned int level = noise_reduction_pass_level;
    switch ((unsigned int)address) {
    case STILL_REGISTER(0x01c): case STILL_REGISTER(0x020): case STILL_REGISTER(0x024): case STILL_REGISTER(0x028):
        return 0;                                   /* luma texture stage off */
    case STILL_REGISTER(0x228):
        return 0;                                   /* demosaic texture threshold off */
    case STILL_REGISTER(0x634):                     /* first wide chroma pass fields */
        return level == LEVEL_COLOR_LOW ? value | WIDE_FIELDS : value;
    case STILL_REGISTER(0x62c):                     /* bit 0: first wide chroma pass */
        return level >= LEVEL_SPECKLE ? value & ~1u : value;
    case STILL_REGISTER(0x638):                     /* bit 0: second wide chroma pass (ISO 3200+) */
        return level >= LEVEL_COLOR_LOW ? value & ~1u : value;
    case STILL_REGISTER(0x500):
        if (level == LEVEL_SPECKLE) return value & ~(MODE20 | MODE13);
        return level == LEVEL_OFF ? value & ~(MODE20 | MODE19 | MODE13) : value;
    }
    return value;
}

X70_SHARED static struct still_register_filter_state filter_state;

void noise_reduction_engine_register(void)
{
    static const struct still_register_filter filter = { .active = active, .word = noise_reduction_word };

    noise_reduction_filter_status = (unsigned int)FM_Development_addRegisterFilter(&filter, &filter_state);
}
FM_ON(FM_BootSettings, noise_reduction_engine_register);
