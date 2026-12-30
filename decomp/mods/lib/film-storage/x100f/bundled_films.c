/* The SD card's films on the X100F 2.12, which reads them from one bundle: FILM SIMULATION choices after the added
 * films (card-films README.md "X100F 2.12").
 *
 * No file is read here. This body reads every document through lib/settings (one job at a time, its idle gate, the
 * capture contract), and the films reach it the way the recipe files do: make-recipes-bundle.command puts each
 * FUJIMOD/FILMS/NNN*.JSN, unchanged, into FUJIMOD/RECIPES.JSN as {"file": "NNNXXXXX.JSN", "film": {film}} (films first,
 * in file-ID order), and recipes' bundle decode hands each such entry here (FM_FilmBundle_entry), one step per settings
 * tick: resolve the "xprocessor-pro" layer, parse, convert. Each step is well under 1 ms (the refit of one 28-point
 * curve is the largest, about 0.1 M instructions).
 *
 * Conversion to this body's film stage (X100F research notes (filmcal): the X70 -> X100F mapping of the Classic Negative
 * quick win):
 * - matrix (Q10, row order): K(X70 -> X100F) . M, each row rounded to keep its sum (cross_camera.py's rounding). K is
 *   the six-film mapping (PROVIA, ASTIA, Velvia, PRO Neg. Std/Hi, Classic Chrome; rows sum to 1), here in Q14, the one
 *   that turns the X70's 212 matrix into calibrated_films.json's Classic Negative exactly;
 * - chroma: the X70's order (CrCr, CrCb, CbCr, CbCb) -> this body's store order [c0, c3, c1, c2], the Cr row x 0.7611
 *   and the Cb row x 0.9280 (the mean CrCr / CbCb ratios of the shared films);
 * - tone curve: y -> T_X100F(T_X70^-1(y)) through the two PROVIA curves (the 94-point table below, from the quick
 *   win's 212 pair), refitted onto this body's segment exponents 2,2,3,4,5,5,5,6,6 (least squares per segment, as
 *   generate.py fits the X100VI curves). One curve, all three tone slots, as the X70 applies it (the X70 develops no
 *   per-channel card curve; `red`/`green`/`blue`, `preview` and per-film `table`s are ignored, as on the X70 and X-T20);
 * - luma bands (bounds, shift, gain): as given, the X100VI's own bands use the same layout on this body.
 * A group the file leaves out comes from its `base`: a stock base keeps that film's stock processing (its slot, matrix,
 * chroma, curve or bands: XT20_KEEP_*, `base` = its stored value), an added base (ETERNA .. LEICA X) its recipe here.
 *
 * Built-in IDs: the X70 compiles 208..211 (ACROS) and 213 (LEICA X) in. This body has stock ACROS and film-sims' own
 * LEICA X (stored 24), so a card file with one of those IDs that is the built-in (named ACROS... / LEICA X) is left out,
 * as the X70 ignores a card copy of a built-in; any other card file of that ID loads. Recipes naming 208-211 / 213 keep
 * resolving to those films (recipes/xpp fields.c). Files whose name is not NNN*.JSN with NNN 200..215 are left out; of
 * two entries with one ID the first loads (the bundle holds one entry per file).
 */
#include <string.h>
#include "x70mod.h"
#include "x70_json.h"
#include "film_cards_xpp.h"
#include "fm_film_records.h"

#if defined(XPP_FILM_CARDS) && XPP_FILM_CARDS > 0
#ifndef X70_SETTINGS_PROCESSOR
#define X70_SETTINGS_PROCESSOR "xprocessor-pro"
#endif
#define TEXT_MAX 4096                   /* the X70's FILM_TEXT_SIZE */
#define TOKENS 256
#define FIRST_ID 200
#define LAST_ID 215

/* Diagnostics (tests): entries seen, loaded, refused (with the last reason), curves refitted. */
X70_SHARED volatile unsigned int card_films_seen, card_films_loaded, card_films_refused, card_films_refits;
X70_SHARED volatile int card_films_last_error;
X70_SHARED volatile unsigned int card_films_ids_taken;   /* bit id - 200 */

static char effective[TEXT_MAX];
static jsmntok_t tokens[TOKENS];
static struct film_card_film film;
static int resolved_length;
enum { STEP_RESOLVE, STEP_PARSE, STEP_CONVERT };
static struct { const char *text; int length, step; char file[FILM_CARD_FILE_MAX + 1]; } at;

/* The X70 film as read (before conversion). */
static struct {
    int base, icon, has_matrix, has_chroma, has_curve, has_luma;
    int matrix[9], chroma[4], widths[9], points[28], bounds[4], shift[5], gain[5];
} raw;

static int file_id(const char *name)
{
    int n = (int)strlen(name), i;
    if (n < 7 || n > 12) return -1;
    for (i = 0; i < 3; ++i) if (name[i] < '0' || name[i] > '9') return -1;
    i = (name[0] - '0') * 100 + (name[1] - '0') * 10 + name[2] - '0';
    if (strcmp(name + n - 4, ".JSN") && strcmp(name + n - 4, ".JSO")) return -1;
    return i >= FIRST_ID && i <= LAST_ID ? i : -1;
}

/* ---- parse ---- */
static int ints(const struct x70_json *json, int token, int *out, int count, int low, int high)
{
    int i, n = 0, v;
    if (token < 0 || tokens[token].type != JSMN_ARRAY || tokens[token].size != count) return -1;
    for (i = token + 1; n < count; i = x70_json_next(json, i), ++n) {
        if (x70_json_integer(json, i, &v) < 0 || v < low || v > high) return -1;
        out[n] = v;
    }
    return 0;
}
static int child(const struct x70_json *json, int object, const char *key)
{
    return object < 0 || tokens[object].type != JSMN_OBJECT ? -1 : x70_json_find(json, object, key);
}
static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
/* The description as up to three preview lines of FILM_DESCRIPTION_WIDTH (22): words wrap, a '\n' starts a line, ASCII
 * only (as document.c's lines), joined by '\n' for the menu's description text. */
enum { WIDTH = 22 };
static char lines[3][WIDTH + 1];
static void preview(const char *text, char *out)
{
    int line = 0, len = 0, space = -1, i, j, n = 0;
    for (i = 0; text[i]; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\n') { lines[line][len] = 0; if (++line == 3) goto done; len = 0; space = -1; continue; }
        if (c < 32 || (c & 192) == 128) continue;
        if (c >= 128) c = '?';
        if (c == ' ' && len == 0) continue;
        if (len == WIDTH) {
            int moved = space < 0 ? 0 : len - space - 1;
            if (c == ' ') { lines[line][len] = 0; if (++line == 3) goto done; len = 0; space = -1; continue; }
            lines[line][space < 0 ? len : space] = 0;
            if (++line == 3) goto done;
            for (j = 0; j < moved; ++j) lines[line][j] = lines[line - 1][space + 1 + j];
            len = moved;
            space = -1;
        }
        if (c == ' ') space = len;
        lines[line][len++] = (char)c;
    }
    if (len) { lines[line][len] = 0; ++line; }
done:
    for (i = 0; i < line; ++i) {
        if (i) out[n++] = '\n';
        for (j = 0; lines[i][j] && n < FILM_CARD_DETAIL_MAX - 1; ++j) out[n++] = lines[i][j];
    }
    out[n] = 0;
}
static int parse(const char *text, int length)
{
    struct x70_json json;
    char word[64];
    int t, curve, combined, luma, n, i;
    memset(&raw, 0, sizeof raw);
    memset(&film, 0, sizeof film);
    if (x70_json_parse(&json, text, length, tokens, TOKENS) < 0 || tokens[0].type != JSMN_OBJECT) return -2;
    if ((t = x70_json_find(&json, 0, "name")) < 0 || x70_json_string(&json, t, film.name, sizeof film.name) <= 0)
        return -5;
    for (i = 0; film.name[i]; ++i) film.name[i] = upper(film.name[i]);   /* film names are ALL CAPS  */
    if ((t = x70_json_find(&json, 0, "base")) < 0 || (n = x70_json_string(&json, t, word, sizeof word)) <= 0 ||
        (raw.base = film_card_slug_index(word, (int)strlen(word))) < 0)
        return -3;
    raw.icon = -1;
    if ((t = x70_json_find(&json, 0, "icon")) >= 0 && x70_json_string(&json, t, word, sizeof word) > 0)
        raw.icon = film_card_slug_index(word, (int)strlen(word));    /* custom / unknown: the base's (stock) icon */
    if (raw.icon < 0) raw.icon = raw.base;
    film.detail[0] = 0;
    if ((t = x70_json_find(&json, 0, "description")) >= 0) {
        static char description[512];
        if (x70_json_string(&json, t, description, sizeof description) >= 0) preview(description, film.detail);
    }
    if ((t = x70_json_find(&json, 0, "matrix")) >= 0) {
        if (ints(&json, t, raw.matrix, 9, -4096, 4095)) return -2;
        raw.has_matrix = 1;
    }
    if ((t = x70_json_find(&json, 0, "chroma")) >= 0) {
        if (ints(&json, t, raw.chroma, 4, -4096, 4095)) return -2;
        raw.has_chroma = 1;
    }
    if ((luma = x70_json_find(&json, 0, "luma")) >= 0) {
        if (ints(&json, child(&json, luma, "bounds"), raw.bounds, 4, 0, 255) ||
            ints(&json, child(&json, luma, "shift"), raw.shift, 5, -4096, 4095) ||
            ints(&json, child(&json, luma, "gain"), raw.gain, 5, 0, 4095)) return -2;
        for (i = 1; i < 4; ++i) if (raw.bounds[i] < raw.bounds[i - 1]) return -2;
        raw.has_luma = 1;
    }
    if ((curve = x70_json_find(&json, 0, "tone_curve")) >= 0 && (combined = child(&json, curve, "combined")) >= 0 &&
        child(&json, combined, "points") >= 0) {
        int total = 0;
        if (ints(&json, child(&json, combined, "widths"), raw.widths, 9, 0, 8) ||
            ints(&json, child(&json, combined, "points"), raw.points, 28, 0, 16383)) return -6;
        for (i = 0; i < 9; ++i) total += 1 << raw.widths[i];
        if (total != 256) return -6;
        raw.has_curve = 1;
    }
    return 0;
}

/* ---- conversion (see the head comment) ---- */
static const short K[3][3] = { {12556, 3065, 763}, {-681, 15817, 1248}, {-168, 1150, 15402} };   /* Q14 */
enum { CR_SCALE = 12470, CB_SCALE = 15204 };          /* Q14: 0.7611, 0.9280 */
/* T_X100F(T_X70^-1(y)) (u14), from the X70 212 curve and its X100F port (calibrated_films.json): every 32 below 1024,
 * where it bends most, then every 256 (the last point is y = 16384). Linear between points: within 6 u14 of the curve. */
static const unsigned short toe[33] = {
    0, 50, 117, 194, 278, 363, 448, 528, 598, 667, 734, 798, 857, 911, 961, 1005, 1045, 1081, 1113, 1141, 1170, 1199,
    1227, 1256, 1284, 1313, 1341, 1369, 1397, 1424, 1452, 1479, 1506 };
static const unsigned short body[61] = {
    1506, 1717, 1929, 2153, 2379, 2605, 2833, 3061, 3290, 3525, 3761, 3998, 4236, 4475, 4714, 4954, 5193, 5432, 5670,
    5909, 6153, 6398, 6644, 6890, 7137, 7384, 7633, 7881, 8131, 8381, 8631, 8882, 9134, 9386, 9639, 9892, 10146, 10400,
    10656, 10913, 11170, 11426, 11684, 11941, 12199, 12456, 12714, 12973, 13234, 13496, 13757, 14019, 14280, 14541,
    14803, 15065, 15328, 15592, 15856, 16120, 16377 };

static int round_q14(long long v) { return (int)(v >= 0 ? (v + 8192) >> 14 : -((-v + 8192) >> 14)); }
static int clamp13(int v) { return v < -4096 ? -4096 : v > 4095 ? 4095 : v; }
static void map_matrix(const int *in, short *out)
{
    int r, c, k;
    for (r = 0; r < 3; ++r) {
        long long row[3], sum = 0;
        int q[3], qs = 0, big = 0, want;
        for (c = 0; c < 3; ++c) {
            row[c] = 0;
            for (k = 0; k < 3; ++k) row[c] += (long long)K[r][k] * in[3 * k + c];
            sum += row[c];
            q[c] = round_q14(row[c]);
            qs += q[c];
            if ((row[c] < 0 ? -row[c] : row[c]) > (row[big] < 0 ? -row[big] : row[big])) big = c;
        }
        want = round_q14(sum);
        q[big] += want - qs;                /* the row keeps its (rounded) sum */
        for (c = 0; c < 3; ++c) out[3 * r + c] = (short)clamp13(q[c]);
    }
}
static void map_chroma(const int *in, short *out)
{
    out[0] = (short)clamp13(round_q14((long long)in[0] * CR_SCALE));
    out[1] = (short)clamp13(round_q14((long long)in[3] * CB_SCALE));
    out[2] = (short)clamp13(round_q14((long long)in[1] * CR_SCALE));
    out[3] = (short)clamp13(round_q14((long long)in[2] * CB_SCALE));
}

/* refit (lib/films xpp/cards.c's, with the transfer applied to the source curve) */
static const unsigned char standard[9] = { 2, 2, 3, 4, 5, 5, 5, 6, 6 };
static long long divide(long long a, long long b)
{
    unsigned long long n = a < 0 ? -(unsigned long long)a : (unsigned long long)a, q = 0, r = 0;
    int bit;
    for (bit = 63; bit >= 0; --bit) {
        r = r << 1 | ((n >> bit) & 1);
        if (r >= (unsigned long long)b) { r -= (unsigned long long)b; q |= 1ull << bit; }
    }
    return a < 0 ? -(long long)q : (long long)q;
}
/* The source curve at x (Q16 of the 256-wide domain), Q4. */
static long long evaluate(const int *exponents, const int *points, long long x)
{
    long long start = 0, s, u;
    unsigned int i;
    for (i = 0; i < 9; ++i) {
        long long width = 1ll << exponents[i];
        if (x < (start + width) << 16 || i == 8) {
            const int *p = points + 3 * i;
            s = (x - (start << 16)) >> (1 + exponents[i]);
            if (s < 0) s = 0;
            if (s > 32768) s = 32768;
            u = 32768 - s;
            return (u * u * u * p[0] + 3 * u * u * s * p[1] + 3 * u * s * s * p[2] +
                    s * s * s * p[3] + (1ll << 40)) >> 41;
        }
        start += width;
    }
    return 0;
}
/* T at a Q4 value (piecewise linear over the tables above), Q4. */
static long long transferred(long long y4)
{
    long long y = y4 < 0 ? 0 : y4 > 16384 * 16 ? 16384 * 16 : y4, f, a, b;
    unsigned int j;
    if (y < 1024 * 16) {                                /* toe: 32 * 16 per step */
        j = (unsigned int)(y >> 9); f = y & 511;
        a = toe[j]; b = toe[j + 1];
        return a * 16 + (((b - a) * 16 * f) >> 9);
    }
    y -= 1024 * 16;
    j = (unsigned int)(y >> 12); f = y & 4095;          /* 256 * 16 per step */
    if (j >= 60) return (long long)body[60] * 16;
    a = body[j]; b = body[j + 1];
    return a * 16 + (((b - a) * 16 * f) >> 12);
}
static long long source(long long x) { return transferred(evaluate(raw.widths, raw.points, x)); }
static unsigned short clamp14(long long v) { return (unsigned short)(v < 0 ? 0 : v > 16383 ? 16383 : v); }
#define SAMPLES 64
static void refit(unsigned short *out)
{
    long long start = 0;
    unsigned int i, j;
    out[0] = clamp14((source(0) + 8) >> 4);
    for (i = 0; i < 9; ++i) {
        long long width = 1ll << standard[i], aa = 0, ab = 0, bb = 0, ay = 0, by = 0, det, p0, p3;
        p0 = out[3 * i];
        p3 = clamp14((source((start + width) << 16) + 8) >> 4);
        for (j = 1; j <= SAMPLES; ++j) {
            long long s = (unsigned int)(j * 32768u) / (SAMPLES + 1), u = 32768 - s;
            long long a = (3 * u * u * s) >> 30, b = (3 * u * s * s) >> 30;
            long long y = source((start << 16) + 2 * width * s) - ((u * u * u * p0 + s * s * s * p3) >> 41);
            aa += a * a; ab += a * b; bb += b * b; ay += a * y; by += b * y;
        }
        aa >>= 8; ab >>= 8; bb >>= 8; ay >>= 8; by >>= 8;
        det = (aa * bb - ab * ab) >> 11;
        if (det > 0) {
            long long c1 = ay * bb - by * ab, c2 = by * aa - ay * ab;
            out[3 * i + 1] = clamp14(divide(2 * c1 + (c1 < 0 ? -det : det), 2 * det));
            out[3 * i + 2] = clamp14(divide(2 * c2 + (c2 < 0 ? -det : det), 2 * det));
        } else {
            out[3 * i + 1] = (unsigned short)p0;
            out[3 * i + 2] = (unsigned short)p3;
        }
        out[3 * i + 3] = (unsigned short)p3;
        start += width;
    }
}

static void convert(void)
{
    struct xt20_film_recipe *r = &film.recipe;
    unsigned int base = film_card_slugs[raw.base].stored, i;
    memset(r, 0, sizeof *r);
    if (base >= 18 && base < 18 + XT20_FILM_COUNT) {
        *r = xt20_film_recipes[base - 18];          /* an added base: its recipe, then the file's groups */
    } else {
        r->keep = XT20_KEEP_SLOT | XT20_KEEP_MATRIX | XT20_KEEP_CHROMA | XT20_KEEP_CURVE | XT20_KEEP_LUMA;
        r->base = (unsigned char)base;              /* its stock slot, and what the file leaves out */
        for (i = 0; i < 5; ++i) r->gains[i] = 256;
    }
    r->value = (unsigned char)(XPP_FILM_CARD_FIRST_STORED);   /* informational: the slot's code is cards.c's */
    if (raw.has_matrix) { map_matrix(raw.matrix, r->matrix); r->keep &= (unsigned char)~XT20_KEEP_MATRIX; }
    if (raw.has_chroma) { map_chroma(raw.chroma, r->chroma); r->keep &= (unsigned char)~XT20_KEEP_CHROMA; }
    if (raw.has_luma) {
        int neutral = 1;
        for (i = 0; i < 4; ++i) r->bounds[i] = (unsigned char)raw.bounds[i];
        for (i = 0; i < 5; ++i) {
            r->corrections[i] = (short)raw.shift[i];
            r->gains[i] = (unsigned short)raw.gain[i];
            neutral &= raw.shift[i] == 0 && raw.gain[i] == 256;
        }
        r->luma = !neutral;
        r->keep &= (unsigned char)~XT20_KEEP_LUMA;
    }
    if (raw.has_curve) {
        refit(r->points);
        r->channels = 0;                            /* one curve in all three slots, as the X70 */
        r->keep &= (unsigned char)~XT20_KEEP_CURVE;
        ++card_films_refits;
    }
}

/* Built-in copies (see the head comment): ID 208..211 named ACROS..., 213 named LEICA X. */
static int builtin_copy(int id)
{
    if (id >= 208 && id <= 211) return !strncmp(film.name, "ACROS", 5);
    return id == 213 && !strcmp(film.name, "LEICA X");
}

/* ---- the lists ---- */
static bool offered;
/* From the next read of the bundle on, which empties the lists first. */
void FM_FilmRecords_offer(bool now) { offered = now; }

/* ---- recipes/xpp's bundle decode (lib/settings timer) ---- */
void FM_FilmBundle_begin(void)
{
    film_cards_begin();
    card_films_ids_taken = 0;
    at.text = 0;
}
void FM_FilmBundle_end(void)
{
    film_cards_done();
    at.text = 0;
}
static int refuse(int error)
{
    ++card_films_refused;
    card_films_last_error = error;
    at.text = 0;
    return 0;
}
/* One "film" entry of RECIPES.JSN: -16 to be called again with the same entry (one step per call), 0 when it is done
 * (loaded or left out). The text stays in place until then (the document is still being read). */
int FM_FilmBundle_entry(const char *file, const char *text, int length)
{
    int id, n;
    if (!offered) return 0;
    if (at.text != text || at.length != length || strcmp(at.file, file)) {
        at.text = text;
        at.length = length;
        at.step = STEP_RESOLVE;
        for (n = 0; file[n] && n < FILM_CARD_FILE_MAX; ++n) at.file[n] = file[n];
        at.file[n] = 0;
        ++card_films_seen;
        id = file_id(at.file);
        if (id < 0) return refuse(-1);
        if (card_films_ids_taken & 1u << (id - FIRST_ID)) return refuse(-17);   /* a second entry of the ID */
        if (length <= 0 || length >= TEXT_MAX) return refuse(-2);
    }
    switch (at.step) {
    case STEP_RESOLVE:
        n = x70_json_resolve(text, length, X70_SETTINGS_PROCESSOR, effective, sizeof effective);
        if (n == -16) return -16;                   /* the JSON workspace is busy: this step again */
        if (n < 0) return refuse(-2);
        resolved_length = n;
        at.step = STEP_PARSE;
        return -16;
    case STEP_PARSE:
        n = parse(effective, resolved_length);
        if (n) return refuse(n);
        id = file_id(at.file);
        if (builtin_copy(id)) return refuse(-18);
        at.step = STEP_CONVERT;
        return -16;
    default:
        id = file_id(at.file);
        convert();
        strcpy(film.file, at.file);
        film.id = (unsigned short)id;
        film.icon = (signed char)raw.icon;
        if (film_cards_add(&film) < 0) return refuse(-28);   /* more films than slots: the lowest IDs load */
        card_films_ids_taken |= 1u << (id - FIRST_ID);
        ++card_films_loaded;
        at.text = 0;
        return 0;
    }
}
#endif
