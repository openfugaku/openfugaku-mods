/* A look being edited, over the film in live view's own matrix and tone stages. */
#include "fm_event.h"
#include "film_xt20.h"
#include "fm_film_recipe.h"
#include "../include/fm_film_isp_snapshot.h"
#include "../include/fm_film_xpp_private.h"

/* The profile live view builds from. A photo's is another. */
extern const unsigned char live_color_profile[];

static const struct FM_FilmGrade *live_grade;

static void grade_asked(const struct FM_FilmLiveGradeAsked *asked)
{
    const struct FM_FilmGrade *grade = asked->grade;
    *asked->shown = true;
    if (grade && !grade->curves && !grade->mixed) grade = 0;
    if (grade == live_grade) return;
    __atomic_store_n(&live_grade, grade, __ATOMIC_RELEASE);
    FM_FilmXpp_rebuildLive();
}
FM_ON(FM_FilmLiveGradeAsked, grade_asked);

bool FM_FilmXpp_isLiveProfile(const unsigned char *profile)
{
    return profile == live_color_profile;
}

const struct FM_FilmGrade *FM_FilmXpp_liveGrade(const unsigned char *profile)
{
    int with_recipe = 0;
    if (!FM_FilmXpp_isLiveProfile(profile))
        return 0;
    if (FM_FilmIsp_editorOverride(&with_recipe) && !with_recipe)
        return 0;
    return __atomic_load_n(&live_grade, __ATOMIC_ACQUIRE);
}
