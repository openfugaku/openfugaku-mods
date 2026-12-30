/* Recipe share payloads: today's share URLs (recipe and settings, built
 * the walkthrough way: a literal heatshrink stream, base64url) decode to
 * their JSON documents, and a bare stream decodes through
 * FM_RecipeShare_decode. */
#include <stdio.h>
#include <string.h>

#include "recipe_share.h"
#include "fm_base64url.h"

static int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

static const char recipe_url[] =
    "https://fujimod.com/recipe#?v1=vcit1httlkU6kVTt9mukgodvtlvuUilkis1ptltr9ztNtutssN0tNvt0inUioNzulpsMilkitFps9otlps9oukinUtmMskVjt9st9ykU6lsyvoA";
static const char recipe_doc[] =
    "{\"name\":\"Soft Color\",\"film_simulation\":\"Astia\",\"highlight\":-1,\"color\":-2}";
static const char settings_url[] =
    "https://fujimod.com/settings#?v1=vciudjuVlstukU6vcis1ysNttNus9fs91tNkststNussinUis9vtlkstur9ysN0tNvkUskVzutyuVvutuskinUitlpt1lkV9voA&id=studio";
static const char settings_doc[] =
    "{\"screen\":{\"framing_guideline\":\"golden_ratio\",\"surround\":\"line\"}}";

int main(void)
{
    static struct FM_RecipeShare work;
    static char json[FM_RECIPE_SHARE_JSON_CAPACITY];
    char id[FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY];
    int n;

    n = FM_RecipeShare_decodeUrl(&work, (const uint8_t *)recipe_url,
                                 sizeof recipe_url - 1, json, sizeof json, id);
    EXPECT(n == (int)(sizeof recipe_doc - 1));
    EXPECT(strcmp(json, recipe_doc) == 0);
    EXPECT(id[0] == 0);

    n = FM_RecipeShare_decodeUrl(&work, (const uint8_t *)settings_url,
                                 sizeof settings_url - 1, json, sizeof json, id);
    EXPECT(n == (int)(sizeof settings_doc - 1));
    EXPECT(strcmp(json, settings_doc) == 0);
    EXPECT(strcmp(id, "studio") == 0);

    /* The bare stream after "v1=" (payload version 3's form). */
    {
        static uint8_t stream[FM_RECIPE_SHARE_COMPRESSED_CAPACITY];
        const char *part = strstr(recipe_url, "?v1=") + 4;
        int bytes = FM_Base64Url_decode(stream, sizeof stream, part,
                                        strlen(part));
        EXPECT(bytes > 0);
        n = FM_RecipeShare_decode(&work, stream, (size_t)bytes,
                                  json, sizeof json);
        EXPECT(n == (int)(sizeof recipe_doc - 1));
        EXPECT(strcmp(json, recipe_doc) == 0);
    }

    /* Invalid inputs refuse, and a settings URL's id is cleared. */
    {
        static const char wrong[] =
            "https://example.com/recipe#?v1=vcit1httlkU6kVTt9mukgodvtlvuUilk";
        static const char no_id[] =
            "https://fujimod.com/settings#?v1=vcit1httlkU6kVTt9mukgodvtlvuUilk";
        static const char bad_id[] =
            "https://fujimod.com/settings#?v1=vcit1httlkU6kVTt9mukgodvtlvuUilk&id=stu dio";
        EXPECT(FM_RecipeShare_decodeUrl(&work, (const uint8_t *)wrong,
                                        sizeof wrong - 1, json, sizeof json,
                                        id) == -1);
        strcpy(id, "x");
        EXPECT(FM_RecipeShare_decodeUrl(&work, (const uint8_t *)no_id,
                                        sizeof no_id - 1, json, sizeof json,
                                        id) == -1);
        EXPECT(id[0] == 0);
        EXPECT(FM_RecipeShare_decodeUrl(&work, (const uint8_t *)bad_id,
                                        sizeof bad_id - 1, json, sizeof json,
                                        id) == -1);
        EXPECT(FM_RecipeShare_decode(&work, (const uint8_t *)"\x00\x01", 2,
                                     json, sizeof json) == -1);
        EXPECT(FM_RecipeShare_decode(&work, (const uint8_t *)"", 0,
                                     json, sizeof json) == -1);
    }

    /* Bundle round-trip: encodeBundle -> decodeUrl -> splitBundle. */
    {
        static char bundle_json[FM_RECIPE_SHARE_BUNDLE_JSON_CAPACITY];
        static char scratch_json[FM_RECIPE_SHARE_BUNDLE_JSON_CAPACITY];
        static uint8_t scratch_comp[FM_RECIPE_SHARE_MAX_COMPRESSED];
        static char url[FM_RECIPE_SHARE_MAX_URL_CHARS + 1];

        static const char r_in[] =
            "{\n  \"name\": \"Portra {400}\", \"film_simulation\": \"200PORT.JSN\",\n"
            "  \"highlight\": -1, \"shadow\": 2, \"color\": 1,\n"
            "  \"note\": \"quote \\\"here\\\" and \\\\slash\\\\\"\n}";
        static const char r_min[] =
            "{\"name\":\"Portra {400}\",\"film_simulation\":\"200PORT.JSN\","
            "\"highlight\":-1,\"shadow\":2,\"color\":1,"
            "\"note\":\"quote \\\"here\\\" and \\\\slash\\\\\"}";
        static const char f_in[] =
            "{\n  \"name\": \"PORTRA\", \"base\": \"provia\",\n"
            "  \"matrix\": [1.02, -0.01, -0.01, 0.0, 1.0, 0.0, 0.0, -0.02, 1.02],\n"
            "  \"curve\": {\"points\": [[0,0],[128,132],[255,255]]}\n}";
        static const char f_min[] =
            "{\"name\":\"PORTRA\",\"base\":\"provia\","
            "\"matrix\":[1.02,-0.01,-0.01,0.0,1.0,0.0,0.0,-0.02,1.02],"
            "\"curve\":{\"points\":[[0,0],[128,132],[255,255]]}}";

        int url_len = FM_RecipeShare_encodeBundle(
            r_in, sizeof r_in - 1, f_in, sizeof f_in - 1,
            url, sizeof url, scratch_json, sizeof scratch_json,
            scratch_comp, sizeof scratch_comp);
        EXPECT(url_len > (int)(sizeof FM_RECIPE_SHARE_BUNDLE_URL_PREFIX - 1));
        EXPECT(url_len <= FM_RECIPE_SHARE_MAX_URL_CHARS);
        EXPECT(strncmp(url, FM_RECIPE_SHARE_BUNDLE_URL_PREFIX,
                       sizeof FM_RECIPE_SHARE_BUNDLE_URL_PREFIX - 1) == 0);
        EXPECT(strchr(url, '=') == url + sizeof FM_RECIPE_SHARE_BUNDLE_URL_PREFIX - 2);

        strcpy(id, "dirty");
        n = FM_RecipeShare_decodeUrl(&work, (const uint8_t *)url, (size_t)url_len,
                                     bundle_json, sizeof bundle_json, id);
        EXPECT(n > 0);
        EXPECT(id[0] == 0);

        const char *r_out = 0, *f_out = 0;
        size_t r_len = 0, f_len = 0;
        EXPECT(FM_RecipeShare_splitBundle(bundle_json, (size_t)n,
                                          &r_out, &r_len, &f_out, &f_len) == 1);
        EXPECT(r_len == sizeof r_min - 1);
        EXPECT(r_len == sizeof r_min - 1 && memcmp(r_out, r_min, r_len) == 0);
        EXPECT(f_len == sizeof f_min - 1);
        EXPECT(f_len == sizeof f_min - 1 && memcmp(f_out, f_min, f_len) == 0);
    }

    /* splitBundle accepts tools/recipe_bundle.py order (no "v", film first)
     * and rejects malformed bundles. */
    {
        const char *r_out = 0, *f_out = 0;
        size_t r_len = 0, f_len = 0;
        static const char py_order[] =
            " { \"film\" : { \"name\" : \"X\" } , \"recipe\" : { \"name\" : \"Y\" } } ";
        static const char bad_v[] = "{\"v\":2,\"recipe\":{},\"film\":{}}";
        static const char no_film[] = "{\"v\":1,\"recipe\":{}}";
        static const char no_recipe[] = "{\"v\":1,\"film\":{}}";
        static const char film_arr[] = "{\"v\":1,\"recipe\":{},\"film\":[]}";
        static const char dup_recipe[] = "{\"v\":1,\"recipe\":{},\"recipe\":{},\"film\":{}}";
        static const char trailing[] = "{\"v\":1,\"recipe\":{},\"film\":{}} junk";
        static const char unterm[] = "{\"v\":1,\"recipe\":{\"a\":\"unterm";
        EXPECT(FM_RecipeShare_splitBundle(py_order, sizeof py_order - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 1);
        EXPECT(r_len == 16 && memcmp(r_out, "{ \"name\" : \"Y\" }", 16) == 0);
        EXPECT(f_len == 16 && memcmp(f_out, "{ \"name\" : \"X\" }", 16) == 0);
        EXPECT(FM_RecipeShare_splitBundle(bad_v, sizeof bad_v - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(no_film, sizeof no_film - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(no_recipe, sizeof no_recipe - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(film_arr, sizeof film_arr - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(dup_recipe, sizeof dup_recipe - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(trailing, sizeof trailing - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
        EXPECT(FM_RecipeShare_splitBundle(unterm, sizeof unterm - 1,
                                          &r_out, &r_len, &f_out, &f_len) == 0);
    }

    /* Overflow rejection: incompressible bundle exceeding 1,725 B compressed
     * and undersized output/scratch buffers must return -1. */
    {
        static char scratch_json[FM_RECIPE_SHARE_BUNDLE_JSON_CAPACITY];
        static uint8_t scratch_comp[FM_RECIPE_SHARE_MAX_COMPRESSED];
        static char url[FM_RECIPE_SHARE_MAX_URL_CHARS + 1];
        static char big_film[3000];
        static const char small_recipe[] = "{\"name\":\"Big\",\"film_simulation\":\"200BIG.JSN\"}";
        static const char small_film[] = "{\"name\":\"SMALL\",\"base\":\"provia\"}";
        unsigned int state = 0x12345678u;
        size_t p = 0;
        p += (size_t)snprintf(big_film + p, sizeof big_film - p, "{\"name\":\"BIG\",\"d\":\"");
        while (p + 2 < 2400) {
            state = state * 1664525u + 1013904223u;
            big_film[p++] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"[
                (state >> 24) % 62u];
        }
        big_film[p++] = '"';
        big_film[p++] = '}';
        big_film[p] = 0;

        EXPECT(FM_RecipeShare_encodeBundle(
                   small_recipe, sizeof small_recipe - 1, big_film, p,
                   url, sizeof url, scratch_json, sizeof scratch_json,
                   scratch_comp, sizeof scratch_comp) == -1);
        EXPECT(FM_RecipeShare_encodeBundle(
                   small_recipe, sizeof small_recipe - 1,
                   small_film, sizeof small_film - 1,
                   url, 40, scratch_json, sizeof scratch_json,
                   scratch_comp, sizeof scratch_comp) == -1);
        EXPECT(FM_RecipeShare_encodeBundle(
                   small_recipe, sizeof small_recipe - 1,
                   small_film, sizeof small_film - 1,
                   url, sizeof url, scratch_json, 32,
                   scratch_comp, sizeof scratch_comp) == -1);
        EXPECT(FM_RecipeShare_encodeBundle(
                   small_recipe, sizeof small_recipe - 1,
                   small_film, sizeof small_film - 1,
                   url, sizeof url, scratch_json, sizeof scratch_json,
                   scratch_comp, 8) == -1);
    }

    if (failures) {
        fprintf(stderr, "%d recipe share checks failed\n", failures);
        return 1;
    }
    printf("recipe share passed\n");
    return 0;
}
