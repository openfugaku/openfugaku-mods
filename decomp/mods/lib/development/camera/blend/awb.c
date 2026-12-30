#include "x70mod.h"
#include "fm_awb_blend.h"
#include "../../include/fm_development.h"

extern int FM_Development_requestedAwbPriority(void) __attribute__((weak));

/* Capture and live view have distinct workspaces. Keep the choice outside
 * the stock request, where the newer priority byte can overlap other fields.
 * Either core can develop a frame, so the choices are in uncached storage. */
enum { CAPTURE, LIVE, LANES };
X70_SHARED static struct {
    const void *request;
    int priority;
} frame[LANES];

void FM_Development_latch(const void *request, unsigned int lane, int wb)
{
    if (lane < LANES) {
        frame[lane].request = request;
        frame[lane].priority = wb == 0 && FM_Development_requestedAwbPriority
            ? FM_Development_requestedAwbPriority() : FM_AWB_AUTO;
    }
}

/* X-T30 II 2.04 blend profiles. Each row is two level boundaries and
 * their two endpoint weights. Stock owns projection and interpolation. */
static const unsigned char ambience[8][4] = {
    {120, 140, 19, 0}, {115, 140, 128, 0}, {115, 150, 128, 0}, {110, 150, 128, 0},
    {110, 140, 128, 0}, {100, 120, 128, 0}, {85, 117, 128, 0}, {80, 113, 128, 0},
};
static const unsigned char white[8][4] = {
    {120, 140, 19, 0}, {115, 140, 128, 0}, {115, 150, 128, 0}, {110, 150, 128, 0},
    {110, 140, 128, 64}, {100, 120, 128, 128}, {85, 117, 128, 128}, {80, 113, 128, 128},
};

int FM_Development_blend(const void *request, unsigned int lane, const unsigned char **rows,
                         unsigned short *positions, const unsigned char nodes[8])
{
    if (lane >= LANES || request != frame[lane].request)
        return 0;
    int priority = frame[lane].priority;
    if (priority != FM_AWB_WHITE && priority != FM_AWB_AMBIENCE)
        return 0;
    *rows = priority == FM_AWB_WHITE ? white[0] : ambience[0];
    for (unsigned int i = 0; i < 8; ++i)
        positions[i] = 2 * nodes[i];
    return 1;
}
