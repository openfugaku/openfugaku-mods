#ifndef FOCAL_TEST_EFFECT_SCENE_H
#define FOCAL_TEST_EFFECT_SCENE_H

#include "../../gl-renderer/tests/scene.h"
#include "focal_effects_filters.h"
#include "focal_effects_fades.h"

static inline void scene_effects(struct scene *scene)
{
    const int result = Focal_Effects_register();
    assert(result == 0);
    (void)result;
    (void)scene;
}

#endif
