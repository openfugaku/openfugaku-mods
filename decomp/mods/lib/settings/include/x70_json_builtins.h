/* Runtime interface used by upstream JSON Schema to C generated parsers. */
#ifndef X70_JSON_BUILTINS_H
#define X70_JSON_BUILTINS_H
#include "x70_json.h"
#include <actions.generated.h>
#include <bindings.generated.h>
#include <stddef.h>
#include <string.h>
#define LOG_ERROR(...)
#define TRY_LOG_ERROR(position, ...) { if (!parse_state->inhibit_errors) x70_json_report(parse_state->current_key,position); }
typedef struct { const char *json_string, *current_key; jsmntok_t *tokens; unsigned int current_token, max_token_num; bool inhibit_errors; bool overlay; } parse_state_t;
#define CURRENT_STRING(s) ((s)->json_string+CURRENT_TOKEN(s).start)
#define CURRENT_STRING_LENGTH(s) (CURRENT_TOKEN(s).end-CURRENT_TOKEN(s).start)
#define CURRENT_STRING_FOR_ERROR(s) CURRENT_STRING_LENGTH(s),CURRENT_STRING(s)
#define CURRENT_TOKEN(s) ((s)->tokens[(s)->current_token])
bool check_type(const parse_state_t *, jsmntype_t);
bool current_string_is(const parse_state_t *, const char *);
bool builtin_check_current_string(parse_state_t *, int, int);
bool builtin_parse_string(parse_state_t *, char *, int, int);
bool builtin_parse_bool(parse_state_t *, bool *);
bool builtin_parse_signed(parse_state_t *, bool, bool, int, int64_t *);
bool builtin_parse_unsigned(parse_state_t *, bool, bool, int, uint64_t *);
bool builtin_parse_double(parse_state_t *, double *);
bool builtin_skip(parse_state_t *);
bool builtin_parse_json_string(parse_state_t *, jsmntok_t *, uint64_t, const char *, size_t);
bool x70_json_parse_action(const char *, int, x70_action_t *, const char **);
bool x70_json_parse_binding(const char *, int, fujimod_binding_t *, const char **);
/* The table form of a schema: generated codecs hold one table per object type
 * and x70_json_parse_fields walks it, so a member costs a row, not code. */
enum x70_json_kind {
    X70_JSON_OBJECT,    /* table: its members, count of them; option: skips unknown members */
    X70_JSON_ARRAY,     /* table: struct x70_json_array, count: most items */
    X70_JSON_STRING,    /* count: longest text, without the NUL; option: refuses an empty one */
    X70_JSON_ENUM,      /* table: the names, each with its NUL; stored from 1 in count bytes */
    X70_JSON_SIGNED,    /* table: struct x70_json_range or 0; stored in count bytes */
    X70_JSON_UNSIGNED,
    X70_JSON_NUMBER,    /* table: double minimum, maximum */
    X70_JSON_BOOLEAN,
    X70_JSON_ACTION,
    X70_JSON_BINDING,
};
/* shape: the count below bit 10, the kind above it, then X70_JSON_REQUIRED and X70_JSON_OPTION. */
struct x70_json_field {
    const char *name;
    const void *table;
    uint16_t offset, shape;
};
#define X70_JSON_REQUIRED 0x4000u
#define X70_JSON_OPTION 0x8000u
#define X70_JSON_SHAPE(kind_, count_, flags_) ((uint16_t)((count_) | X70_JSON_##kind_ << 10 | (flags_)))
#define X70_JSON_COUNT(field) ((field)->shape & 0x3ffu)
#define X70_JSON_KIND(field) ((enum x70_json_kind)((field)->shape >> 10 & 15u))
struct x70_json_range { int32_t minimum; uint32_t maximum; };
/* The C array is a uint64_t count followed by its items. An item that leaves
 * members out starts from defaults; 0 when they are all zero. */
struct x70_json_array { struct x70_json_field item; unsigned int stride; const void *defaults; };
#define X70_JSON_SIZE(type, member) sizeof(((type *)0)->member)
#define X70_JSON_FIELD(type, member, key, kind_, count_, table_, flags_) \
    {key, table_, (uint16_t)offsetof(type, member), X70_JSON_SHAPE(kind_, count_, flags_)}
#define X70_JSON_ITEM(type, kind_, count_, table_) \
    {0, table_, (uint16_t)offsetof(type, items), X70_JSON_SHAPE(kind_, count_, 0)}, X70_JSON_SIZE(type, items[0])
/* The most objects and arrays a schema has inside each other, the root
 * included; the generator refuses a deeper one. */
#define X70_JSON_FIELD_LEVELS 8
/* Parse a tokenized document (builtin_parse_json_string) over the values in
 * out, which keep every absent member. overlay: out is a caller's base, not
 * the defaults. True on error, with out partly written and the failing key and
 * offset reported. Tokenizing has the deepest calls, so it stays outside this
 * function's frame. */
bool x70_json_parse_fields(parse_state_t *s, bool overlay, const struct x70_json_field *root, void *out);
struct x70_json_writer;
/* Write an object made only of action fields; those equal to base are omitted. */
int x70_json_emit_action_fields(struct x70_json_writer *, const void *value, const void *base,
                                const struct x70_json_field *fields, unsigned int count);
#endif
