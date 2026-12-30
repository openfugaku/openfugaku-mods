/* Which of stock's still aspect requests take the added ratio saved on the SD card.
 * Pure: no firmware address, no I/O. */
#ifndef FM_ASPECT_REQUEST_H
#define FM_ASPECT_REQUEST_H

#include <stdbool.h>
#include <stdint.h>

/* A row picked in an IMAGE SIZE list the user has not yet left. */
struct FM_AspectHold {
    bool held;
    uint32_t code;          /* stock code of the highlighted row */
};

struct FM_AspectRequest {
    uint32_t requested;     /* stock aspect code */
    uint32_t saved_code;    /* code that carries the saved ratio, added or offered */
    bool saved_added;       /* the saved ratio is one stock does not offer */
    bool list;              /* the user picked a row in stock's own list */
    bool held;              /* that code is highlighted in an open list */
    bool own;               /* the mod is applying the saved ratio */
    bool movie;             /* the camera is in movie mode */
};

/* Whether a request from stock's list is a pick. Stock also applies the code in
 * use when a list opens. */
bool FM_Aspect_isPick(bool from_list, uint32_t requested, uint32_t active);

/* Whether code is highlighted in an open list: it then means stock's ratio. */
bool FM_Aspect_holds(const struct FM_AspectHold *hold, uint32_t code);

/* The list is being left. Returns whether the held row is the selection now. */
bool FM_Aspect_release(struct FM_AspectHold *hold, bool confirmed);

/* Whether the saved selection is applied again once it has been read at a
 * start: for an added ratio while stock is in 3:2, and for any selection in
 * stills while stock holds a borrowed code, which it applied from flash before
 * the sizes were filled. */
bool FM_Aspect_reapplyAtStart(uint32_t active, bool saved_added, bool movie);

/* The code stock gets while the feature is hidden: it never offers 65:24 or
 * 7:6, so either becomes 3:2. */
uint32_t FM_Aspect_hiddenCode(uint32_t code);

/* Whether hiding the feature applies another code at once. Movie mode waits for
 * stills: an apply there writes the movie setting. */
bool FM_Aspect_hiddenApplies(uint32_t active, bool movie);

/* Whether the request takes the saved ratio, under saved_code. `pending` is set
 * while the saved selection has not reached stills from movie mode; an offered
 * one then replaces only a borrowed code. Stock asks for the stills code more
 * than once while it switches, so for an offered ratio the caller clears
 * `pending` after the switch. */
bool FM_Aspect_useSaved(const struct FM_AspectRequest *request, bool *pending);

/* Whether the code in use stands for the saved ratio. */
bool FM_Aspect_showsSaved(uint32_t active, bool pending, bool held, bool saved_added,
                         uint32_t saved_code);

#endif
