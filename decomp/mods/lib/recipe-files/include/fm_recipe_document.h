/* A recipe file's JSON (lib/settings' recipe schema). The values a camera uses
 * are those of the shared base with the "overrides" layer of its processor
 * over them; `processor` is that layer's name (X70_SETTINGS_PROCESSOR). One document is worked on at a time: the resolved text stays in place
 * until the next call. */
#ifndef FM_RECIPE_DOCUMENT_H
#define FM_RECIPE_DOCUMENT_H

#include <stdbool.h>
#include "fm_recipe_names.h"
#include "fm_settings_recipe_file.h"

/* Every call answers 0 or a length, -16 while another owner uses the JSON
 * workspace (ask again), and -22 for a file that is not a recipe. */

/* Which files are refused for what this camera does not read. */
enum FM_RecipeStrictness {
    FM_RECIPE_KNOWN_FIELDS,         /* a field the schema lacks, in any layer, refuses the file */
    FM_RECIPE_ANY_FIELDS,           /* it is left out */
};

/* The text as this processor reads it, into FM_RecipeDocument_text. */
int FM_RecipeDocument_resolve(const char *processor, const char *text, int length);
/* The values of the resolved text of that length. */
int FM_RecipeDocument_decode(int length, enum FM_RecipeStrictness, settings_recipe_t *values);
/* The file as it is written, every processor's layer checked against the
 * schema: 1 with an "overrides" object, 0 without. `values` is workspace. */
int FM_RecipeDocument_check(const char *text, int length, settings_recipe_t *values);
/* The values of a file, checked first when only known fields are taken; the answer is the resolved length. */
int FM_RecipeDocument_read(const char *processor, const char *text, int length, enum FM_RecipeStrictness,
                           settings_recipe_t *values);
/* The shared base without this processor's layer, resolved the same way. */
int FM_RecipeDocument_inherited(const char *processor, const char *text, int length);
#define FM_RECIPE_DOCUMENT_CAPACITY (FM_RECIPE_FILE_BYTES + 4)
char *FM_RecipeDocument_text(void);

/* shooting.iso as a number: the speed, -1 to -3 for AUTO1 to AUTO3, 0 for none; and back, UNSET for another number. */
int FM_RecipeIso_value(settings_recipe_shooting_iso_t);
settings_recipe_shooting_iso_t FM_RecipeIso_choice(int value);

/* What a list shows of a file, without checking its values. */
struct FM_RecipeSummary {
    char name[FM_RECIPE_NAME], film[FM_RECIPE_NAME];    /* empty when the file has none */
    char author[FM_RECIPE_NAME];    /* empty also when it is no name */
    bool protected;                 /* the file's write guard */
    bool original;                  /* credited (source_url), and not made from another recipe */
};
int FM_RecipeDocument_summary(const char *processor, const char *text, int length, struct FM_RecipeSummary *);

/* Replace one field in the layer this processor reads, and leave every other
 * byte's meaning alone. The answer is the new length. */
int FM_RecipeDocument_setName(const char *processor, const char *text, const char *name, char *out, int capacity);
int FM_RecipeDocument_setProtected(const char *processor, const char *text, bool protected, char *out, int capacity);

#endif
