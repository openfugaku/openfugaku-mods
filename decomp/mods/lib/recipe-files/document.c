#include <string.h>
#include "fm_json.h"
#include "x70_json.h"
#include "fm_recipe_document.h"

static char resolved[FM_RECIPE_DOCUMENT_CAPACITY] X70_JSON_FILE_BUFFER(recipe_resolved);

char *FM_RecipeDocument_text(void) { return resolved; }

static int decode(const char *text, int length, void *values)
{
    return json_parse_settings_recipe_with_len(text, (size_t)length, values) ? -22 : 0;
}

/* The layers' values go into the caller's own copy, which is filled last. */
static settings_recipe_t *layer;
static int decode_layer(const char *text, int length) { return decode(text, length, layer); }

int FM_RecipeDocument_check(const char *text, int length, settings_recipe_t *values)
{
    if (!text || length <= 0 || length > FM_RECIPE_FILE_BYTES) return -22;
    layer = values;
    return x70_json_file_check(text, length, decode_layer);
}

static int resolve(const char *processor, const char *text, int length,
                   int (*into)(const char *, int, const char *, char *, int))
{
    int n;
    if (!text || length <= 0 || length > FM_RECIPE_FILE_BYTES) return -22;
    n = into(text, length, processor, resolved, (int)sizeof resolved);
    return n == -16 || n > 0 ? n : -22;
}
int FM_RecipeDocument_resolve(const char *processor, const char *text, int length)
{ return resolve(processor, text, length, x70_json_resolve); }
int FM_RecipeDocument_inherited(const char *processor, const char *text, int length)
{ return resolve(processor, text, length, x70_json_inherited); }

int FM_RecipeDocument_decode(int length, enum FM_RecipeStrictness strictness, settings_recipe_t *values)
{
    if (!decode(resolved, length, values)) return 0;
    return strictness == FM_RECIPE_KNOWN_FIELDS ? -22 :
        x70_json_decode_fields(resolved, length, json_settings_recipe_field, decode, values);
}

int FM_RecipeDocument_read(const char *processor, const char *text, int length, enum FM_RecipeStrictness strictness,
                           settings_recipe_t *values)
{
    int n, status = strictness == FM_RECIPE_KNOWN_FIELDS ? FM_RecipeDocument_check(text, length, values) : 0;
    if (status < 0) return status;
    n = FM_RecipeDocument_resolve(processor, text, length);
    if (n < 0) return n;
    status = FM_RecipeDocument_decode(n, strictness, values);
    return status ? status : n;
}

enum { NAME, FILM, AUTHOR, PROTECTED, SOURCE, BASED_ON, REMIXED_BY, FIELDS };
static const char *const paths[FIELDS] = {
    "name", "film_simulation", "author", "protected", "source_url", "based_on", "remixed_by",
};
struct spans { int status[FIELDS], start[FIELDS], size[FIELDS]; };

static bool quoted(const struct spans *at, int field)
{
    return at->status[field] == 1 && resolved[at->start[field] - 1] == '"';
}
static bool named(const struct spans *at, int field) { return quoted(at, field) && at->size[field] > 0; }
/* 0 when the field is absent or was copied. */
static int copy(const struct spans *at, int field, char *out)
{
    if (at->status[field] == 0) return 0;
    return quoted(at, field) &&
        FM_JsonDecodeString(resolved + at->start[field], at->size[field], out, FM_RECIPE_NAME) >= 0 ? 0 : -22;
}

int FM_RecipeDocument_summary(const char *processor, const char *text, int length, struct FM_RecipeSummary *out)
{
    struct spans at;
    int status, n = FM_RecipeDocument_resolve(processor, text, length);
    memset(out, 0, sizeof *out);
    if (n < 0) return n;
    status = x70_json_sections(resolved, n, paths, FIELDS, at.status, at.start, at.size);
    if (status) return status;
    if (copy(&at, NAME, out->name) || copy(&at, FILM, out->film)) return -22;
    if (copy(&at, AUTHOR, out->author)) out->author[0] = 0;
    out->original = named(&at, SOURCE) && !named(&at, BASED_ON) && !named(&at, REMIXED_BY);
    if (at.status[PROTECTED] == 1) {
        const char *value = resolved + at.start[PROTECTED];
        if (quoted(&at, PROTECTED) || *value == '{' || *value == '[' || at.size[PROTECTED] > 5) return -22;
        out->protected = at.size[PROTECTED] == 4 && !memcmp(value, "true", 4);
    }
    return 0;
}

static int emit_name(struct x70_json_writer *writer, void *name)
{
    x70_json_quote(writer, name, FM_RECIPE_NAME);
    return writer->error ? -28 : 0;
}
static int emit_protected(struct x70_json_writer *writer, void *protected)
{
    x70_json_text(writer, *(const bool *)protected ? "true" : "false");
    return writer->error ? -28 : 0;
}
int FM_RecipeDocument_setName(const char *processor, const char *text, const char *name, char *out, int capacity)
{
    return x70_json_edit_field(text, processor, "name", emit_name, (void *)name, out, capacity);
}
int FM_RecipeDocument_setProtected(const char *processor, const char *text, bool protected, char *out, int capacity)
{
    return x70_json_edit_field(text, processor, "protected", emit_protected, &protected, out, capacity);
}
