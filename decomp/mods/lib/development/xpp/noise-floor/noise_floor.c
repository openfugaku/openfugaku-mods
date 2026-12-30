/* noise-reduction on the X-Processor Pro (README.md): NR LOW and NR OFF below -4.
 *
 * Menu: an X70_STOCK_CHOICE through lib/menu-stock-choices and its noise binding (I.Q., MY
 * MENU and Q; NR has no Fn chooser). Extra keys 10 and 11 (stock keys 0..8, 9 is the
 * aggregate availability query) stand on stored 0 (-4): the bank keeps -4 and the extra key
 * lives in FUJIMOD/SETTINGS.JSN, so no mod value reaches a settings bank, a custom slot or
 * flash.
 *
 * Strength: the X-T20 develops NR with one strength value, written into 15 words of the
 * unit at 0xfffab000 (+0x30..+0x70 except +0x44 and +0x5c, which hold a constant). Stored
 * 0..8 give 40, 70, 100, 130, 160, 180, 200, 220, 240 (graph board, xpro-lab
 * docs/research/firmware/xt20-noise-reduction.md). nr_unit_write(block) copies the RAM block
 * nr_unit_block to the unit once per still; its only caller always passes nr_unit_block.
 * Replace the 15 words, while they hold -4's 40, with the extra level's value
 * before stock writes them: NR LOW = 10 (the 30-step line below neutral), NR OFF = 0
 * (the line clamped at zero). X-E3 scopes this change to its still publication
 * call and restores the staging block after the synchronous register writes.
 * The emulator's development ignores the unit. */
#include "fm_event.h"
#include "x70mod.h"
#include "../../include/fm_development_noise_floor.h"
#include "../../include/target/fm_noise_floor_port.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "fm_hook.h"

#ifndef XPP_SETP_NR
#define XPP_SETP_NR 0x1ae     /* X-T20; a target header overrides it */
#endif
#define NR ((unsigned int)XPP_SETP_NR)  /* UI_SETP_NR */
#define LIKE 0u                 /* stored 0 = -4 */
#define FIRST ((unsigned int)FM_NOISE_XPP_MINUS_5)
#define COUNT 2u
#define MODE_REC 3u             /* ui_mode: REC 3, PLAY 4, SETUP_REC 5, SETUP_PLAY 6 */
/* The strength levels, X-T20 2.11 unless the target header gives its own (x100f-212.h: every level
 * is 0.6 of the X-T20's). Both bodies keep the strength in the same 15 words. */
#ifndef XPP_NR_LIKE_STRENGTH
#define XPP_NR_LIKE_STRENGTH 40u        /* -4's words */
#define XPP_NR_MINUS5_STRENGTH 10u      /* the 30-step line below neutral */
#define XPP_NR_MINUS6_STRENGTH 0u       /* the line clamped at zero */
#endif
#define LIKE_STRENGTH XPP_NR_LIKE_STRENGTH
#define FIRST_WORD (0x30u / 4)
#define LAST_WORD (0x70u / 4)
#define CONSTANT_A (0x44u / 4)  /* 0xc8966432 at every level */
#define CONSTANT_B (0x5cu / 4)

extern volatile unsigned char ui_mode;
extern volatile unsigned int nr_unit_block[];

static const unsigned int strengths[COUNT] = { XPP_NR_MINUS5_STRENGTH, XPP_NR_MINUS6_STRENGTH };

X70_SHARED volatile unsigned int nr_xt20_enabled, nr_xt20_value;
X70_SHARED volatile int nr_xt20_status = -2;        /* enrollment result; -2 before FM_BootSettings */
/* For the graph tests: blocks rewritten, blocks left stock because a word did not hold 40,
 * and the last strength written. */
X70_SHARED volatile unsigned int nr_xt20_writes, nr_xt20_mismatches, nr_xt20_last;

/* The levels are withdrawn; nothing is enrolled unless they were offered. */
X70_SHARED static volatile unsigned int withdrawn;
int FM_NoiseFloor_hidden(void) { return withdrawn != 0; }

static int extra(unsigned int key) { return key >= FIRST && key < FIRST + COUNT; }

/* The extra key only while the stock value underneath is -4: a recalled C1-C7 profile, a
 * card-less boot or a stock choice wins. */
static unsigned int remembered(void *unused)
{
    (void)unused;
    if (!nr_xt20_enabled || !extra(nr_xt20_value) || x70_settings_current_stock(NR) != LIKE)
        return X70_MOD_VALUE_NONE;
    return nr_xt20_value;
}

static unsigned int current(void *unused)
{
    return withdrawn ? X70_MOD_VALUE_NONE : remembered(unused);
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (!extra(key)) return;
    x70_settings_apply_stock(NR, LIKE);
    nr_xt20_enabled = 1;
    nr_xt20_value = key;
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    nr_xt20_enabled = 0;
    nr_xt20_value = key;
}

static const char *const nr_names[] = { "minus_5", "minus_6" };
X70_STOCK_CHOICE(nr_xt20_choice, NR, FIRST, "noise_reduction", nr_names,
    .current = current, .remembered = remembered, .apply = apply, .clear = clear);

static int hidden(unsigned int key, unsigned int effective)
{
    (void)effective;
    return withdrawn && extra(key);
}

void FM_Development_offerNoiseFloor(bool offered)
{
    withdrawn = !offered;
    if (nr_xt20_status != -2) {
        (void)xpp_menu_stock_relayout(NR);
        return;
    }
    nr_xt20_status = nr_xt20_choice_register();
    xpp_menu_stock_filter(NR, hidden);
}

static void write_strength_words(volatile unsigned int *block, unsigned int strength)
{
    for (unsigned int i = FIRST_WORD; i <= LAST_WORD; ++i)
        if (i != CONSTANT_A && i != CONSTANT_B) block[i] = strength;
}

#ifdef XPP_NR_XE3_STILL
extern int xpp_menu_stock_custom_editor(void);
#endif

static int replace_strength(volatile unsigned int *block)
{
    unsigned int key, strength, i;
    /* Pass through, reading nothing more, outside REC (set-up, playback, updater, JIG). */
    if (ui_mode != MODE_REC || block != nr_unit_block) return 0;
#ifdef XPP_NR_XE3_STILL
    if (xpp_menu_stock_custom_editor()) return 0;
#endif
    key = current(0);
    if (!extra(key)) return 0;
    for (i = FIRST_WORD; i <= LAST_WORD; ++i)
        if (i != CONSTANT_A && i != CONSTANT_B && block[i] != LIKE_STRENGTH) {
            ++nr_xt20_mismatches;
            return 0;
        }
    strength = strengths[key - FIRST];
    write_strength_words(block, strength);
    nr_xt20_last = strength;
    ++nr_xt20_writes;
    return 1;
}

#ifdef XPP_NR_XE3_STILL
extern char nr_xe3_publish_call[];
extern unsigned int nr_xe3_publish_native(volatile unsigned int *block);

static unsigned int nr_xe3_publish_hook(volatile unsigned int *block)
{
    int replaced = replace_strength(block);
    unsigned int result = nr_xe3_publish_native(block);
    if (replaced) write_strength_words(block, LIKE_STRENGTH);
    return result;
}
FM_HOOK_BL(nr_xe3_publish_call, nr_xe3_publish_hook);
#else
int nr_xt20_unit_write(unsigned int *args)
{
    replace_strength((volatile unsigned int *)args[0]);
    return 0;
}
FM_HOOK_ENTRY_ARGS(nr_unit_write, nr_xt20_unit_write);
#endif
