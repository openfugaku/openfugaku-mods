/* A setting changed while a shot reads the tables gets its tables when the
 * shot ends, and one builder runs at a time. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define X70_SHARED

typedef struct { int strength, color, size; } FM_StillLightLook;

static FM_StillLightLook chosen;
static volatile unsigned int halation_applying, halation_ready;
static int tables, *halation_tables;
static int builds, depth, deepest, change_to = -1;

static unsigned int ready_key(const FM_StillLightLook *look)
{ return (unsigned int)look->strength | (unsigned int)look->color << 8 | (unsigned int)look->size << 12 | 1u << 16; }
static bool wants_glow(const FM_StillLightLook *look) { return look->strength > 0; }
static unsigned int key(int strength) { return ready_key(&(FM_StillLightLook){strength, 0, 0}); }
static void prepare(void);

/* light.c's, without the engine: nothing while a shot reads the tables. */
static void build_tables(void)
{
    const FM_StillLightLook look = chosen;
    if (++depth > deepest) deepest = depth;
    ++builds;
    if (!halation_applying) {
        halation_ready = 0;
        halation_tables = wants_glow(&look) ? &tables : 0;
        if (change_to >= 0) {           /* the UI task, in the middle of this build */
            chosen.strength = change_to;
            change_to = -1;
            prepare();
        }
        if (halation_tables) halation_ready = ready_key(&look);
    }
    --depth;
}
#include "../exr2/workers/light_tables.h"

static int failures;
static void expect(int condition, const char *what)
{ if (!condition) { printf("FAIL: %s\n", what); ++failures; } }
static void set(int strength) { chosen.strength = strength; prepare(); }

int main(void)
{
    set(2);
    expect(halation_ready == key(2), "a change between shots builds");
    halation_applying = 1;
    set(4);
    expect(halation_ready == key(2), "a shot keeps its tables");
    release_tables();
    expect(!halation_applying && halation_ready == key(4), "the shot's end builds the new setting");
    builds = 0;
    halation_applying = 1;
    release_tables();
    expect(builds == 0, "an unchanged setting is not rebuilt");
    halation_applying = 1;
    set(0);
    expect(halation_tables != 0, "OFF during a shot keeps the tables");
    release_tables();
    expect(halation_tables == 0, "the shot's end frees them");
    change_to = 3;
    set(1);
    expect(halation_ready == key(3), "a change during a build gets its own");
    expect(deepest == 1, "one builder at a time");
    return failures != 0;
}
