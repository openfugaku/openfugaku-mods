/* The feature list of an image without lib/features: no feature.
 *
 * The app lists the SHOW/HIDE rows of the image's features (features.c) but
 * does not link lib/features itself: a feature mod does (instax SHARE,
 * TETHERED SHOOTING, ...). These are the answers of an image without one.
 * They are weak definitions, so lib/features' own replace all five at link
 * time when it is in the image; nothing is looked up while the camera runs,
 * and the app's sources hold no weak reference. */

__attribute__((weak)) unsigned int fm_features_count(void)
{
    return 0;
}

__attribute__((weak)) const char *fm_feature_label_at(unsigned int index)
{
    (void)index;
    return "";
}

__attribute__((weak)) int fm_feature_hidden_at(unsigned int index)
{
    (void)index;
    return 0;
}

__attribute__((weak)) int fm_feature_set_hidden_at(unsigned int index, int hidden)
{
    (void)index;
    (void)hidden;
    return 0;
}

__attribute__((weak)) void fm_features_start(void)
{
}
