/* Host check of the catalog's pure parts: names, order, .cube headers and the
 * prepared document's field reader (catalog fields, prepared modes and their
 * still and live curves). Card access and the film schema codec are not linked
 * here (they need the firmware). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "internal.h"
#include "fm_json.h"

/* The native tone geometry the engine's parser requires: nine width exponents
 * and 28 rising u14 points per channel. */
#define WIDTHS "2,2,3,4,5,5,5,6,6"
#define MATRIX "1024,0,0,0,1024,0,0,0,1024"

struct document {
    char text[4096];
    int length;
};

static void put(struct document *document, const char *text)
{
    int n = (int)strlen(text);
    if (document->length + n >= (int)sizeof document->text)
        n = (int)sizeof document->text - 1 - document->length;
    memcpy(document->text + document->length, text, (size_t)n);
    document->length += n;
    document->text[document->length] = 0;
}

/* `count` rising u14 values; the last one is `last` (a smaller one breaks the
 * rise, a larger one is out of range). */
static void points_body(char *out, int capacity, int count, int last)
{
    int i, used = 0;
    for (i = 0; i < count && used < capacity; ++i) {
        int value = i == count - 1 ? last : i * 585;
        used += snprintf(out + used, (size_t)(capacity - used), i ? ",%d" : "%d", value);
    }
}

static void begin_document(struct document *document, const char *mode, const char *matrix)
{
    document->length = 0;
    document->text[0] = 0;
    put(document, "{\"name\":\"Still One\",\"base\":\"provia\"");
    if (mode) {
        put(document, ",\"mode\":\"");
        put(document, mode);
        put(document, "\"");
    }
    if (matrix) {
        put(document, ",\"matrix\":[");
        put(document, matrix);
        put(document, "]");
    }
}

static void put_curve(struct document *document, const char *channel,
                      const char *widths, const char *points)
{
    put(document, "\"");
    put(document, channel);
    put(document, "\":{\"widths\":[");
    put(document, widths);
    put(document, "],\"points\":[");
    put(document, points);
    put(document, "]}");
}

static void put_curves(struct document *document, const char *widths, const char *points)
{
    put(document, ",\"tone_curve\":{");
    put_curve(document, "red", widths, points);
    put(document, ",");
    put_curve(document, "green", widths, points);
    put(document, ",");
    put_curve(document, "blue", widths, points);
    put(document, "}");
}

static void put_live(struct document *document, const char *points)
{
    put(document, ",\"live\":{\"matrix\":[" MATRIX "],\"red\":[");
    put(document, points);
    put(document, "],\"green\":[");
    put(document, points);
    put(document, "],\"blue\":[");
    put(document, points);
    put(document, "]}");
}

static void end_document(struct document *document)
{
    put(document, "}");
}

static int read_document(struct document *document, struct FM_LutJsn *fields)
{
    return FM_LutJsn_read(document->text, document->length, fields);
}

static void expect_valid(struct document *document, int mode)
{
    struct FM_LutJsn fields;
    int stripped = read_document(document, &fields);
    assert(stripped > 0);
    assert(fields.mode == mode);
}

static void expect_broken(struct document *document)
{
    struct FM_LutJsn fields;
    assert(read_document(document, &fields) < 0);
}

static void names(void)
{
    char text[LUT_NAME_BYTES];
    char short_name[LUT_SHORT_BYTES];

    assert(FM_Lut_file_kind("K2383.JSN") == LUT_FILE_JSN);
    assert(FM_Lut_file_kind("K2383.js4") == LUT_FILE_JS4);
    assert(FM_Lut_file_kind("K2383.LU4") == LUT_FILE_LU4);
    assert(FM_Lut_file_kind("K2383.CUB") == LUT_FILE_CUB);
    assert(FM_Lut_file_kind("K2383.LUT") == LUT_FILE_LUT);
    assert(FM_Lut_file_kind("README.TXT") == LUT_FILE_OTHER);
    assert(FM_Lut_file_kind("NOEXT") == LUT_FILE_OTHER);

    assert(FM_Lut_stem(text, sizeof text, "k2383.jsn") == 5);
    assert(strcmp(text, "K2383") == 0);

    FM_Lut_short_from_name(short_name, sizeof short_name, "Kodak 2383");
    assert(strcmp(short_name, "2383") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "Amber Evening");
    assert(strcmp(short_name, "AMBER") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "ETERNA");
    assert(strcmp(short_name, "ETERNA") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "Rec.709 Fade");
    assert(strcmp(short_name, "709") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "C3 Print Test");
    assert(strcmp(short_name, "C3") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "Coastal Haze");
    assert(strcmp(short_name, "COASTA") == 0);      /* first word, six characters */
    FM_Lut_short_from_name(short_name, sizeof short_name, "");
    assert(strcmp(short_name, "LUT") == 0);
    FM_Lut_short_from_name(short_name, sizeof short_name, "  -  ");
    assert(strcmp(short_name, "LUT") == 0);

    assert(FM_Lut_input_from_text("F-LOG") == LUT_INPUT_FLOG);
    assert(FM_Lut_input_from_text("f-log") == LUT_INPUT_FLOG);
    assert(FM_Lut_input_from_text("LOG C3") == LUT_INPUT_LOGC3);
    assert(FM_Lut_input_from_text("LOGC3") == LUT_INPUT_LOGC3);
    assert(FM_Lut_input_from_text("REC.709") == LUT_INPUT_REC709);
    assert(FM_Lut_input_from_text("709") == LUT_INPUT_REC709);
    assert(FM_Lut_input_from_text("sRGB") == -1);

    {
        struct lut_entry a, b;
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        strcpy(a.name, "Zulu");
        strcpy(b.name, "alpha");
        strcpy(a.path, "ZULU");
        strcpy(b.path, "ALPHA");
        assert(FM_Lut_compare(&a, &b) > 0);          /* case-insensitive name order */
        strcpy(a.group, "PRINT");
        assert(FM_Lut_compare(&a, &b) > 0);          /* no group sorts first */
        strcpy(b.group, "creative");
        assert(FM_Lut_compare(&a, &b) > 0);          /* PRINT after creative */
        strcpy(a.group, "creative");                 /* same group: name decides */
        strcpy(a.name, "alpha");
        strcpy(a.path, "CREATIVE\\ALPHA");
        strcpy(b.path, "CREATIVE\\BETA");
        assert(FM_Lut_compare(&a, &b) < 0);          /* path breaks the tie */
    }
}

static void cube(void)
{
    static const char f_log[] =
        "# INPUT F-LOG\nTITLE \"Kodak 2383\"\nLUT_3D_SIZE 33\nDOMAIN_MIN 0 0 0\n";
    static const char log_c3[] = "TITLE 'C3 Print Test'\nLUT_1D_SIZE 4096\n# INPUT LOG C3\n";
    static const char oversized[] = "LUT_3D_SIZE 129\n";
    static const char no_size[] = "TITLE \"Nothing\"\n0 0 0\n";
    static const char rec709[] = "TITLE \"Rec.709 Fade\"\nLUT_3D_SIZE 17\n";
    static const char plain[] = "TITLE \"Studio Neutral\"\nLUT_3D_SIZE 65\n";
    struct FM_LutCube header;

    FM_LutCube_read(&header, f_log, (int)strlen(f_log));
    assert(header.have_size && header.size == 33 && !header.one_d);
    assert(header.input == LUT_INPUT_FLOG);
    assert(strcmp(header.title, "Kodak 2383") == 0);

    FM_LutCube_read(&header, log_c3, (int)strlen(log_c3));
    assert(header.one_d);
    assert(header.input == LUT_INPUT_LOGC3);

    FM_LutCube_read(&header, oversized, (int)strlen(oversized));
    assert(header.size == 129);

    FM_LutCube_read(&header, no_size, (int)strlen(no_size));
    assert(!header.have_size);

    FM_LutCube_read(&header, rec709, (int)strlen(rec709));
    assert(header.input == LUT_INPUT_REC709);

    FM_LutCube_read(&header, plain, (int)strlen(plain));
    assert(header.input == LUT_INPUT_UNKNOWN);
    assert(header.size == 65);
}

static void duplicate_labels(void)
{
    struct lut_entry group[] = {
        {.short_name = "STUDIO"},
        {.short_name = "studio"},
        {.short_name = "STUDI2"},
        {.short_name = "STUDIO"},
    };
    FM_Lut_unique_shorts(group, sizeof group / sizeof group[0]);
    assert(!strcmp(group[0].short_name, "STUDIO"));
    assert(!strcmp(group[1].short_name, "studi3"));
    assert(!strcmp(group[2].short_name, "STUDI2"));
    assert(!strcmp(group[3].short_name, "STUDI4"));

    struct lut_entry large[LUT_CATALOG_CAPACITY] = {0};
    for (unsigned int i = 0; i < LUT_CATALOG_CAPACITY; ++i)
        strcpy(large[i].short_name, "STUDIO");
    FM_Lut_unique_shorts(large, LUT_CATALOG_CAPACITY);
    assert(!strcmp(large[8].short_name, "STUDI9"));
    assert(!strcmp(large[9].short_name, "STUD10"));
    assert(!strcmp(large[63].short_name, "STUD64"));
}

static void jsn(void)
{
    char text[512];
    char document[] =
        "{\n  \"name\": \"Kodak 2383\",\n  \"short\": \"2383\",\n"
        "  \"description\": \"Warm print highlights.\",\n  \"input\": \"F-LOG\",\n"
        "  \"base\": \"provia\"\n}\n";
    struct FM_LutJsn fields;
    struct x70_json parsed;
    jsmntok_t tokens[64];
    int length, stripped;

    memcpy(text, document, sizeof document);
    length = (int)strlen(text);
    stripped = FM_LutJsn_read(text, length, &fields);
    assert(stripped > 0 && stripped < length);
    assert(fields.has_name && strcmp(fields.name, "Kodak 2383") == 0);
    assert(fields.has_short && strcmp(fields.short_name, "2383") == 0);
    assert(fields.has_description && strcmp(fields.description, "Warm print highlights.") == 0);
    assert(fields.has_input && fields.input == LUT_INPUT_FLOG);
    /* The remaining document is still strict JSON with the base member. */
    assert(FM_JsonParse(&parsed, text, stripped, tokens, 64, NULL) == 0);
    assert(x70_json_find(&parsed, 0, "base") >= 0);
    assert(x70_json_find(&parsed, 0, "short") < 0);
    assert(x70_json_find(&parsed, 0, "input") < 0);
    assert(x70_json_find(&parsed, 0, "name") >= 0);

    /* Without the two members the document is unchanged. */
    {
        char plain[] = "{\"name\":\"Plain\",\"base\":\"provia\"}";
        memcpy(text, plain, sizeof plain);
        stripped = FM_LutJsn_read(text, (int)strlen(text), &fields);
        assert(stripped == (int)strlen(text));
        assert(strcmp(text, plain) == 0);
        assert(fields.has_name && !fields.has_short && !fields.has_input);
        assert(fields.input == LUT_INPUT_UNKNOWN);
    }

    /* The last member case: the separating comma goes with the removed member. */
    {
        char tail[] = "{\"base\":\"provia\",\"short\":\"2383\"}";
        memcpy(text, tail, sizeof tail);
        stripped = FM_LutJsn_read(text, (int)strlen(text), &fields);
        assert(stripped > 0);
        assert(FM_JsonParse(&parsed, text, stripped, tokens, 64, NULL) == 0);
        assert(x70_json_find(&parsed, 0, "base") >= 0);
        assert(x70_json_find(&parsed, 0, "short") < 0);
    }

    /* Duplicate and wrongly typed catalog fields are a malformed document. */
    {
        char duplicate[] = "{\"name\":\"A\",\"name\":\"B\"}";
        memcpy(text, duplicate, sizeof duplicate);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    {
        char typed[] = "{\"short\": 2383}";
        memcpy(text, typed, sizeof typed);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    {
        char broken[] = "{\"name\":\"A\"";
        memcpy(text, broken, sizeof broken);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    /* Only film document members are accepted, and string members are strings. */
    {
        char unknown[] = "{\"name\":\"A\",\"look\":1}";
        memcpy(text, unknown, sizeof unknown);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    {
        char duplicate_base[] = "{\"base\":\"provia\",\"base\":\"eterna\"}";
        memcpy(text, duplicate_base, sizeof duplicate_base);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    {
        char typed_base[] = "{\"base\": 3}";
        memcpy(text, typed_base, sizeof typed_base);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) < 0);
    }
    /* An unknown input name stays unknown instead of failing the document. */
    {
        char unknown[] = "{\"name\":\"A\",\"input\":\"AdobeRGB\"}";
        memcpy(text, unknown, sizeof unknown);
        assert(FM_LutJsn_read(text, (int)strlen(text), &fields) > 0);
        assert(!fields.has_input && fields.input == LUT_INPUT_UNKNOWN);
    }
}

/* A prepared document's new members: the mode, its still curves and the
 * optional live fit, plus the residual default and the unknown mode. */
static void prepared_modes(void)
{
    struct document document;
    struct FM_LutJsn fields;
    struct x70_json parsed;
    static jsmntok_t tokens[512];
    char points[256];
    int stripped;

    points_body(points, (int)sizeof points, 28, 27 * 585);

    /* still-n: the native three channel curves, the matrix and a live fit. */
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, WIDTHS, points);
    put_live(&document, points);
    end_document(&document);
    stripped = read_document(&document, &fields);
    assert(stripped > 0);
    assert(stripped == document.length);           /* nothing to strip here */
    assert(fields.mode == LUT_MODE_STILL_N);
    assert(fields.has_name && strcmp(fields.name, "Still One") == 0);
    /* The document is still strict JSON for the engine's parser, and the new
     * members are where it looks for them. */
    assert(FM_JsonParse(&parsed, document.text, stripped, tokens, 512, NULL) == 0);
    assert(x70_json_find(&parsed, 0, "mode") >= 0);
    assert(x70_json_find(&parsed, 0, "tone_curve") >= 0);
    assert(x70_json_find(&parsed, 0, "live") >= 0);
    assert(x70_json_find(&parsed, 0, "matrix") >= 0);

    /* hardware: V2's channel curves, and the rank-one mono document without
     * any curve, are both complete. */
    begin_document(&document, "hardware", MATRIX);
    put_curves(&document, WIDTHS, points);
    end_document(&document);
    expect_valid(&document, LUT_MODE_HARDWARE);
    begin_document(&document, "hardware", MATRIX);
    end_document(&document);
    expect_valid(&document, LUT_MODE_HARDWARE);
    /* hardware with only the shared (combined) curve uses no channel curve. */
    begin_document(&document, "hardware", MATRIX);
    put(&document, ",\"tone_curve\":{\"combined\":{\"widths\":[" WIDTHS "],\"points\":[");
    put(&document, points);
    put(&document, "]}}");
    end_document(&document);
    expect_valid(&document, LUT_MODE_HARDWARE);

    /* No mode member is the schema's residual default. */
    begin_document(&document, NULL, MATRIX);
    end_document(&document);
    expect_valid(&document, LUT_MODE_RESIDUAL);
    /* "residual" spelled out is the same. */
    begin_document(&document, "residual", MATRIX);
    end_document(&document);
    expect_valid(&document, LUT_MODE_RESIDUAL);
    /* An empty live object carries no fit. */
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"live\":{}");
    end_document(&document);
    expect_valid(&document, LUT_MODE_RESIDUAL);

    /* A mode the engine does not know is unreadable, whatever follows. */
    begin_document(&document, "matrix", MATRIX);
    put_curves(&document, WIDTHS, points);
    end_document(&document);
    assert(read_document(&document, &fields) < 0);
    assert(fields.mode == LUT_MODE_UNKNOWN);
    begin_document(&document, "still", MATRIX);
    end_document(&document);
    assert(read_document(&document, &fields) < 0);
    assert(fields.mode == LUT_MODE_UNKNOWN);
    /* The enum names are exact, as the schema's codec compares them. */
    begin_document(&document, "Hardware", MATRIX);
    end_document(&document);
    expect_broken(&document);
    /* "mode" is a string member. */
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"mode\":1");
    end_document(&document);
    expect_broken(&document);
}

/* The engine's still-n and hardware V2 curve rules. */
static void still_rules(void)
{
    struct document document;
    char points[256], widths[32];

    points_body(points, (int)sizeof points, 28, 27 * 585);
    strcpy(widths, WIDTHS);

    /* still-n needs the nine-entry matrix. */
    begin_document(&document, "still-n", NULL);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    /* A matrix of eight entries is not the engine's matrix. */
    begin_document(&document, "still-n", "1024,0,0,0,1024,0,0,0");
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    /* A Q10 matrix value out of range is refused. */
    begin_document(&document, "still-n", "1024,0,0,0,1024,0,0,0,4096");
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);

    /* Both a short and an oversized curve are malformed. */
    points_body(points, (int)sizeof points, 27, 26 * 585);
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    points_body(points, (int)sizeof points, 28, 27 * 585);
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_valid(&document, LUT_MODE_STILL_N);

    /* The width exponents are the native ones, in order. */
    strcpy(widths, "2,2,3,4,5,5,5,6,7");
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    strcpy(widths, "3,2,3,4,5,5,5,6,6");
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);

    /* The points are u14 and rising. */
    strcpy(widths, WIDTHS);
    points_body(points, (int)sizeof points, 28, 16384);
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    points_body(points, (int)sizeof points, 28, 0);
    begin_document(&document, "still-n", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);

    /* All three channel curves are needed; one alone is refused. */
    points_body(points, (int)sizeof points, 28, 27 * 585);
    begin_document(&document, "still-n", MATRIX);
    put(&document, ",\"tone_curve\":{");
    put_curve(&document, "red", WIDTHS, points);
    put(&document, ",");
    put_curve(&document, "green", WIDTHS, points);
    put(&document, "}");
    end_document(&document);
    expect_broken(&document);
    /* An unknown curve member is not part of the schema. */
    begin_document(&document, "still-n", MATRIX);
    put(&document, ",\"tone_curve\":{");
    put_curve(&document, "red", WIDTHS, points);
    put(&document, ",");
    put_curve(&document, "green", WIDTHS, points);
    put(&document, ",");
    put_curve(&document, "blue", WIDTHS, points);
    put(&document, ",\"mix\":1}");
    end_document(&document);
    expect_broken(&document);

    /* hardware's channel curves follow the same rules. */
    strcpy(widths, "2,2,3,4,5,5,5,6,7");
    begin_document(&document, "hardware", MATRIX);
    put_curves(&document, widths, points);
    end_document(&document);
    expect_broken(&document);
    begin_document(&document, "hardware", NULL);
    put_curves(&document, WIDTHS, points);
    end_document(&document);
    expect_broken(&document);
}

/* The optional live fit: one Q10 matrix and three u14 curves, all or none. */
static void live_rules(void)
{
    struct document document;
    char points[256];

    points_body(points, (int)sizeof points, 28, 27 * 585);

    /* The four members come together. */
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"live\":{\"matrix\":[" MATRIX "]}");
    end_document(&document);
    expect_broken(&document);
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"live\":{\"matrix\":[" MATRIX "],\"red\":[");
    put(&document, points);
    put(&document, "],\"green\":[");
    put(&document, points);
    put(&document, "]}");
    end_document(&document);
    expect_broken(&document);

    /* A short curve or an out-of-range point is malformed. */
    points_body(points, (int)sizeof points, 27, 26 * 585);
    begin_document(&document, NULL, MATRIX);
    put_live(&document, points);
    end_document(&document);
    expect_broken(&document);
    points_body(points, (int)sizeof points, 28, 16384);
    begin_document(&document, NULL, MATRIX);
    put_live(&document, points);
    end_document(&document);
    expect_broken(&document);

    /* A matrix of ten entries is not the engine's three by three. */
    points_body(points, (int)sizeof points, 28, 27 * 585);
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"live\":{\"matrix\":[" MATRIX ",0],\"red\":[");
    put(&document, points);
    put(&document, "],\"green\":[");
    put(&document, points);
    put(&document, "],\"blue\":[");
    put(&document, points);
    put(&document, "]}");
    end_document(&document);
    expect_broken(&document);

    /* Unknown members are refused, as the schema's additionalProperties are. */
    begin_document(&document, NULL, MATRIX);
    put(&document, ",\"live\":{\"matrix\":[" MATRIX "],\"red\":[");
    put(&document, points);
    put(&document, "],\"green\":[");
    put(&document, points);
    put(&document, "],\"blue\":[");
    put(&document, points);
    put(&document, "],\"gain\":1}");
    end_document(&document);
    expect_broken(&document);
}

int main(void)
{
    names();
    duplicate_labels();
    cube();
    jsn();
    prepared_modes();
    still_rules();
    live_rules();
    puts("catalog logic passed");
    return 0;
}
