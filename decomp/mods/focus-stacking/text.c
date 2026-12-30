/* The words of the FOCUS STACKING band. */
#include "x70_settings.h" /* X70_SHARED */
#include "focus_stacking.h"

/* The title and the bar's steps last drawn, for USB readback. */
X70_SHARED char FocusStacking_title[32];
X70_SHARED volatile unsigned int FocusStacking_barSteps;

/* Writes `number` at `at`; returns the end. */
static char *decimal(char *at, unsigned int number)
{
    char digits[10];
    unsigned int count = 0;
    do digits[count++] = (char)('0' + number % 10u); while (number /= 10u);
    while (count) *at++ = digits[--count];
    return at;
}

static char *put(char *at, const char *text)
{
    while (*text) *at++ = *text++;
    return at;
}

char *FocusStacking_text(char *at, const struct FocusStacking_Progress *now)
{
    switch (now->message) {
    case FocusStacking_Message_MOVED: return put(at, "CAMERA MOVED");
    case FocusStacking_Message_NOT_SAVED: return put(at, "STACK NOT SAVED");
    case FocusStacking_Message_SKIPPED:
        at = decimal(at, now->skipped);
        return put(at, now->skipped == 1u ? " FRAME SKIPPED" : " FRAMES SKIPPED");
    case FocusStacking_Message_NONE: break;
    }
    at = put(at, "FOCUS STACKING");
    if (now->total) {
        *at++ = ' ';
        at = decimal(at, now->done);
        *at++ = '/';
        at = decimal(at, now->total);
    }
    return at;
}

unsigned int FocusStacking_steps(const struct FocusStacking_Progress *now, unsigned int *of)
{
    *of = now->message == FocusStacking_Message_NONE && now->total > 1u ? (now->total - 1u) * FOCUS_STACKING_SHOT_PARTS : 0u;
    return *of ? (now->done - 1u) * FOCUS_STACKING_SHOT_PARTS + now->part : 0u;
}
