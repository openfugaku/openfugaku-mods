/* The pass over a raster offered in bands gives lib/light-leaks' own bytes. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "../pass.h"

enum { WIDTH = 128, HEIGHT = 96, STRIDE = WIDTH * 2 + 16 };
static unsigned int seed;
unsigned int FM_LightLeaksSeed(uintptr_t picture)
{
    (void)picture;
    return seed;
}

int main(void)
{
    const FM_StillPass pass = FM_LightLeaksPass;
    FM_StillShot shot = {.output = FM_STILL_JPEG, .origin = FM_STILL_CAPTURE, .drive = FM_STILL_SINGLE};
    const FM_StillDescription desc = {WIDTH, HEIGHT, {0, 0, WIDTH, HEIGHT}, 4096, {0, 0, WIDTH, HEIGHT}};
    assert(!pass.active(NULL, &shot));
    assert(!FM_LightLeaksEnabled(&(FM_LeaksLook){0}));
    assert(!FM_LightLeaksEnabled(&(FM_LeaksLook){.level = X70_LEAK_LEVELS}));
    assert(!FM_LightLeaksEnabled(&(FM_LeaksLook){.level = 1, .color = X70_LEAK_COLORS}));
    assert(FM_LightLeaksEnabled(&(FM_LeaksLook){.expired = 1}));

    for (int i = 0; i < 6; ++i) {
        struct x70_leak_plan plan;
        static struct x70_leak_field field;
        unsigned char expected[HEIGHT][STRIDE], actual[HEIGHT][STRIDE];
        FM_LeaksLook look = {.level = 1 + i / 3, .color = i % 3};
        memset(expected, 96, sizeof expected);
        memcpy(actual, expected, sizeof actual);
        struct x70_leak_raster raster = {expected[0], WIDTH, HEIGHT, STRIDE};
        /* Some seeds produce no light. Pick a nonempty reference for each color. */
        for (seed = 1; seed < 100; ++seed) {
            x70_leak_plan_draw(&plan, seed, look.level, look.color, 0);
            if (x70_leak_plan_active(&plan))
                break;
        }
        assert(seed < 100 && x70_leak_apply(&raster, &plan, &field) > 0);
        assert(memcmp(expected, actual, sizeof actual) != 0);

        shot.settings = &look;
        assert(pass.active(NULL, &shot));
        void *state = calloc(1, pass.state_bytes);
        size_t bytes = pass.scratch[0].bytes;
        assert(state && pass.prepare(NULL, &shot, &desc, state, &bytes));
        /* A change of the setting now belongs to the next picture. */
        look = (FM_LeaksLook){0};
        void *slot = aligned_alloc(64, (bytes + 63) & ~(size_t)63);
        FM_StillScratch scratch = {&slot, 1};
        FM_StillReadView input = {.pixels = actual[0], .stride = STRIDE, .rect = desc.saved};
        assert(slot && pass.settle(NULL, state, &input, scratch) == FM_STILL_APPLY);
        for (unsigned int y = 0; y < HEIGHT; y += 32) {
            FM_StillWriteView out = {.pixels = actual[y], .stride = STRIDE, .rect = {0, y, WIDTH, 32}};
            pass.stages[0].run.rows(NULL, state, &out, scratch);
        }
        pass.cleanup(NULL, state, FM_STILL_COMPLETED);
        assert(!memcmp(expected, actual, sizeof actual));
        free(slot);
        free(state);
    }
    return 0;
}
