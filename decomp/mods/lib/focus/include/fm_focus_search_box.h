/* Focus service extension: where stock's subject selection may pick up a subject. */
#ifndef FM_FOCUS_SEARCH_BOX_H
#define FM_FOCUS_SEARCH_BOX_H

/* Keep the search inside the AF box: a subject is picked up only inside the AF box, and one already
 * being tracked is kept when it leaves the box. Returns 0. */
int FM_FocusSearchBox_start(void);

#endif
