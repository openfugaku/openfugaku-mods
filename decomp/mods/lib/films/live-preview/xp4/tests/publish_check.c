/* Host check of xp4/publish.c: a stand-in for stock's publication writes named stages of a block to a register array,
 * and can start another publication in the middle, as the display interrupt can. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "film_live_override.h"

#define BASE 0xfff68000u
enum { WORDS = 263, BLOCKS = 9, RUNS = 0x80, STAGE_LUT = 0x400, STAGE_AXES = 0x800, EVERYTHING = 0x3fbdf };
struct live_colour_run { unsigned int address, offset; unsigned short words, reserved; };

unsigned char live_colour_blocks[BLOCKS * WORDS * 4] __attribute__((aligned(8)));
struct live_colour_run live_colour_runs[RUNS];
unsigned char live_colour_lut[1], live_colour_axes[1];
unsigned int live_colour_changed;
unsigned char live_colour_due, live_params_movie_cache[1];
int film_live_publish(unsigned int *), film_live_service(unsigned int *), film_live_request_refresh(void);
extern volatile unsigned int film_live_publications, film_live_refusals;

static unsigned int registers[WORDS], lut_writes, axes_writes, lut_stage_blocks, written;
static int enabled, writing;
static void (*in_the_middle)(void);

/* Words 0..4 are the enable words, sent with any stage; the rest is split over eight stages. */
static unsigned int stage_of(unsigned int word)
{
    static const unsigned int stages[] = {0x1, 0x4, 0x8, 0x10, 0x40, 0x80, 0x200, 0x2};
    return stages[(word - 5) * 8 / (WORDS - 5)];
}
void live_colour_lut_write(const void *record) { assert(record == live_colour_lut); ++lut_writes; }
void live_colour_axes_write(const void *record) { assert(record == live_colour_axes); ++axes_writes; }
void film_live_publish_stock(unsigned int stages, unsigned int block)
{
    const unsigned int *words = (const unsigned int *)live_colour_blocks + block * WORDS;
    unsigned int i;

    assert(block < BLOCKS);
    if (stages & (STAGE_LUT | STAGE_AXES)) {
        lut_stage_blocks |= 1u << block;
        lut_writes += !!(stages & STAGE_LUT);
        axes_writes += !!(stages & STAGE_AXES);
    }
    for (i = 0; i < WORDS; ++i) {
        if (i < 5 ? stages != 0 : (stages & stage_of(i)) != 0) registers[i] = words[i], ++written;
        if (i == WORDS / 2 && in_the_middle) {
            void (*act)(void) = in_the_middle;
            in_the_middle = 0;
            act();
        }
    }
}

static int active(void) { return enabled; }
static unsigned int word(unsigned int address, unsigned int stock)
{
    unsigned int index = (address - BASE) / 4;

    /* Some words are the policy's, the others stock's: among them those of stage 2, which no policy may change. */
    return address % 3 && (index < 5 || stage_of(index) != 0x2) ? stock ^ 0xffffu : stock;
}
static const struct film_live_override policy = {.priority = 1, .active = active, .word = word};
static struct film_live_override_state state;

static unsigned int *stock_words(void) { return (unsigned int *)live_colour_blocks; }
static void publish(unsigned int stages)
{
    unsigned int args[4] = {stages, 0, 0, 0};
    if (!film_live_publish(args)) film_live_publish_stock(args[0], args[1]);
}
/* Stock's service: the hook, then the stock body. */
static void service(void)
{
    unsigned int args[4] = {0}, changed;
    assert(!film_live_service(args));
    if (live_colour_due != 1) return;
    changed = live_colour_changed;
    publish(changed);
    live_colour_changed = 0;
    live_colour_due = 0;
}
static int shows(int with_policy)
{
    unsigned int i;
    for (i = 0; i < WORDS; ++i)
        if (registers[i] != (with_policy ? word(BASE + 4 * i, stock_words()[i]) : stock_words()[i])) return 0;
    return 1;
}
static void build(unsigned int seed)
{
    unsigned int i;
    for (i = 0; i < WORDS; ++i) stock_words()[i] = seed * 2654435761u + i * 40503u;
}
static void switch_off_and_publish(void) { enabled = 0; publish(0x10); }
static void switch_on_and_publish(void) { enabled = 1; publish(0x10); }
static void rebuild_and_publish(void) { build(77); publish(EVERYTHING); }

int main(void)
{
    unsigned int i, before;

    for (i = 0; i < RUNS; ++i) {
        unsigned int first = i * 2, words = i == RUNS - 1 ? WORDS - first : 2;
        live_colour_runs[i] = (struct live_colour_run){BASE + 4 * first, 4 * first, (unsigned short)words, 0};
    }
    assert(!film_register_live_override(&policy, &state));

    /* Off: stock's publication, word for word and no more often. */
    build(1);
    publish(EVERYTHING);
    assert(shows(0) && film_live_publications == 0);
    written = 0;
    publish(0x10);
    before = written;
    written = 0;
    film_live_publish_stock(0x10, 0);
    assert(written == before);
    service();
    assert(live_colour_due == 0 && written == before);

    /* On: the next service publishes the policy's words without any change of stock's. */
    enabled = 1;
    service();
    assert(shows(1) && film_live_publications == 1);
    service();
    assert(film_live_publications == 1);            /* and only once */
    /* A new stock build goes out with the policy's words. */
    build(2);
    publish(EVERYTHING);
    assert(shows(1));
    /* The 3D LUT and six-axis records of block 0 go out, never those of a spare block. */
    lut_writes = axes_writes = lut_stage_blocks = 0;
    stock_words()[4] ^= 1;                          /* stock switches the LUT on: the enable words go with it */
    publish(STAGE_LUT | STAGE_AXES);
    assert(lut_writes == 1 && axes_writes == 1 && lut_stage_blocks == 0 && shows(1));

    /* Movie mode: stock's words, and the policy's again afterwards. */
    live_params_movie_cache[0] = 1;
    service();
    assert(shows(0));
    live_params_movie_cache[0] = 0;
    service();
    assert(shows(1));

    /* Off: exactly stock's words, also those built while the policy was on. */
    build(3);
    publish(0x2);
    enabled = 0;
    service();
    publish(0x2);
    assert(shows(0));

    /* Nothing is forced while stock has changed stages that its build has not finished. */
    enabled = 1;
    live_colour_changed = 0x10;
    service();
    assert(live_colour_due == 0 && live_colour_changed == 0x10);
    live_colour_due = 1;
    service();
    assert(shows(1) && live_colour_changed == 0);

    /* One publication inside another: the service puts right what the two left mixed. */
    in_the_middle = switch_off_and_publish;
    publish(EVERYTHING);
    service();
    service();
    assert(shows(0));
    in_the_middle = switch_on_and_publish;
    publish(EVERYTHING);
    service();
    service();
    assert(shows(1));
    in_the_middle = rebuild_and_publish;
    publish(EVERYTHING);
    service();
    service();
    assert(shows(1));
    assert(film_live_refusals == 0);

    /* A policy that changed its own words asks for a publication. */
    before = film_live_publications;
    assert(!film_live_request_refresh());
    service();
    assert(film_live_publications == before + 1);
    /* Stock's words were never written. */
    build(77);
    assert(shows(1) && !writing);
    puts("ok");
    return 0;
}
