#ifndef FM_FOCUS_PHASE_LIMITS_H
#define FM_FOCUS_PHASE_LIMITS_H
#include <stdbool.h>
#include <stdint.h>

/* Where autofocus may use its phase detection pixels, and how it makes one
 * position from the points of a zone. */

enum FM_FocusPhaseLimit {
    /* The largest F-number phase detection may run at, times 10. */
    FM_FOCUS_PHASE_APERTURE,
    /* The darkest scene it may run in, in continuous AF: quarters of a stop, less is darker. */
    FM_FOCUS_PHASE_CONTINUOUS_LIGHT,
    /* The same during a half press in continuous AF. */
    FM_FOCUS_PHASE_HALF_PRESS_LIGHT,
    /* How often one press in single AF may read, move and read again before the contrast search, 1 to 7. */
    FM_FOCUS_PHASE_READINGS,
    /* How far off focus the last of those readings may be to end the press, in stock's units. */
    FM_FOCUS_PHASE_LAST_WINDOW
};

/* The phase results of one request in continuous AF. */
struct FM_FocusPhasePoints {
    short *positions;       /* one per good result, in focus units; the callee may reorder them */
    int count;              /* good results, at least 1 */
    int points;             /* points the request asked for */
    bool single_area;       /* the points of one AF area, not of a zone */
};

/* What a feature may replace; each member is optional. They run on the
 * camera's autofocus tasks at every request, so they neither wait nor save. */
struct FM_FocusPhase {
    /* The limit to use, given stock's. */
    int (*limit)(enum FM_FocusPhaseLimit limit, int stock);
    /* True with the position to focus at in *position; false keeps stock's
     * choice, which is already made. */
    bool (*choose)(const struct FM_FocusPhasePoints *points, int *position);
};

/* One feature at a time; 0 leaves every request to stock. */
void FM_Focus_setPhase(const struct FM_FocusPhase *phase);

/* The focus units that defocus the current request's lens by `amount`, in
 * stock's own defocus unit. For use inside choose. */
int FM_Focus_phaseDefocus(int amount);

#endif
