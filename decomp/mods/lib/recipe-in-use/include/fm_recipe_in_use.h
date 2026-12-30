#ifndef FM_RECIPE_IN_USE_H
#define FM_RECIPE_IN_USE_H

#include "fm_event.h"
#include "fm_recipe_in_use_values.h"

/* The recipes mod fills `recipe`; without it every setting stays absent. */
struct FM_RecipeInUseQuery {
    struct FM_RecipeInUse *recipe;
};
FM_EVENT(FM_RecipeInUseQuery, FM_EVENT_TASK, "caller's task", 0, 0);

/* Read on the caller's task, one caller at a time: a body's recipes mod keeps
 * one workspace for it. Name and film stay valid until the recipe changes. */
void FM_RecipeInUse_read(struct FM_RecipeInUse *out);

/* The active recipe's name alone, NULL without one: cheap enough for a shot.
 * Only some bodies' recipes answer it. */
struct FM_RecipeNameQuery { const char **name; };
FM_EVENT(FM_RecipeNameQuery, FM_EVENT_TASK, "caller's task", 0, 0);
const char *FM_RecipeInUse_name(void);

#endif
