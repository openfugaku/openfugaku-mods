/* noise-reduction on X-Processor 4 (README.md): LUMA NR OFF and COLOR NR LOW below -4 in NOISE
 * REDUCTION, on the X-T3 5.11, X-T4 2.12 and X-T30 II 2.04.
 *
 * Menu: an X70_STOCK_CHOICE through lib/menu-stock-choices and the body's binding (noise-xt3 for the
 * X-T3, its xt4-212 / xt30ii-204 bindings for the X-T4 / X-T30 II: I.Q., MY MENU and Q;
 * NR has no Fn chooser; the X-T3 binding also lists the rows in
 * the custom-setting editor's picker, which the X-T4 and X-T30 II do not have). The binding's
 * NOISE_BODY_PROPERTY is the body's UI_SETP_NR (0x292, 0x3bd, 0x39d); these bodies map keys 0..8 to
 * stored 0..8. Extra keys 10 and 11 (key 9 is left free as on the X-T20, whose 9 is the
 * aggregate availability query) stand on stored 0 (-4): the bank keeps -4 and the extra key
 * lives in FUJIMOD/SETTINGS.JSN, so no mod value reaches a settings bank, a custom slot or flash.
 *
 * Engine (README.md): a still's NR comes from the develop block that
 * develop_block_build(out, profile) fills; the target field
 * develop_profile_noise_level names the NR byte (stored
 * 0..8): +0x88 on the X-T30 II, rather than the original X-T3's +0x8c. It calls
 * nr_luma_build(profile, out + 2) and nr_chroma_build(profile, out + 0x118e on the X-T3,
 * out + 0x1192 on the X-T4 and X-T30 II) once each (static analysis of the images):
 *   luma: three sets of five {slope, offset} shorts, the offsets at block +0x2c, +0x30 .. +0x3c
 *     of each set (stride 0x18); these bodies copy each built set there with the same halfword
 *     order. On the X-T3 the offsets are 160 * S / 64 with S = 16 at -4 (40), 64 at 0 (160),
 *     96 at +4 (240), measured in the routine harness; on the X-T4 the level indexes the
 *     builder's tables but the values are not measured. The X-T30 II preserves the same
 *     three-set output layout; its NR byte is profile +0x88. Its halfword at +0x8c is a separate
 *     strength multiplier, so it must not gate the extra row.
 *   chroma: four bytes at block +0x84..+0x87. The X-T3 computes (M[level] * C[iso]) >> 6
 *     clamped to 255, M = 128 at -4 down to 8 at +4: lower smooths more. The X-T4 reads them from
 *     a per-ISO table that the level does not index; its one level read feeds other bytes.
 *     The X-T30 II likewise copies four bytes to +0x84..+0x87 from its ISO/context-selected table;
 *     these bytes are not indexed by the NR level.
 * Entry hooks run stock, then, for a still (the call from develop_block_build) at -4 in REC with
 * an extra key current, LUMA NR OFF zeroes the 15 offsets (on the X-T3 the stock tables' own
 * strength-0 result) and COLOR NR LOW also sets the four chroma bytes to 255 (on the X-T3 the
 * weakest the formula gives; -4 already gives 255 below ISO 3200). */
#include "x70mod.h"
#include "../../include/fm_development_noise_floor.h"
#include "../../include/target/fm_noise_floor_port.h"
#include "fm_hook.h"
#include "development_xp4_noise_floor_target.generated.h"

#define LIKE 0u                 /* stored 0 = -4 */
#define KEY_COLOR_LOW ((unsigned int)FM_NOISE_XP4_COLOR_LOW)
#define MODE_REC 3u             /* ui_mode: REC 3, PLAY 4, SETUP_REC 5, SETUP_PLAY 6 */
#define PROFILE_LEVEL DEVELOPMENT_XP4_NOISE_FLOOR_DEVELOP_PROFILE_NOISE_LEVEL
#define LUMA_SETS 3
#define LUMA_SET_STRIDE 0x18    /* set A at block +0x28, B +0x40, C +0x58 */
#define LUMA_FIRST_OFFSET 0x2c  /* offsets at set +4, +8, +0xc, +0x10, +0x14 */
#define LUMA_OFFSETS 5
#define CHROMA_FIELDS 0x84
#define CHROMA_COUNT 4

extern volatile unsigned char ui_mode;
/* Return addresses of develop_block_build's calls of the two builders (the still path). */
extern char develop_nr_luma_return[], develop_nr_chroma_return[];

/* For the tests: still blocks rewritten per builder. */
X70_SHARED volatile unsigned int nr_xp4_luma_writes, nr_xp4_chroma_writes;
/* What the builders saw, for a camera session to read over USB (no emulated body takes a still):
 * per builder [luma, chroma] the calls and the calls from develop_block_build, the last call's
 * return address, and for the last call from develop_block_build the UI mode, profile NR level
 * and current extra key. */
X70_SHARED volatile unsigned int nr_xp4_builder_calls[2], nr_xp4_builder_still_calls[2];
X70_SHARED volatile unsigned int nr_xp4_last_mode, nr_xp4_last_caller, nr_xp4_last_level, nr_xp4_last_key;

/* The added choice and its rows (lib/menu-stock-choices/noise-xt3), whose lists
 * know the body's setting. */
void FM_Development_offerNoiseFloor(bool offered) { FM_NoiseRows_offer(offered); }

/* The extra key for a still at -4 in REC, else 0. `builder` is 0 for luma, 1 for chroma. */
static unsigned int still_key(int builder, const unsigned char *profile, unsigned int caller, unsigned int still_return)
{
    unsigned int key;
    ++nr_xp4_builder_calls[builder];
    nr_xp4_last_caller = caller;
    /* Only the still path's first argument is a develop profile: the other callers' is not
     * read (reading it on every call stopped the X-T4 2.12 boot in the emulator). */
    if (caller != still_return) return 0;
    ++nr_xp4_builder_still_calls[builder];
    nr_xp4_last_mode = ui_mode;
    nr_xp4_last_level = profile[PROFILE_LEVEL];
    nr_xp4_last_key = key = FM_NoiseRows_current();
    if (ui_mode != MODE_REC || profile[PROFILE_LEVEL] != LIKE) return 0;
    return key == FM_NOISE_XP4_LUMA_OFF || key == FM_NOISE_XP4_COLOR_LOW ? key : 0;
}

typedef unsigned int builder(unsigned int, unsigned int);

int nr_xp4_luma_build(unsigned int *args);
FM_HOOK_ENTRY_ARGS(nr_luma_build, nr_xp4_luma_build);
int nr_xp4_luma_build(unsigned int *args)
{
    volatile unsigned short *block = (volatile unsigned short *)args[1];
    unsigned int key = still_key(0, (const unsigned char *)args[0], args[-1], (unsigned int)develop_nr_luma_return), set, i;
    args[0] = FM_ENTRY_ARGS_STOCK(nr_xp4_luma_build, builder)(args[0], args[1]);
    if (key) {
        for (set = 0; set < LUMA_SETS; ++set)
            for (i = 0; i < LUMA_OFFSETS; ++i)
                block[(LUMA_FIRST_OFFSET + set * LUMA_SET_STRIDE) / 2 + 2 * i] = 0;
        ++nr_xp4_luma_writes;
    }
    return 1;
}

int nr_xp4_chroma_build(unsigned int *args);
FM_HOOK_ENTRY_ARGS(nr_chroma_build, nr_xp4_chroma_build);
int nr_xp4_chroma_build(unsigned int *args)
{
    volatile unsigned char *block = (volatile unsigned char *)args[1];
    unsigned int key = still_key(1, (const unsigned char *)args[0], args[-1], (unsigned int)develop_nr_chroma_return), i;
    args[0] = FM_ENTRY_ARGS_STOCK(nr_xp4_chroma_build, builder)(args[0], args[1]);
    if (key == KEY_COLOR_LOW) {
        for (i = 0; i < CHROMA_COUNT; ++i) block[CHROMA_FIELDS + i] = 0xff;
        ++nr_xp4_chroma_writes;
    }
    return 1;
}
