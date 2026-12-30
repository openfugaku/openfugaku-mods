#ifndef FM_FOCUS_XPP_UI_STATE_H
#define FM_FOCUS_XPP_UI_STATE_H

#ifndef XPP_SNAP_REC_IDLE_FIRST
#define XPP_SNAP_REC_IDLE_FIRST 4u
#endif
#ifndef XPP_SNAP_REC_AF_LOCKED
#define XPP_SNAP_REC_AF_LOCKED 7u
#endif

static inline int snap_rec_is_idle(unsigned int state)
{
    return state == XPP_SNAP_REC_IDLE_FIRST || state == XPP_SNAP_REC_IDLE_FIRST + 1;
}

/* Display task: stock's last drawing showed its MF distance scale on this
 * display. */
int FM_FocusXpp_mfElementShown(void);

#endif
