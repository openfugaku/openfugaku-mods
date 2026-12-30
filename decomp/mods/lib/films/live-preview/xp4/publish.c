/* Policies on the X-Processor 4's live colours (README.md, "X-Processor 4").
 *
 * Stock builds the live view's colour words in block 0 of live_colour_blocks and live_colour_publish(stages, block)
 * writes the named stages of that block to the image pipeline. Stock always names block 0; the eight blocks after it
 * stay zero. While a policy is selected, the publication writes a copy of block 0 with the policy's words, made in one
 * of those blocks, so stock's words are never changed and the next publication without a policy restores them.
 *
 * The still pipeline has its own colour pages and its own writer (0x02196514), and nothing here is on its path. A movie
 * records the live colours, so no policy applies in movie mode.
 *
 * Both a task and the display interrupt publish, and one can begin inside the other: every publication claims its own
 * block, nothing waits, and a publication that overlapped another is repeated at the next service. */
#include "x70mod.h"
#include "fm_hook.h"
#include "film_live_override.h"
#include "xpp_live_color.h"

struct live_colour_run {                /* consecutive registers and their words in a block */
    unsigned int address, offset;
    unsigned short words, reserved;
};
_Static_assert(sizeof(struct live_colour_run) == 12, "stock's record");

extern unsigned char live_colour_blocks[];
extern const struct live_colour_run live_colour_runs[];
extern const unsigned char live_colour_lut[], live_colour_axes[];   /* the 3D LUT and six-axis records of block 0 */
extern void live_colour_lut_write(const void *), live_colour_axes_write(const void *);
extern const volatile unsigned int live_colour_changed;     /* stages built and not published yet */
extern volatile unsigned char live_colour_due;              /* 1: the next service publishes */
extern const volatile unsigned char live_params_movie_cache[];

enum {
    BLOCK_BYTES = 0x41c, BLOCKS = 9, RUNS = 0x80,
    STAGE_WHITE_BALANCE = 0x1, STAGE_LUT = 0x400, STAGE_AXES = 0x800,
    /* White balance, tone gain, matrix, curves, chroma, the 21-word block and the luma bands. The enable words go
     * out with any stage. */
    POLICY_STAGES = 0x1 | 0x4 | 0x8 | 0x10 | 0x40 | 0x80 | 0x200,
};

/* The policy whose words the pipeline holds (0: stock's). */
const struct film_live_override *volatile film_live_shown;
/* The publications begun, the spare blocks in use and the stages to publish again. */
static volatile unsigned int begun, busy, again;
/* Publications with a policy, and those that found no free block. Read by the tests and guides. */
volatile unsigned int film_live_publications, film_live_refusals;

static const struct film_live_override *wanted(void)
{
    const struct film_live_override *policy = *live_params_movie_cache == 1 ? 0 : film_live_override_selected();

    return policy && policy->word ? policy : 0;
}

static unsigned int claim(void)
{
    unsigned int block;

    for (block = 1; block < BLOCKS; ++block)
        if (!(__sync_fetch_and_or(&busy, 1u << block) & 1u << block)) return block;
    return 0;
}

static void fill(unsigned int block, const struct film_live_override *policy)
{
    const unsigned int *stock = (const unsigned int *)live_colour_blocks;
    unsigned int *words = (unsigned int *)(live_colour_blocks + block * BLOCK_BYTES);
    const struct live_colour_run *run;
    unsigned int i;

    for (run = live_colour_runs; run < live_colour_runs + RUNS; ++run)
        for (i = 0; i < run->words; ++i)
            words[run->offset / 4 + i] = policy->word(run->address + 4 * i, stock[run->offset / 4 + i]);
}

void film_live_publish_stock(void);
int film_live_publish(unsigned int *args)
{
    const struct film_live_override *policy = wanted();
    unsigned int stages = args[0], block = 0, turn;

    if (args[1]) return 0;
    turn = __sync_add_and_fetch(&begun, 1);
    stages |= __sync_lock_test_and_set(&again, 0);
    if (policy != film_live_shown) stages |= POLICY_STAGES;
    if (policy && !(block = claim())) {
        ++film_live_refusals;
        policy = 0;
    }
    if (block) {
        fill(block, policy);
        if (stages & STAGE_LUT) live_colour_lut_write(live_colour_lut);
        if (stages & STAGE_AXES) live_colour_axes_write(live_colour_axes);
        /* A stage of the block still has to go out, for the enable words. */
        stages = (stages & ~(STAGE_LUT | STAGE_AXES)) | STAGE_WHITE_BALANCE;
        ++film_live_publications;
    }
    FM_ENTRY_ARGS_STOCK(film_live_publish, void(unsigned int, unsigned int))(stages, block);
    if (block) __sync_fetch_and_and(&busy, ~(1u << block));
    film_live_shown = policy;
    if (policy && turn != begun) __sync_fetch_and_or(&again, stages);
    return 1;
}
FM_HOOK_ENTRY_ARGS(live_colour_publish, film_live_publish);

/* Stock's service publishes when a build finished. It also publishes when the policy changed (its owner switched it, or
 * the camera entered or left movie mode), but not between stock's first changed stage and the end of its build: the
 * publication clears live_colour_changed, and the rest of that build would never go out. */
int film_live_service(unsigned int *args)
{
    (void)args;
    if ((again || wanted() != film_live_shown) && !live_colour_due && !live_colour_changed) live_colour_due = 1;
    return 0;
}
FM_HOOK_ENTRY_ARGS(live_colour_service, film_live_service);

int film_live_request_refresh(void)
{
    __sync_fetch_and_or(&again, POLICY_STAGES);
    return 0;
}
