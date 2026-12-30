#ifndef FM_STILL_FEATURE_H
#define FM_STILL_FEATURE_H

#include "fm_still_passes.h"
#include "fm_still_drawn.h"

struct FM_PictureEffectsFinish;

/* A feature's pass, declared once in its source. The build links it into the
 * chain of every generation that has one. */
typedef struct FM_StillFeature {
    const FM_StillPass *pass;
    uint32_t owner;                      /* the feature's key */
    uint32_t order;                      /* look policy: fm_look_order.h */
    int (*hidden)(unsigned int owner);   /* set by FM_STILL_PASS */
    /* The feature's settings for this picture, NULL to leave it alone. Every
     * pass is latched before any pass is asked whether it is active. The
     * answer stays valid and unchanged until the picture is done. */
    const void *(*latch)(const FM_StillShot *);
    /* Optional. The settings when a RAW CONVERSION is submitted, where the
     * provider can fix them that early: latch is then not asked again. */
    const void *(*submitted)(void);
    /* Optional. The look for a photo combined from a series, NULL for none.
     * A pass that has this leaves the photos of a series alone. */
    const void *(*combined)(const struct FM_PictureEffectsFinish *photo);
    /* Optional tables the pass builds from its settings. The provider lends
     * 64-byte aligned storage before latching and takes it back (NULL) after
     * the last pass. A pass whose storage is denied is skipped. */
    uint32_t table_bytes;
    void (*lend_tables)(void *);
    /* Optional, on the UI task between pictures: nonzero while the current
     * settings can want this pass, so storage kept for it can be returned. */
    int (*wanted)(void);
    uint32_t storage;                    /* provider storage classes, 0 for most passes */
} FM_StillFeature;

/* Declare a pass:
 *     FM_STILL_PASS(leaks, FM_FEATURE_KEY, FM_LOOK_LEAK, .pass = &pass, .latch = latch);
 * The order is one of fm_look_order.h's. */
#define FM_STILL_PASS(name, feature, key, ...) \
    static const FM_StillFeature fm_still_feature_##name = { \
        .owner = (feature), .order = (key), .hidden = FM_STILL_OWNER_HIDDEN, __VA_ARGS__ }; \
    FM_STILL_PASS_LINK(name, key)

/* The same for a pass that is no feature of its own and has no row to hide it: a test's. */
#define FM_STILL_UNLISTED_PASS(name, number, ...) \
    static const FM_StillFeature fm_still_feature_##name = { \
        .owner = (number), .order = (number), __VA_ARGS__ }; \
    FM_STILL_PASS_LINK(name, number)

FM_StillRegistration FM_StillEnroll(FM_StillChain *, const FM_StillFeature *);

/* Include this header before any function: it sets the register rules the
 * selected generation's capture task needs for the pass code that follows.
 * FM_STILL_PASS_LINK: how the generation finds the declaration.
 * FM_STILL_OWNER_HIDDEN: its answer to whether a feature is hidden.
 * FM_STILL_BURST_EFFECTS: 1 when it has the time to draw effects on the
 * frames of continuous drive. */
#ifndef FM_STILL_LINK_H
#include "target/fm_still_link.h"
#endif

/* Whether this camera has the time to draw an effect on this picture: on some,
 * the frames of continuous drive go without. A latch asks. */
static inline bool FM_StillInTime(const FM_StillShot *shot)
{
    return FM_STILL_BURST_EFFECTS || shot->drive == FM_STILL_SINGLE;
}

#endif
