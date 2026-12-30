/* Which stock requests take the saved ratio on X-E5. */
#include "fm_xp5_aspect_geometry.h"
#include "request.h"

#include <assert.h>

enum { R32 = FM_STOCK_ASPECT_3_2, R169 = FM_STOCK_ASPECT_16_9,
       XPAN = FM_STOCK_ASPECT_65_24, R76 = FM_STOCK_ASPECT_7_6, R54 = FM_STOCK_ASPECT_5_4 };

static bool ask(uint32_t requested, uint32_t saved_code, bool added, bool list, bool own,
                bool movie, bool *pending)
{
    const struct FM_AspectRequest request = {.requested = requested, .saved_code = saved_code,
        .saved_added = added, .list = list, .own = own, .movie = movie};
    return FM_Aspect_useSaved(&request, pending);
}

/* The IMAGE SIZE list, as stock_aspect.c drives these functions. `active` is the
 * code in use and `saved` the ratio index on the SD card. */
enum { I235 = 1, I32, I65, I54 };
struct camera { uint32_t active; int saved; struct FM_AspectHold hold; int row; };

/* A list request: returns whether the SD card's added ratio is used. */
static bool list_asks(struct camera *camera, uint32_t code, int ratio)
{
    bool pending = false;
    bool pick = FM_Aspect_isPick(true, code, camera->active);
    if (pick) {
        camera->hold = (struct FM_AspectHold){true, code};
        camera->row = ratio;
    }
    const struct FM_AspectRequest request = {.requested = code, .saved_code = XPAN,
        .saved_added = camera->saved == I235, .list = pick,
        .held = FM_Aspect_holds(&camera->hold, code)};
    bool used = FM_Aspect_useSaved(&request, &pending);
    camera->active = code;
    return used;
}

/* Stock's own requests, such as the reapply after DISP/BACK. */
static bool stock_asks(struct camera *camera, uint32_t code)
{
    bool pending = false;
    const struct FM_AspectRequest request = {.requested = code, .saved_code = XPAN,
        .saved_added = camera->saved == I235, .held = FM_Aspect_holds(&camera->hold, code)};
    bool used = FM_Aspect_useSaved(&request, &pending);
    camera->active = code;
    return used;
}

static void leave(struct camera *camera, bool confirmed)
{
    if (FM_Aspect_release(&camera->hold, confirmed) && camera->row >= 0)
        camera->saved = camera->row;
}

static void lists(void)
{
    struct camera camera = {XPAN, I235, {0}, 0};
    /* Opening applies the code in use: not a pick, 2.35:1 keeps its sizes. */
    assert(list_asks(&camera, XPAN, I65) && !camera.hold.held);
    leave(&camera, true);
    assert(camera.saved == I235);
    /* Highlight 3:2, DISP/BACK: dropped before stock reapplies the old code. */
    assert(!list_asks(&camera, R32, I32) && camera.saved == I235);
    leave(&camera, false);
    assert(camera.saved == I235 && stock_asks(&camera, XPAN));
    /* Highlight 3:2, OK. */
    assert(!list_asks(&camera, R32, I32));
    leave(&camera, true);
    assert(camera.saved == I32 && !camera.hold.held);
    /* Away and back to 65:24 picks 65:24; stock's requests for it while the
     * list is open use the held ratio. */
    camera = (struct camera){XPAN, I235, {0}, 0};
    assert(!list_asks(&camera, R32, I32));
    assert(!list_asks(&camera, XPAN, I65));
    assert(!stock_asks(&camera, XPAN) && camera.saved == I235);
    assert(!FM_Aspect_showsSaved(XPAN, false, FM_Aspect_holds(&camera.hold, XPAN), true, XPAN));
    /* Opening the list again on the held code keeps the hold. */
    assert(!list_asks(&camera, XPAN, I65) && camera.hold.held);
    leave(&camera, true);
    assert(camera.saved == I65);
    /* A recalled 3:2 with 65:24 saved: opening and leaving changes nothing. */
    camera = (struct camera){R32, I65, {0}, 0};
    assert(!list_asks(&camera, R32, I32) && !camera.hold.held);
    leave(&camera, true);
    assert(camera.saved == I65);
    /* A ratio outside the mod's catalog is held but never saved. */
    camera = (struct camera){XPAN, I235, {0}, 0};
    assert(!list_asks(&camera, R54, -1));
    leave(&camera, true);
    assert(camera.saved == I235);
}

int main(void)
{
    bool pending = false;
    /* The mod's own apply asks 3:2 for an added ratio. */
    assert(ask(R32, XPAN, true, false, true, false, &pending));
    /* Stock's apply does not: a custom setting saved as 3:2 stays 3:2. */
    assert(!ask(R32, XPAN, true, false, false, false, &pending));
    assert(!FM_Aspect_showsSaved(R32, false, false, true, XPAN));
    /* Stock's list is the user's pick. */
    assert(!ask(R32, XPAN, true, true, false, false, &pending));
    assert(!ask(XPAN, XPAN, true, true, false, false, &pending));
    /* A saved ratio stock offers never changes a request. */
    assert(!ask(R32, 0, false, false, true, false, &pending));

    /* Applied in movie mode: stock's movie requests leave the flag alone. */
    pending = true;
    assert(!ask(R169, XPAN, true, false, false, true, &pending) && pending);
    assert(!ask(R32, XPAN, true, false, false, true, &pending) && pending);
    assert(FM_Aspect_showsSaved(R32, pending, false, true, XPAN));
    /* Stills then ask 3:2: that takes the saved ratio. */
    assert(ask(R32, XPAN, true, false, false, false, &pending) && pending);
    /* Stills asking another code, or a list pick, clear the flag. */
    assert(!ask(R169, XPAN, true, false, false, false, &pending) && !pending);
    assert(!ask(R32, XPAN, true, false, false, false, &pending));
    pending = true;
    assert(!ask(R32, XPAN, true, true, false, false, &pending) && !pending);
    pending = true;
    assert(!ask(R32, XPAN, true, true, false, true, &pending) && !pending);

    /* A borrowed code asked by stock takes the saved ratio when that code carries it... */
    assert(ask(XPAN, XPAN, true, false, false, false, &pending));
    assert(ask(R76, R76, true, false, false, false, &pending));
    /* ...and not one carried in the other code. */
    assert(!ask(XPAN, R76, true, false, false, false, &pending));
    assert(!ask(R76, XPAN, true, false, false, false, &pending));
    assert(FM_Aspect_showsSaved(XPAN, false, false, true, XPAN));
    assert(!FM_Aspect_showsSaved(XPAN, false, false, true, R76));
    assert(!FM_Aspect_showsSaved(XPAN, false, false, false, 0));
    assert(!FM_Aspect_showsSaved(R169, true, false, true, XPAN));
    lists();
    /* A start: stock is in 3:2, the added ratio is applied. */
    assert(FM_Aspect_reapplyAtStart(R32, true, false));
    assert(!FM_Aspect_reapplyAtStart(R32, false, false));
    /* Flash held 65:24 or 7:6, applied before the sizes were filled: whatever
     * is saved is applied again, 3:2 included. */
    assert(FM_Aspect_reapplyAtStart(XPAN, true, false));
    assert(FM_Aspect_reapplyAtStart(XPAN, false, false));
    assert(FM_Aspect_reapplyAtStart(R76, false, false));
    /* A recalled 3:2 or another stock ratio stays; so does movie mode. */
    assert(!FM_Aspect_reapplyAtStart(R169, true, false));
    assert(FM_Aspect_reapplyAtStart(R32, true, true));
    assert(!FM_Aspect_reapplyAtStart(XPAN, true, true));
    assert(!FM_Aspect_reapplyAtStart(XPAN, false, true));

    /* Hidden: only the codes stock never offers change, and not in movie mode. */
    assert(FM_Aspect_hiddenCode(XPAN) == R32 && FM_Aspect_hiddenCode(R76) == R32);
    assert(FM_Aspect_hiddenCode(R32) == R32 && FM_Aspect_hiddenCode(R169) == R169);
    assert(FM_Aspect_hiddenApplies(XPAN, false) && FM_Aspect_hiddenApplies(R76, false));
    assert(!FM_Aspect_hiddenApplies(R169, false) && !FM_Aspect_hiddenApplies(XPAN, true));

    /* A movie-mode start with 65:24 in flash and 3:2 saved: stills take 3:2. */
    pending = true;
    assert(!ask(R169, R32, false, false, false, true, &pending) && pending);
    /* Stock asks more than once in its switch: each 65:24 takes 3:2. */
    assert(ask(XPAN, R32, false, false, false, false, &pending) && pending);
    assert(!ask(R32, R32, false, false, false, false, &pending) && pending);
    assert(ask(XPAN, R32, false, false, false, false, &pending) && pending);
    /* Stills holding a stock code keep it. */
    assert(!ask(R169, R32, false, false, false, false, &pending));
    /* The switch is over and the caller has cleared the flag: a recalled 65:24
     * stays. */
    pending = false;
    assert(!ask(XPAN, R32, false, false, false, false, &pending));
    return 0;
}
