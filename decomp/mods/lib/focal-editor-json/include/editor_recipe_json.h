/* Shared lossless converter between packed v2 FM_EditorRecipe and generated
 * lib/settings settings_recipe_t / recipe.schema.json JSON.
 * Used by both focal-playback (per-image .JSN sidecars) and focal-editor
 * (FUJIMOD/CSETTING/<name>.JSN recipe bank). No camera calls; the only
 * state is the table of film names this card lacks. */
#ifndef FM_FOCAL_EDITOR_RECIPE_JSON_H
#define FM_FOCAL_EDITOR_RECIPE_JSON_H

#include <stdint.h>
#include "editor_recipe.h"
#include "x70_json.h"
#include "recipe.h"

/* A film name the card lacks gets an identity of its own from this range, so a recipe keeps the
 * name through the editor and back into the file instead of becoming 0 (Provia). The range meets
 * neither the films' identities (from 200) nor the LUT keys (from 0xf000). The identities hold
 * until the camera restarts and are never written to a file. FM_ED_FILM_UNRESOLVED means the
 * table is full: such a recipe converts neither way, so its file is left alone. */
enum {
    FM_ED_FILM_LOST_FIRST = 0xef00u,
    FM_ED_FILM_LOST_COUNT = 32u,
    FM_ED_FILM_UNRESOLVED = 0xffffu,
};
/* The film name an identity of that range stands for; 0 for any other identity. */
const char *FM_EditorRecipe_lostFilmName(unsigned int identity);

struct FM_EditorRecipeJsonLookup {
    /* Optional: resolves film_id >= 15 to human-readable name. */
    const char *(*film_name)(unsigned int key);
    /* Optional: resolves custom film name to film_id. Returns 0 if unknown. */
    unsigned int (*film_by_name)(const char *name);
    /* Optional: resolves FNV-1a LUT name hash to path/name string. */
    const char *(*lut_name)(uint32_t hash);
    /* Optional: resolves LUT path/name string to FNV-1a hash. Returns 0 if unknown. */
    uint32_t (*lut_hash)(const char *path);
};

/* FNV-1a 32-bit hash matching editor_values.c lut_hash(). */
uint32_t FM_EditorRecipe_hashName(const char *name);

/* Editor aspect ratio index (0..5) <-> human-readable string ("3:2".."65:24"). */
const char *FM_EditorRecipe_aspectName(unsigned int index);
unsigned int FM_EditorRecipe_aspectIndex(const char *name);

/* Converts packed v2 FM_EditorRecipe <-> generated settings_recipe_t.
 * Returns 1 on success, 0 on empty/unsupported recipe or a film it cannot keep. */
int FM_EditorRecipe_toSettingsRecipe(const struct FM_EditorRecipe *recipe,
                                     settings_recipe_t *out,
                                     const struct FM_EditorRecipeJsonLookup *lookup);
/* Puts an edited recipe into the document it came from. Fields the editor does not have (author,
 * shooting hints, borders, ...) stay, and so does the document's own value of a setting the editor
 * holds more coarsely (color temperature, ...) unless the edit changed that setting. 0 changes
 * nothing useful: *io is then not to be written. */
int FM_EditorRecipe_updateSettingsRecipe(const struct FM_EditorRecipe *recipe,
                                         settings_recipe_t *io,
                                         const struct FM_EditorRecipeJsonLookup *lookup);
int FM_EditorRecipe_fromSettingsRecipe(const settings_recipe_t *look,
                                       struct FM_EditorRecipe *out,
                                       const struct FM_EditorRecipeJsonLookup *lookup);

/* Formats a packed v2 FM_EditorRecipe as human-readable recipe.schema.json JSON
 * via the generated json_emit_settings_recipe emitter. Uses caller-provided
 * scratch storage so no 4.4 KB settings_recipe_t is placed on the stack.
 * Returns encoded byte length (> 0) on success, or -1 on error/overflow. */
int FM_EditorRecipe_formatJson(const struct FM_EditorRecipe *recipe,
                               const char *name,
                               char *out, unsigned int capacity,
                               const struct FM_EditorRecipeJsonLookup *lookup,
                               settings_recipe_t *scratch);

/* Parses recipe.schema.json JSON via json_parse_settings_recipe_with_len into
 * a packed v2 FM_EditorRecipe (and optional recipe name). Uses caller-provided
 * scratch storage so no 4.4 KB settings_recipe_t is placed on the stack.
 * Returns 1 on success, 0 on malformed/unsupported input. */
int FM_EditorRecipe_parseJson(const char *text, unsigned int length,
                              struct FM_EditorRecipe *out,
                              char *name_out, unsigned int name_cap,
                              const struct FM_EditorRecipeJsonLookup *lookup,
                              settings_recipe_t *scratch);

/* Optional global lookup callbacks used by callers that do not pass an explicit
 * lookup (e.g. image_sidecar.c when a host binds film/LUT resolvers). */
void FM_EditorRecipeJson_bindLookup(const struct FM_EditorRecipeJsonLookup *lookup);
const struct FM_EditorRecipeJsonLookup *FM_EditorRecipeJson_lookup(void);

#endif
