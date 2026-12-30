/* The films an editor copies a group from (fm_film_sources.h). */
#include "film_sims.h"
#include "fm_film_built_ins.h"
#include "fm_film_edit.h"
#include "fm_film_sources.h"

int FM_FilmSources_count(void)
{
    return FILM_SOURCE_COUNT + (int)FM_filmBuiltIns.count;
}

const struct film_recipe *FM_FilmSources_recipe(int source)
{
    if (source >= 0 && source < FILM_SOURCE_COUNT)
        return &film_sources[source];
    if (source >= FILM_SOURCE_COUNT && source < FM_FilmSources_count())
        return &FM_filmBuiltIns.films[source - FILM_SOURCE_COUNT].recipe;
    return 0;
}

/* The built-in source whose group this recipe matches, or -1 if edited.
 * Several films can share a group (the neutral luma bands of Classic Neg.
 * equal Monochrome's); the one matching most of the recipe's groups wins,
 * then the first. */
int FM_FilmSources_ofGroup(const struct film_recipe *recipe, int group)
{
    int i, g, best = -1, best_score = -1, count = FM_FilmSources_count();
    for (i = 0; i < count; i++) {
        const struct film_recipe *source = FM_FilmSources_recipe(i);
        int score = 0;
        if (!FM_FilmEdit_sameGroup(recipe, source, group))
            continue;
        for (g = 0; g < FM_FILM_GROUPS; g++)
            score += FM_FilmEdit_sameGroup(recipe, source, g);
        if (score > best_score) { best = i; best_score = score; }
    }
    return best;
}
