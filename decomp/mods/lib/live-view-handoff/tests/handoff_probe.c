#include "xpp_live_view_handoff.h"

int xpp_live_view_handoff(unsigned int *args);

#if PROBE_PRESENTER
int xpp_live_view_present(unsigned int *args)
{
    if (!args[0])
        return 0;
    args[1] = args[2];
    return 1;
}
#endif

#if PROBE_OBSERVER
static void probe_observe(const struct FM_XppLiveViewObserved *event)
{
    unsigned int *args = event->args;
    int presented = event->presented;
    /* Seeing the replacement proves the observer runs after the presenter;
     * writing a word the painter does not touch keeps its stamp separate. */
    args[4] = presented ? (args[1] == args[2] ? 32 : 31) : (args[1] == args[2] ? 22 : 21);
}
FM_ON(FM_XppLiveViewObserved, probe_observe);
#endif

#if PROBE_PAINTER
void xpp_live_view_paint(unsigned int *args, int presented,
                         const struct FM_XppLiveViewPaintRoute *paint)
{
    (void)paint;
    /* Seeing the replacement when ownership is passed proves call order. */
    args[3] = presented ? 2 + (args[1] != args[2]) : 1;
}
#endif

int probe_handoff(unsigned int *args)
{
    return xpp_live_view_handoff(args);
}
