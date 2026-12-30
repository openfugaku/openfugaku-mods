#include "fm_xp5_aspect_geometry.h"
#include "request.h"

/* 65:24 and 7:6 are the codes added ratios borrow. */
static bool borrowed(uint32_t code)
{
    return code == FM_STOCK_ASPECT_65_24 || code == FM_STOCK_ASPECT_7_6;
}

bool FM_Aspect_isPick(bool from_list, uint32_t requested, uint32_t active)
{
    return from_list && requested != active;
}

bool FM_Aspect_holds(const struct FM_AspectHold *hold, uint32_t code)
{
    return hold->held && hold->code == code;
}

bool FM_Aspect_release(struct FM_AspectHold *hold, bool confirmed)
{
    bool take = hold->held && confirmed;
    hold->held = false;
    return take;
}

uint32_t FM_Aspect_hiddenCode(uint32_t code)
{
    return borrowed(code) ? FM_STOCK_ASPECT_3_2 : code;
}

bool FM_Aspect_hiddenApplies(uint32_t active, bool movie)
{
    return !movie && borrowed(active);
}

bool FM_Aspect_reapplyAtStart(uint32_t active, bool saved_added, bool movie)
{
    if (!movie && borrowed(active))
        return true;
    return saved_added && active == FM_STOCK_ASPECT_3_2;
}

bool FM_Aspect_useSaved(const struct FM_AspectRequest *request, bool *pending)
{
    bool waiting = *pending && !request->movie;
    /* A list pick replaces the ratio; stills taking another code have theirs. */
    if (request->list ||
        (request->saved_added && !request->movie && request->requested != FM_STOCK_ASPECT_3_2))
        *pending = false;
    if (request->list || request->held)
        return false;
    if (!request->saved_added)
        return waiting && borrowed(request->requested);
    if (borrowed(request->requested))
        return request->requested == request->saved_code;
    /* Stock asks for 3:2 in place of an added ratio only where it never held
     * it: a custom setting saved as 3:2 stays 3:2. */
    return request->requested == FM_STOCK_ASPECT_3_2 && (request->own || waiting);
}

bool FM_Aspect_showsSaved(uint32_t active, bool pending, bool held, bool saved_added,
                         uint32_t saved_code)
{
    if (held || !saved_added)
        return false;
    if (active == FM_STOCK_ASPECT_3_2)
        return pending;
    return borrowed(active) && active == saved_code;
}
