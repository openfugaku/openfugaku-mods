/* RECEIVE BY SOUND's field table: the SPEC section 6 test vectors decoded
 * through recipes/receive_fields.c into the recipe file model, and the
 * review rows it keeps.
 *
 * The vectors are the SPEC's own payload bytes, so this checks the mapping
 * against the normative example. The body hook is stubbed here (this host
 * build has no camera vocabulary), which is also how the "body cannot hold
 * it" case is exercised. */
#include <stdio.h>
#include <string.h>
#include <actions.generated.h>
#include <bindings.generated.h>
#include "receive_fields.h"
#include "upgrade.h"

/* lib/settings/json.c's action and binding name codecs are not part of this
 * check (the recipe model needs its writer only); their names resolve here. */
const char *x70_action_name(x70_action_t action) { (void)action; return 0; }
x70_action_t x70_action_from_name(const char *name) { (void)name; return (x70_action_t)0; }
fujimod_binding_t fujimod_binding_from_name(const char *name)
{
    (void)name;
    return (fujimod_binding_t)0;
}

/* SPEC 6.2: payload of vector A, 64 bytes (L = 0x40). */
static const unsigned char vector_a[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
    0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
    0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
};
/* SPEC 6.3: vector B, the same recipe without "author" (50 bytes). */
static const unsigned char vector_b[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0x01, 0x03, 0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02,
    0x0a, 0x01, 0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00,
    0x13, 0xff,
};

static unsigned int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* This body's limits (the X-Processor Pro camera's: WHITE BALANCE has no
 * priority modes, COLOR and SHARPNESS stop at +-2, ISO is -1..-3 or one of
 * the camera's numbers). The real hook is recipes/receive.c's. */
static int body_accepts_xt20(unsigned char id, int wire)
{
    if (id == 3) return wire >= 0 && wire <= 11;               /* WHITE BALANCE */
    if (id == 9) return wire >= -2 && wire <= 2;               /* COLOR */
    if (id == 10) return wire >= -2 && wire <= 2;              /* SHARPNESS */
    if (id == 11) return wire >= -2 && wire <= 2;              /* NR */
    if (id == 18) return wire >= -3 && wire <= 12800;          /* ISO */
    if (id == 7 || id == 8) return wire >= -4 && wire <= 4;    /* HIGHLIGHT/SHADOW */
    return 1;
}
int recipes_receive_fields_body_accepts(unsigned char id, int wire)
{
    return body_accepts_xt20(id, wire);
}

/* The document without its layout: the writer indents, an inserted member is compact. */
static void strip_layout(char *text)
{
    char *out = text;
    for (; *text; ++text) if (*text != ' ' && *text != '\n') *out++ = *text;
    *out = 0;
}

int main(void)
{
    char value[48];
    char label[48];
    unsigned int i;

    /* The SPEC's example: every named field, in the table's order (SPEC id
     * order, the text fields last). */
    EXPECT(recipes_receive_fields_decode(vector_a, sizeof vector_a) == 0);
    EXPECT(strcmp(recipes_receive_fields_name(), "Kodachrome 64") == 0);
    EXPECT(recipes_receive_fields_rows() == 17);
    {
        static const char *const labels[17] = {
            "FILM", "DR", "WB", "WB R", "WB B", "HIGHLIGHT", "SHADOW", "COLOR",
            "SHARPNESS", "NR", "ISO", "EV", "AUTO1 BASE", "AUTO1 MAX", "AUTO1 SHUTTER",
            "NAME", "AUTHOR",
        };
        static const char *const values[17] = {
            "Classic Chrome", "DR200", "DAYLIGHT", "+2", "-5", "0", "+1", "2",
            "1", "-2", "AUTO 1", "-1", "200", "3200", "60", "Kodachrome 64",
            "Photographer",
        };
        for (i = 0; i < 17; ++i) {
            char got[48];
            EXPECT(recipes_receive_fields_row(i, label, sizeof label, got, sizeof got));
            EXPECT(strcmp(label, labels[i]) == 0);
            EXPECT(strcmp(got, values[i]) == 0);
            if (strcmp(got, values[i])) fprintf(stderr, "  row %u: %s = %s\n", i, label, got);
        }
    }
    /* No more rows than fields were named. */
    EXPECT(recipes_receive_fields_row(17, label, sizeof label, value, sizeof value) == 0);

    /* The same review from the document the model writes: the writer omits
     * members equal to their defaults (highlight 0, AUTO1 base and shutter
     * in vector A), and the rows still come out as the field decode's. */
    {
        char document[2049];
        int length = recipes_receive_fields_document(document, sizeof document);
        EXPECT(length > 0);
        EXPECT(recipes_receive_fields_rows_from_document(document, length) == 0);
        EXPECT(strcmp(recipes_receive_fields_name(), "Kodachrome 64") == 0);
        EXPECT(recipes_receive_fields_rows() == 17);
        EXPECT(recipes_receive_fields_row(5, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "HIGHLIGHT") == 0 && strcmp(value, "0") == 0);
        EXPECT(recipes_receive_fields_row(12, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "AUTO1 BASE") == 0 && strcmp(value, "200") == 0);
        EXPECT(recipes_receive_fields_row(14, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "AUTO1 SHUTTER") == 0 && strcmp(value, "60") == 0);
    }

    /* Named exposure values survive the document whatever it already holds: an ISO, the ISO and
     * presets equal to their defaults, and a payload with nothing else to write. */
    {
        static const struct { unsigned char payload[8]; unsigned int length; const char *text; }
        cases[] = {
            {{0x01, 0x52, 0xfd, 0xff}, 4, "{\"shooting\":{\"iso\":\"auto_3\"}}"},
            {{0x01, 0x52, 0xc8, 0x00}, 4, "{\"shooting\":{\"iso\":\"200\"}}"},
            {{0x01, 0x52, 0x80, 0x0c}, 4, "{\"shooting\":{\"iso\":\"3200\"}}"},
            {{0x01, 0x56, 0x3c, 0x00}, 4,
             "{\"shooting\":{\"auto_iso\":{\"preset_1\":{\"min_shutter_denominator\":60}}}}"},
            {{0x01, 0x52, 0xc8, 0x00, 0x13, 0x00}, 6,
             "{\"shooting\":{\"iso\":\"200\",\"exposure_compensation\":0}}"},
        };
        for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            char document[2049];
            int length;
            EXPECT(recipes_receive_fields_decode(cases[i].payload, cases[i].length) == 0);
            length = recipes_receive_fields_document(document, sizeof document);
            EXPECT(length > 0 && length == (int)strlen(document));
            EXPECT(recipes_receive_fields_rows_from_document(document, length) == 0);
            strip_layout(document);
            EXPECT(!strcmp(document, cases[i].text));
            if (strcmp(document, cases[i].text)) fprintf(stderr, "  document %u: %s\n", i, document);
        }
        /* An ISO the recipe format has no name for is skipped, like any other unknown value. */
        {
            static const unsigned char odd[] = {0x01, 0x02, 0x01, 0x52, 0xc9, 0x00};
            EXPECT(recipes_receive_fields_decode(odd, sizeof odd) == 0);
            EXPECT(recipes_receive_fields_rows() == 1);
        }
    }

    /* A JSON document's own review (the share payload's form): the rows of
     * the fields its keys name, in table order. */
    {
        static const char document[] =
            "{\"name\":\"Soft Color\",\"film_simulation\":\"Astia\","
            "\"highlight\":-1,\"color\":-2,\"shooting\":{\"iso\":\"auto_1\"}}";
        static const char *const labels2[] = {"FILM", "HIGHLIGHT", "COLOR", "ISO", "NAME"};
        static const char *const values2[] = {"Astia", "-1", "-2", "AUTO 1", "Soft Color"};
        EXPECT(recipes_receive_fields_decode_document(document, (int)sizeof document - 1) == 0);
        EXPECT(strcmp(recipes_receive_fields_name(), "Soft Color") == 0);
        EXPECT(recipes_receive_fields_rows() == 5);
        for (i = 0; i < 5; ++i) {
            char got[48];
            EXPECT(recipes_receive_fields_row(i, label, sizeof label, got, sizeof got));
            EXPECT(strcmp(label, labels2[i]) == 0);
            EXPECT(strcmp(got, values2[i]) == 0);
            if (strcmp(got, values2[i])) fprintf(stderr, "  doc row %u: %s = %s\n", i, label, got);
        }
        EXPECT(recipes_receive_fields_decode_document("{\"x\":1}", 7) < 0);
    }

    /* Vector B: no author row. */
    EXPECT(recipes_receive_fields_decode(vector_b, sizeof vector_b) == 0);
    EXPECT(recipes_receive_fields_rows() == 16);
    for (i = 0; i < recipes_receive_fields_rows(); ++i) {
        EXPECT(recipes_receive_fields_row(i, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "AUTHOR") != 0);
    }

    /* Refusals: a wrong version, a reserved type, a truncated value. */
    {
        static const unsigned char version[] = {0x02, 0x01, 0x03};
        static const unsigned char reserved[] = {0x01, 0xc1, 0x03};
        static const unsigned char truncated[] = {0x01, 0xb0, 0x0d, 0x41};
        static const unsigned char empty[] = {0x01};
        EXPECT(recipes_receive_fields_decode(version, sizeof version) < 0);
        EXPECT(recipes_receive_fields_decode(reserved, sizeof reserved) < 0);
        EXPECT(recipes_receive_fields_decode(truncated, sizeof truncated) < 0);
        EXPECT(recipes_receive_fields_decode(empty, sizeof empty) < 0);
    }

    /* Skipped fields: an unknown id of a known type, a known id of the wrong
     * wire type, and a value the body cannot hold. */
    {
        static const unsigned char skipped[] = {
            0x01, 0x01, 0x03,        /* FILM Classic Chrome */
            0x2b, 0x05,              /* id 43: unassigned, int8: skipped */
            0x82, 0x01, 0x41,        /* id 2 (DR) sent as a string: skipped */
            0x03, 0x0d,              /* WHITE BALANCE 13 (custom_3): not on this body */
            0x02, 0x02,              /* DYNAMIC RANGE dr400 */
        };
        EXPECT(recipes_receive_fields_decode(skipped, sizeof skipped) == 0);
        EXPECT(recipes_receive_fields_rows() == 2);
        EXPECT(recipes_receive_fields_row(0, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "FILM") == 0 && strcmp(value, "Classic Chrome") == 0);
        EXPECT(recipes_receive_fields_row(1, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(label, "DR") == 0 && strcmp(value, "DR400") == 0);
    }

    /* Duplicate ids: the last one wins (SPEC 4.1). */
    {
        static const unsigned char duplicate[] = {0x01, 0x02, 0x00, 0x02, 0x03};
        EXPECT(recipes_receive_fields_decode(duplicate, sizeof duplicate) == 0);
        EXPECT(recipes_receive_fields_rows() == 1);
        EXPECT(recipes_receive_fields_row(0, label, sizeof label, value, sizeof value));
        EXPECT(strcmp(value, "AUTO") == 0);              /* the last one wins */
    }

    /* The table's struct recipe targets: key and readable value. */
    {
        int key = 0, number = 0;
        EXPECT(recipes_receive_fields_value(2, 1, &key, &number) && key == 1 /* RECIPE_DR */ && number == 2);
        EXPECT(recipes_receive_fields_value(3, 1, &key, &number) && key == 2 /* RECIPE_WB */ && number == 1);
        EXPECT(recipes_receive_fields_value(7, 3, &key, &number) && key == 6 /* RECIPE_HIGHLIGHT */ && number == 1);
        EXPECT(recipes_receive_fields_value(8, 1, &key, &number) && key == 7 /* RECIPE_SHADOW */ && number == 0);
        EXPECT(!recipes_receive_fields_value(1, 3, &key, &number));       /* a film: no key */
        EXPECT(!recipes_receive_fields_value(48, 0, &key, &number));      /* a text: no key */
    }

    /* Schema v2 booleans, light_leaks wire remap, grain auto, and v2-only review rows. */
    {
        static const unsigned char tlv_v2[] = {
            0x01,
            0x21, 0x02,              /* light_leaks: wire 2 (strong) -> HIGH */
            0x23, 0x00,              /* light_leaks.expired: false -> OFF */
            0x24, 0x01,              /* film_borders.enabled: true -> ON */
            0x26, 0x00,              /* negative: false -> OFF */
            0x27, 0x01,              /* date_stamp.enabled: true -> ON */
        };
        char out[4096];
        int n;
        EXPECT(recipes_receive_fields_decode(tlv_v2, sizeof tlv_v2) == 0);
        EXPECT(recipes_receive_fields_rows() == 5);
        EXPECT(recipes_receive_fields_row(0, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "LIGHT LEAKS") && !strcmp(value, "HIGH"));
        EXPECT(recipes_receive_fields_row(1, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "LEAK EXPIRED") && !strcmp(value, "OFF"));
        EXPECT(recipes_receive_fields_row(2, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "FILM BORDERS") && !strcmp(value, "ON"));
        EXPECT(recipes_receive_fields_row(3, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "NEGATIVE") && !strcmp(value, "OFF"));
        EXPECT(recipes_receive_fields_row(4, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "DATE STAMP") && !strcmp(value, "ON"));
        n = recipes_receive_fields_document(out, sizeof out);
        EXPECT(n > 0);
        EXPECT(recipes_receive_fields_rows_from_document(out, n) == 0);
        EXPECT(recipes_receive_fields_row(0, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(value, "HIGH"));
        EXPECT(recipes_receive_fields_row(2, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(value, "ON"));
        EXPECT(recipes_receive_fields_row(3, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(value, "OFF"));

        /* v1 -> v2 JSON upgrade path (share URLs / sound v3). */
        static const char v1_doc[] =
            "{\"v\":1,\"name\":\"Legacy QR\",\"film_simulation\":\"Acros\","
            "\"white_balance\":\"daylight\",\"wb_kelvin\":5600,"
            "\"white_balance_red\":2,\"white_balance_blue\":-3,"
            "\"high_iso_nr\":-2,\"iso\":-1,\"exposure_compensation_thirds\":-1,"
            "\"auto_iso1\":{\"base\":200,\"maximum\":3200,\"min_shutter_denominator\":60},"
            "\"grain_roughness\":\"weak\",\"light_leaks\":\"strong\","
            "\"film_borders\":\"on\",\"negative\":\"on\",\"date_stamp\":\"off\","
            "\"monochromatic_color\":\"WC +2 MG -3\","
            "\"tone_effects\":\"vignette weak, rolloff strong, shadows purple weak highlights orange strong balance -1\"}";
        n = FM_RecipeUpgrade(v1_doc, (int)sizeof v1_doc - 1, out, sizeof out);
        EXPECT(n > 0);
        if (n > 0) {
            EXPECT(recipes_receive_fields_decode_document(out, n) == 0);
            EXPECT(!strcmp(recipes_receive_fields_name(), "Legacy QR"));
            EXPECT(recipes_receive_fields_rows() >= 15);
            /* Upgraded v2 doc is a no-op when passed back in. */
            EXPECT(FM_RecipeUpgrade(out, n, out, sizeof out) == 0);
        }
        /* Every field of the v1 schema, with v1's own values. */
        static const char v1_full[] =
            "{\"v\":1,\"name\":\"Every\",\"author\":\"a\",\"description\":\"d\","
            "\"protected\":false,\"source_url\":\"u\",\"source_attribution\":\"s\","
            "\"based_on\":\"b\",\"author_url\":\"u\",\"remixed_by_url\":\"u\","
            "\"remixed_by\":\"r\",\"film_simulation\":\"Acros\",\"dynamic_range\":\"dr200\","
            "\"white_balance\":\"daylight\",\"wb_kelvin\":5600,\"white_balance_red\":2,"
            "\"white_balance_blue\":-3,\"color\":1,\"sharpness\":-1,\"high_iso_nr\":-2,"
            "\"iso\":-1,\"exposure_compensation_thirds\":-1,\"highlight\":1,\"shadow\":2,"
            "\"auto_iso1\":{\"base\":200,\"maximum\":3200,\"min_shutter_denominator\":60},"
            "\"auto_iso2\":{\"base\":200,\"maximum\":1600,\"min_shutter_denominator\":30},"
            "\"auto_iso3\":{\"base\":400,\"maximum\":6400,\"min_shutter_denominator\":125},"
            "\"d_range_priority\":\"off\",\"grain_roughness\":\"weak\",\"grain_size\":\"large\","
            "\"color_chrome_effect\":\"weak\",\"color_chrome_fx_blue\":\"strong\",\"clarity\":2,"
            "\"monochromatic_color\":\"WC +2, MG -3\","
            "\"tone_effects\":\"vignette medium, rolloff strong, shadows purple weak, "
            "highlights orange strong, balance -1\","
            "\"photometry\":\"spot\",\"smooth_skin\":\"weak\",\"halation_strength\":\"medium\","
            "\"halation_color\":\"red\",\"halation_size\":\"large\",\"light_leaks\":\"subtle\","
            "\"light_leaks_color\":\"red\",\"light_leaks_expired\":\"on\","
            "\"film_borders\":\"on\",\"film_borders_style\":\"slide\",\"negative\":\"off\","
            "\"date_stamp\":\"on\",\"date_stamp_style\":\"white\","
            "\"date_stamp_format\":\"time\",\"date_stamp_corner\":\"left\","
            "\"matte_enabled\":\"on\",\"matte_color\":\"gray_50\",\"matte_border\":\"64_px\","
            "\"matte_shrink\":\"on\",\"matte_ratio\":{\"width\":3,\"height\":2}}";
        n = FM_RecipeUpgrade(v1_full, (int)sizeof v1_full - 1, out, sizeof out);
        EXPECT(n > 0);
        if (n > 0) {
            out[n] = 0;
            EXPECT(recipes_receive_fields_decode_document(out, n) == 0);
            EXPECT(strstr(out, "\"level\":\"low\""));
            EXPECT(strstr(out, "\"matte\":{\"enabled\":\"on\",\"color\":\"gray_50\","
                               "\"border\":\"64_px\",\"shrink\":true,"
                               "\"ratio\":{\"width\":3,\"height\":2}}"));
            EXPECT(!strstr(out, "matte_"));
            EXPECT(strstr(out, "\"monochromatic_color\":{\"warm_cool\":2,\"magenta_green\":-3}"));
            EXPECT(strstr(out, "\"vignette\":\"medium\",\"highlight_rolloff\":\"strong\""));
            EXPECT(strstr(out, "\"split_toning\":{\"shadows_color\":\"violet\","
                               "\"shadows_strength\":\"weak\",\"highlights_color\":\"orange\","
                               "\"highlights_strength\":\"strong\",\"balance\":-1}"));
        }
        /* An override holding only matte settings is still v1. */
        static const char v1_matte[] =
            "{\"schema_version\":2,\"overrides\":{\"xpp\":{\"matte_shrink\":\"off\"}}}";
        n = FM_RecipeUpgrade(v1_matte, (int)sizeof v1_matte - 1, out, sizeof out);
        EXPECT(n > 0);
        if (n > 0) {
            out[n] = 0;
            EXPECT(strstr(out, "\"matte\":{\"shrink\":false}"));
        }
        static const char v1_bad[] = "{\"v\":1,\"tone_effects\":\"shadows medium\"}";
        EXPECT(FM_RecipeUpgrade(v1_bad, (int)sizeof v1_bad - 1, out, sizeof out) == -22);
        static const char v1_empty[] = "{\"v\":1,\"monochromatic_color\":\"\"}";
        EXPECT(FM_RecipeUpgrade(v1_empty, (int)sizeof v1_empty - 1, out, sizeof out) > 0);
        /* A full v2 recipe, well past 128 tokens, needs no upgrade. */
        static const char v2_full[] =
            "{\"schema_version\":2,\"name\":\"Full\",\"film_simulation\":\"Velvia\","
            "\"dynamic_range\":\"dr200\",\"white_balance\":{\"mode\":\"daylight\",\"kelvin\":5600,"
            "\"shift_red\":2,\"shift_blue\":-3},\"color\":1,\"sharpness\":-1,"
            "\"noise_reduction\":-2,\"highlight\":1,\"shadow\":2,"
            "\"grain\":{\"roughness\":\"weak\",\"size\":\"large\"},"
            "\"tone_curve\":{"
            "\"rgb\":{\"blacks\":-5,\"shadows\":-3,\"midtones\":0,\"highlights\":3,\"whites\":5},"
            "\"red\":{\"blacks\":-5,\"shadows\":-3,\"midtones\":0,\"highlights\":3,\"whites\":5},"
            "\"green\":{\"blacks\":-5,\"shadows\":-3,\"midtones\":0,\"highlights\":3,\"whites\":5},"
            "\"blue\":{\"blacks\":-5,\"shadows\":-3,\"midtones\":0,\"highlights\":3,\"whites\":5}},"
            "\"color_mix\":{"
            "\"red\":{\"hue\":1,\"saturation\":2,\"luminance\":3},"
            "\"orange\":{\"hue\":1,\"saturation\":2,\"luminance\":3},"
            "\"yellow\":{\"hue\":1,\"saturation\":2,\"luminance\":3},"
            "\"green\":{\"hue\":1,\"saturation\":2,\"luminance\":3},"
            "\"blue\":{\"hue\":1,\"saturation\":2,\"luminance\":3},"
            "\"magenta\":{\"hue\":1,\"saturation\":2,\"luminance\":3}}}";
        EXPECT(FM_RecipeUpgrade(v2_full, (int)sizeof v2_full - 1, out, sizeof out) == 0);
        EXPECT(recipes_receive_fields_decode_document(v2_full, (int)sizeof v2_full - 1) == 0);

        /* Already-v2 document with grain.roughness="auto" and doc-only fields. */
        static const char v2_doc[] =
            "{\"schema_version\":2,\"name\":\"Modern\",\"grain\":{\"roughness\":\"auto\"},"
            "\"vignette\":\"medium\",\"highlight_rolloff\":\"strong\","
            "\"monochromatic_color\":{\"warm_cool\":3,\"magenta_green\":-1}}";
        EXPECT(FM_RecipeUpgrade(v2_doc, (int)sizeof v2_doc - 1, out, sizeof out) == 0);
        EXPECT(recipes_receive_fields_decode_document(v2_doc, (int)sizeof v2_doc - 1) == 0);
        EXPECT(recipes_receive_fields_rows() == 6);
        EXPECT(recipes_receive_fields_row(0, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "GRAIN") && !strcmp(value, "AUTO"));
        EXPECT(recipes_receive_fields_row(1, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "VIGNETTE") && !strcmp(value, "MEDIUM"));
        EXPECT(recipes_receive_fields_row(2, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "ROLLOFF") && !strcmp(value, "STRONG"));
        EXPECT(recipes_receive_fields_row(3, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "MONO WC") && !strcmp(value, "+3"));
        EXPECT(recipes_receive_fields_row(4, label, sizeof label, value, sizeof value));
        EXPECT(!strcmp(label, "MONO MG") && !strcmp(value, "-1"));
    }

    if (failures) {
        fprintf(stderr, "%u receive field checks failed\n", failures);
        return 1;
    }
    printf("receive fields passed\n");
    return 0;
}
