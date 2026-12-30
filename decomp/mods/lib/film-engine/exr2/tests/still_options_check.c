/* A film stage takes the still's look only in a capture's own call of stock's shared builder. The five callers
 * are every EXR II body's (test_still_callers.py). */
#include <assert.h>
#include <string.h>

#include "../include/fm_film_still_options.h"
#include "x70mod.h"

#define BUILDER "record_stage_submit_primary_request_helper_3"
static struct { const char *caller; void (*handler)(int, int); } hooks[8];
static unsigned int hooked;
static int still_look, builds, live_during_still;

void host_hook(const char *caller, const char *callee, void (*handler)(int, int))
{
    assert(!strcmp(callee, BUILDER) && hooked < 8);
    hooks[hooked].caller = caller;
    hooks[hooked++].handler = handler;
}

static void call(const char *caller, int options);

/* The look is taken before the builder runs, from the options it will read. */
static const void *look_of;
void FM_FilmExr2_takeStillLook(const void *options) { look_of = options; }

/* Stock's builder: the look is chosen while it runs. */
void record_stage_submit_primary_request_helper_3(int serialized, int options)
{
    (void)serialized;
    if (live_during_still) {
        /* Another task rebuilds live view while this still is developed. */
        live_during_still = 0;
        call("dcfu_import_scan_record", 0x2000);
        assert(!still_look);
    }
    if (FM_FilmExr2_developsStill((const void *)(long)options)) assert(look_of == (const void *)(long)options);
    ++builds;
    still_look = FM_FilmExr2_developsStill((const void *)(long)options);
}

static void call(const char *caller, int options)
{
    void (*handler)(int, int) = record_stage_submit_primary_request_helper_3;
    for (unsigned int i = 0; i != hooked; ++i)
        if (!strcmp(hooks[i].caller, caller)) handler = hooks[i].handler;
    handler(0x100, options);
}

int main(void)
{
    static const char *const captures[] = {"record_publish_scan_configuration", "record_stage_submit_primary_request",
                                           "record_stage_submit_secondary_request"};
    static const char *const live_view[] = {"dcfu_import_scan_record", "s53c_submit_scan_request"};
    assert(hooked == 3);
    for (unsigned int i = 0; i != 3; ++i) {
        builds = 0;
        call(captures[i], 0x1000);
        assert(still_look && builds == 1);
        assert(!FM_FilmExr2_developsStill((const void *)0x1000));     /* over with the call */
        for (unsigned int j = 0; j != 2; ++j) {
            call(live_view[j], 0x2000);
            assert(!still_look);
            call(live_view[j], 0x1000);                          /* even at an address a still used */
            assert(!still_look);
        }
        live_during_still = 1;
        call(captures[i], 0x1000);
        assert(still_look);
    }
    return 0;
}
