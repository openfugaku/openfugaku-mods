/* Settings document operations and diagnostic reporting for schema codecs. */
#ifndef X70_JSON_H
#define X70_JSON_H
#include "fm_json.h"

void x70_json_report(const char *, int);
int x70_json_lock(volatile int *);
void x70_json_unlock(volatile int *);
int x70_json_parse(struct x70_json *, const char *, int, jsmntok_t *, int);

/* Document helpers below share a bounded workspace. Concurrent or recursive
 * document-helper calls return -16 without touching the active document.
 * Decode/emit callbacks may use generated codecs and caller-owned parsers.
 * Recursive object overlays; arrays replace. Resolve processor before defaults. */
/* Strict object section bounds: 1 present, 0 missing, negative error.
 * Dot paths are bounded to 127 bytes; empty selects the root object. The
 * shared token workspace is released before the caller invokes a codec. */
int x70_json_section(const char *,int,const char *,int *,int *);
/* x70_json_section for several paths over one parse: status, start and size per path (status 1
 * present, 0 missing, -22 error). Returns 0, -16 busy, or -22 for a text that is not an object. */
int x70_json_sections(const char *,int,const char *const *,int,int *,int *,int *);
/* Visit members of the strict object at `path`'s first `path_length` characters
 * with the parser locked. The visitor receives
 * the raw key body, its length, and the full member length starting at the
 * key's opening quote. It must not call a document helper. A missing object
 * has no members. A visitor error stops traversal and is returned as-is. */
int x70_json_members(const char *,int,const char *path,int path_length,int (*)(void *,const char *,int,int),void *);
/* Parse an object document into the shared token workspace and visit it there.
 * The visitor must not keep tokens or call a document helper. Returns the
 * visitor's result, -16 while the workspace is busy, or -22. */
int x70_json_with_object(const char *text, int length,
                         int (*visit)(const struct x70_json *, void *), void *context);
/* Rewrite an object document. The visitor writes the new text into the shared
 * workspace under x70_json_with_object's rules and returns 1, 0 to keep the
 * document (`out` untouched) or a negative error. Output may alias the
 * source. Returns the new length, 0, -16 while the workspace is busy, -22, or
 * -28 when the new text does not fit. */
int x70_json_rewrite(const char *text, int length,
                     int (*visit)(const struct x70_json *, struct x70_json_writer *),
                     char *out, int capacity);
/* Decode only recognized top-level fields while leaving the source document intact. */
int x70_json_decode_fields(const char *text, int length, bool (*field)(const char *, int),
                           int (*decode)(const char *, int, void *), void *context);
/* Validate every supported layer, including inactive processors.
 * Returns 1 for a dispatch envelope, 0 for a plain file, negative on error. */
int x70_json_file_check(const char *,int,int (*)(const char *,int));
int x70_json_edit(const char *,const char *,int (*)(struct x70_json_writer *,void *),void *,char *,int);
/* Replace one field in the active layer. A plain file keeps its root fields.
 * Output may alias source. The emitter writes one JSON value. */
int x70_json_edit_field(const char *source, const char *processor, const char *field,
                        int (*emit)(struct x70_json_writer *, void *), void *context,
                        char *out, int capacity);
int x70_json_inherited(const char *,int,const char *,char *,int);
int x70_json_resolve(const char *, int, const char *, char *, int);
/* Recursively overlay two object documents. Output may alias either input. */
int x70_json_overlay(const char *, int, const char *, int, char *, int);
/* X70_JSON_FILE_BUFFER(name) places the static buffers that hold one JSON file of the SD card while it is parsed.
 * X70_JSON_SCRATCH(name) places the larger token and candidate statics of a settings parse: each parse fills them anew. */
#include <target/fm_json_files.h>
#endif
