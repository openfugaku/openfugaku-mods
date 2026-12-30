/* Host driver for test_xp4_exif.py: the X-Processor 4 UserComment part answered with a recipe's comment. */
#include "comment.h"
#include "fm_recipe_in_use.h"
#include "recipes_xp4.h"
#include "../../lib/picture-metadata/xp4/user-comment/user_comment.c"
#include "../../lib/picture-metadata/camera/source-comment/source_comment.c"


static const RecipesXp4_Recipe *settings;
static const char *loaded;
static int loaded_edited;

unsigned int RecipesXp4_readCurrent(RecipesXp4_Recipe *out)
{
    *out = *settings;
    return out->present;
}
int RecipesXp4_nameOfSettings(const RecipesXp4_Recipe *current, char name[RECIPES_XP4_NAME_MAX + 1], int *edited)
{
    int i;
    (void)current;
    if (!loaded) return 0;
    for (i = 0; i < RECIPES_XP4_NAME_MAX && loaded[i]; ++i) name[i] = loaded[i];
    name[i] = 0;
    *edited = loaded_edited;
    return 1;
}

static void write_recipe(const struct FM_UserCommentQuery *comment)
{
    struct FM_RecipeInUse recipe;
    FM_RecipeInUse_read(&recipe);
    *comment->length = (unsigned int)recipe_exif_comment(comment->value, &recipe);
}
FM_ON(FM_UserCommentQuery, write_recipe);

/* An ELF link has the event's bounds only with a subscriber. The film border asks this; the comment does not. */
static void no_name(const struct FM_RecipeNameQuery *query) { (void)query; }
FM_ON(FM_RecipeNameQuery, no_name);

unsigned int RecipeExifXp4_hostFill(unsigned char *src, const RecipesXp4_Recipe *current, const char *name, int edited)
{
    settings = current;
    loaded = name;
    loaded_edited = edited;
    FM_UserComment_fill(src, FM_USER_COMMENT_OFFSET);
    return FM_UserComment_lastLength;
}
unsigned int RecipeExifXp4_hostSlot(void) { return FM_USER_COMMENT_OFFSET; }
