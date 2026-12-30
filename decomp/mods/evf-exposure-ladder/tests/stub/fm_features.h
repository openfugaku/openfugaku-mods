/* Host-check stand-in for lib/features: the check sets whether the feature is hidden. */
#ifndef FM_FEATURES_H
#define FM_FEATURES_H
extern int check_feature_hidden;
#define FM_FEATURE(row_label) static const char *const check_feature_label __attribute__((used)) = row_label
#define FM_FEATURE_HIDDEN() (check_feature_hidden)
#endif
