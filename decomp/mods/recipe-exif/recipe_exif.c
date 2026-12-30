/* RECIPE IN EXIF: the recipe a picture was shot with, as the EXIF UserComment
 * of the saved JPEG and of the preview a RAF embeds. The comment is formed
 * while the camera builds the header, from the settings in use then. */
#include "comment.h"
#include "fm_action_declare.h"
#include "fm_features.h"
#include "fm_fujimod_page.h"
#include "fm_menu_declare.h"
#include "fm_recipe_in_use.h"
#include "fm_settings_recipe_exif.h"
#include "fm_user_comment.h"
#include "x70_settings.h"

FM_FEATURE("RECIPE IN EXIF");

volatile int recipe_exif_enabled = 1;

/* OFF and a hidden RECIPE IN EXIF write no comment, as stock. */
static void write_recipe(const struct FM_UserCommentQuery *comment)
{
    struct FM_RecipeInUse recipe;
    if (!recipe_exif_enabled || FM_FEATURE_HIDDEN()) return;
    FM_RecipeInUse_read(&recipe);
    *comment->length = (unsigned int)recipe_exif_comment(comment->value, &recipe);
}
FM_ON(FM_UserCommentQuery, write_recipe);

static int decode(const char *text, int length)
{
    int enabled;
    if (!FM_RecipeExifDecode(text, length, &enabled)) return -22;
    recipe_exif_enabled = enabled;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    return FM_RecipeExifEncode(recipe_exif_enabled, writer);
}

static char buffer[64];
FM_NATIVE_SETTINGS_SECTION(recipe_exif_settings, WHEN_READY, "recipe_exif",
                           decode, encode, buffer, sizeof buffer, 0);

/* A body that cannot write the comment lists no row. */
enum FM_MenuStatus RecipeExif_status(void)
{
    return FM_PictureMetadata_writesUserComment() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

static const struct FM_ActionChoiceDeclaration choices[] = {{"ON", 1}, {"OFF", 0}};
FM_ACTION(recipe_exif, .label = "RECIPE IN EXIF", .value = &recipe_exif_enabled,
          FM_CHOICES(choices), .settings = &recipe_exif_settings, .assign = FM_ASSIGN_WORDED);
FM_MENU(recipe_exif, VALUE(recipe_exif, STATUS(RecipeExif_status)));
#if defined(A7_CARD_TARGET)
FM_MENU_ATTACH(recipe_exif, IN(shooting));
#else
/* ORDER 4 is the row's old key on the FUJIMOD page. */
FM_MENU_ATTACH(recipe_exif, IN(fujimod_page), ORDER(4));
#endif
