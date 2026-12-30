/* Saved settings fields over the bounded JSON reader and writer. */
#ifndef FM_JSON_CHOICES_H
#define FM_JSON_CHOICES_H
#include "fm_json.h"

/* Match a decoded string token against a name of at most 127 bytes.
 * Missing and non-string tokens never match. */
int FM_JsonTokenEquals(const struct x70_json *, int token, const char *name);
/* A JSON boolean is 1 or 0. Missing and non-boolean tokens return -22. */
int FM_JsonBoolean(const struct x70_json *, int token);
/* Start first at 1. Each member quotes both strings and separates itself
 * from any preceding member of the same object. Both names must fit the
 * 127-byte limit used by FM_JsonStringEquals. */
void FM_JsonWriteStringMember(struct x70_json_writer *, const char *key, const char *value, int *first);
/* A flat object of named choices. The array defines save order. Each field
 * has count names and optionally count older spellings, indexed identically.
 * Missing fields use their initial index. A read fills caller-owned scratch
 * values. Publish them only after the entire object has passed validation. */
struct FM_JsonChoice {
    const char *key;
    const char *const *names;
    unsigned short count, initial;
    const char *const *aliases;
};
int FM_JsonReadChoices(const struct x70_json *, const struct FM_JsonChoice *, int count, int *values);
int FM_JsonWriteChoices(struct x70_json_writer *, const struct FM_JsonChoice *, int count, const int *values);
#endif
