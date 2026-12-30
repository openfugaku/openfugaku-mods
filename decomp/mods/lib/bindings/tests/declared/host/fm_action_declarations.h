/* Host stand-in: the build writes one row for each action a mod declares for a control. */
#ifndef DECLARED_HOST_FM_ACTION_DECLARATIONS_H
#define DECLARED_HOST_FM_ACTION_DECLARATIONS_H
#define FM_ACTION_snap 0x3000u
#define FM_ACTION_aspect 0x3001u
#define FM_ACTION_guide 0x3002u
#define FM_ACTION_absent 0x3003u
#define FM_ACTION_shown 0x3004u
#ifdef NO_CONTROL_ACTIONS
#define FM_MOD_CONTROL_ACTION_COUNT 0u
#define FM_MOD_CONTROL_ACTIONS(X)
#else
#define FM_MOD_CONTROL_ACTION_COUNT 5u
#define FM_MOD_CONTROL_ACTIONS(X) \
    X(snap, "snap_focus") \
    X(aspect, "aspect_ratio") \
    X(guide, "next_framing_guideline") \
    X(absent, "next_photometry") \
    X(shown, "shown_only")
#endif
#endif
