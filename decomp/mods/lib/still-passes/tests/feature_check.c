/* A declared feature: every one is latched before any pass is asked, a hidden
 * one is not latched, and a NULL answer leaves the picture alone. */
#include <assert.h>
#include <string.h>
#include "fm_still_fixture.h"

static char events[16];
static const int first_settings = 3, second_settings = 5;

static void note(char event) { events[strlen(events)] = event; }

static const void *latch_first(const FM_StillShot *shot)
{
    assert(shot->origin == FM_STILL_CAPTURE);
    note('a');
    return &first_settings;
}
static const void *latch_second(const FM_StillShot *shot)
{
    (void)shot;
    note('b');
    return &second_settings;
}
static const void *latch_off(const FM_StillShot *shot)
{
    (void)shot;
    note('n');
    return NULL;
}
static bool first_active(void *self, const FM_StillShot *shot)
{
    (void)self;
    note('A');
    assert(shot->settings == &first_settings);
    return false;
}
static bool second_active(void *self, const FM_StillShot *shot)
{
    (void)self;
    note('B');
    assert(shot->settings == &second_settings);
    return false;
}
static bool never(void *self, const FM_StillShot *shot)
{
    (void)self;
    (void)shot;
    assert(!"a pass without settings is not asked");
    return false;
}
static const FM_StillPass first_pass = {.active = first_active}, second_pass = {.active = second_active},
                          no_pass = {.active = never}, hidden_pass = {.active = never};

FM_STILL_PASS(second, 2, 200, .pass = &second_pass, .latch = latch_second);
FM_STILL_PASS(first, 1, 100, .pass = &first_pass, .latch = latch_first);
FM_STILL_PASS(off, 3, 150, .pass = &no_pass, .latch = latch_off);
static const FM_StillFeature hidden = {
    .pass = &hidden_pass, .owner = FM_STILL_TEST_HIDDEN_OWNER, .order = 50, .hidden = FM_StillTestHidden, .latch = latch_off,
};

int main(void)
{
    FM_StillChain *chain = FM_StillTestStart((FM_StillTestOptions){.band_rows = 1});
    assert(FM_StillEnroll(chain, FM_STILL_DECLARED(second)) == FM_STILL_REGISTERED);
    assert(FM_StillEnroll(chain, FM_STILL_DECLARED(first)) == FM_STILL_REGISTERED);
    assert(FM_StillEnroll(chain, FM_STILL_DECLARED(off)) == FM_STILL_REGISTERED);
    assert(FM_StillEnroll(chain, &hidden) == FM_STILL_REGISTERED);
    assert(FM_StillEnroll(chain, FM_STILL_DECLARED(first)) == FM_STILL_DUPLICATE);
    const FM_StillShot shot = {.origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG};
    const FM_StillDescription description = {
        .width = FM_STILL_TEST_WIDTH, .height = FM_STILL_TEST_HEIGHT,
        .saved = {0, 0, FM_STILL_TEST_WIDTH, FM_STILL_TEST_HEIGHT}, .saved_scale_q12 = 4096,
        .kept = {0, 0, FM_STILL_TEST_WIDTH, FM_STILL_TEST_HEIGHT},
    };
    FM_StillReceipt receipt = {0};
    assert(FM_StillTestOffer(&receipt, &shot, &description) == FM_STILL_UNCHANGED);
    assert(!strcmp(events, "anbAB"));
    assert(!FM_StillTestObserve().opened_views);
    return 0;
}
