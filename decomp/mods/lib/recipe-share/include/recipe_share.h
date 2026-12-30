#ifndef FM_RECIPE_SHARE_H
#define FM_RECIPE_SHARE_H

/* A recipe share URL's payload: the URL carries a heatshrink stream
 * (base64url, after "v1=") that expands to a recipe JSON document
 * (recipe-qr-export). Settings URLs carry the same payload plus "&id=".
 * FM_RecipeShare_decode expands a stream directly (the by-sound payload
 * version 3 carries the stream as-is); FM_RecipeShare_decodeUrl parses
 * a whole share URL. */

#include "fm_heatshrink.h"
#include <stddef.h>
#include <stdint.h>

#define FM_RECIPE_SHARE_JSON_CAPACITY 2049
#define FM_RECIPE_SHARE_BUNDLE_JSON_CAPACITY 4097
#define FM_RECIPE_SHARE_MAX_COMPRESSED 1725
#define FM_RECIPE_SHARE_MAX_URL_CHARS 2331
#define FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY 65
#define FM_RECIPE_SHARE_URL_PREFIX "https://fujimod.com/recipe#?v1="
#define FM_RECIPE_SHARE_SETTINGS_URL_PREFIX "https://fujimod.com/settings#?v1="
#define FM_RECIPE_SHARE_BUNDLE_URL_PREFIX "https://fujimod.com/bundle#?v1="

/* A stream of literals uses nine bits per input byte. */
#define FM_RECIPE_SHARE_COMPRESSED_CAPACITY ((FM_RECIPE_SHARE_JSON_CAPACITY - 1) * 9 / 8)

struct FM_RecipeShare {
    heatshrink_decoder decoder;
    uint8_t compressed[FM_RECIPE_SHARE_COMPRESSED_CAPACITY];
};

/* Expands the heatshrink stream `bytes` (length bytes) into `json`
 * (capacity bytes, NUL-terminated). The JSON byte count, or -1. */
int FM_RecipeShare_decode(struct FM_RecipeShare *work, const uint8_t *bytes,
                          size_t length, char *json, size_t capacity);

/* Decodes a recipe, settings or bundle share URL: the JSON into `json`, the
 * settings id ("" for a recipe or bundle URL) into `settings_id`. The JSON
 * byte count, or -1 when the URL or payload is invalid. */
int FM_RecipeShare_decodeUrl(struct FM_RecipeShare *work, const uint8_t *url,
                             size_t length, char *json, size_t capacity,
                             char settings_id[FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY]);

/* Extracts top-level "recipe" and "film" JSON object spans from a bundle JSON
 * document ({"v":1,"recipe":{...},"film":{...}}). Handles nested braces and
 * quoted strings/escapes. Returns 1 on valid bundle, 0 otherwise. */
int FM_RecipeShare_splitBundle(const char *json, size_t len,
                               const char **recipe_out, size_t *recipe_len,
                               const char **film_out, size_t *film_len);

/* Builds {"v":1,"recipe":...,"film":...} in caller-provided scratch_json,
 * compresses with heatshrink(w=9, l=4) + unpadded base64url into scratch_comp
 * and url_out prefixed with FM_RECIPE_SHARE_BUNDLE_URL_PREFIX. Returns URL
 * length, or -1 if compressed payload exceeds FM_RECIPE_SHARE_MAX_COMPRESSED
 * (1,725 B), URL exceeds url_cap - 1 / FM_RECIPE_SHARE_MAX_URL_CHARS, or any
 * buffer is invalid or too small. */
int FM_RecipeShare_encodeBundle(const char *recipe_json, size_t recipe_len,
                                const char *film_json, size_t film_len,
                                char *url_out, size_t url_cap,
                                char *scratch_json, size_t scratch_cap,
                                uint8_t *scratch_comp, size_t comp_cap);

#endif
