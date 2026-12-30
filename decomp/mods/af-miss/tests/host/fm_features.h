/* lib/features for the host test: AF MISS is shown. */
#ifndef FM_FEATURES_H
#define FM_FEATURES_H
#define FM_FEATURE_HIDDEN() 0
#define FM_FEATURE(label) _Static_assert(sizeof label > 1, "a feature has a name")
#endif
