/* Strict JSON parsing and encoding over caller-owned storage. */
#ifndef FM_JSON_H
#define FM_JSON_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifndef X70_JSON_IMPLEMENTATION
#define JSMN_HEADER
#endif
#ifdef FM_JSON_PARENT_LINKS
/* A build can give tokens parent links to avoid scanning back for an open
 * container. The option must match in the codec and all callers. */
#define JSMN_PARENT_LINKS
#endif
#include "jsmn.h"
#undef JSMN_HEADER
/* A target's header gives its own limit where RAM is short. */
#ifndef X70_JSON_TOKENS
#define X70_JSON_TOKENS 1024
#endif
#define X70_JSON_DEPTH 12
struct x70_json { const char *text; int length, count, error; jsmntok_t *tokens; };
int x70_json_integral(double);
int x70_json_to_int(double);
double x70_json_from_int(int);
typedef void (*FM_JsonReport)(const char *key, int offset);
int FM_JsonParse(struct x70_json *, const char *, int, jsmntok_t *, int, FM_JsonReport);
int FM_JsonDecodeString(const char *, int, char *, int);
int FM_JsonStringEquals(const char *, int, const char *);
int FM_JsonIsLiteral(const char *, int, const char *);
int FM_JsonIsNumber(const char *, int);
int FM_JsonIntegerMagnitude(const char *, int, int, uint64_t *);
int x70_json_next(const struct x70_json *, int);
int x70_json_find(const struct x70_json *, int, const char *);
int FM_JsonFindKey(const struct x70_json *, int, int);
int x70_json_string(const struct x70_json *, int, char *, int);
/* Index of a string value in names: 1 with *out set, 0 when the key is
 * absent, -22 when the value is not one of the names or cannot be read. */
int x70_json_enum(const struct x70_json *, const char *, const char *const *, int, int *);
int x70_json_integer(const struct x70_json *, int, int *);
struct x70_json_writer {
    char *out;
    int capacity, length, error;
    int pretty, depth, quoted, escaped, pending;
};
/* A null buffer measures output against capacity without storing bytes. */
#define X70_JSON_WRITER(buffer,size) {.out=(buffer),.capacity=(size)}
#define X70_JSON_PRETTY_WRITER(buffer,size) {.out=(buffer),.capacity=(size),.pretty=1}
void x70_json_raw(struct x70_json_writer *, const char *, int);
void x70_json_text(struct x70_json_writer *, const char *);
void x70_json_quote(struct x70_json_writer *, const char *, int);
void x70_json_number(struct x70_json_writer *, double);
void x70_json_int(struct x70_json_writer *, int);
void x70_json_uint64(struct x70_json_writer *, uint64_t);
int x70_json_finish(struct x70_json_writer *);
#endif
