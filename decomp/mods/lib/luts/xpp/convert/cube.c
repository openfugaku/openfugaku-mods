#include "cube.h"

#include <float.h>
#include <string.h>

static int space(unsigned char c)
{
    return c == ' ' || c == '\t';
}

static int digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

static char *next_token(char **cursor)
{
    char *start = *cursor;
    while (space(*start))
        ++start;
    char *end = start;
    while (*end && !space(*end))
        ++end;
    if (*end)
        *end++ = 0;
    *cursor = end;
    return start;
}

/* Decimal input has no locale, libc conversion dependency, NaN or infinity.
 * Keep enough significant digits for a double intermediate. Digits beyond
 * that still change the scale when they precede the decimal point. */
static int decimal(const char *token, int integer, double *value)
{
    static const double powers[] = {
        1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256
    };
    int negative = *token == '-';
    if (negative || *token == '+')
        ++token;
    double mantissa = 0;
    int seen = 0, point = 0, significant = 0, scale = 0;
    for (; *token; ++token) {
        if (digit(*token)) {
            seen = 1;
            if (significant < 17 && (*token != '0' || significant)) {
                mantissa = mantissa * 10 + (*token - '0');
                ++significant;
                scale -= point;
            } else if (significant == 17) {
                scale += !point;
            } else {
                scale -= point;
            }
        } else if (*token == '_' && seen && digit(token[1]) && digit(token[-1])) {
            continue;
        } else if (*token == '.' && !point && !integer) {
            point = 1;
        } else {
            break;
        }
    }
    if (!seen)
        return 0;
    if ((*token == 'e' || *token == 'E') && !integer) {
        ++token;
        int minus = *token == '-';
        if (minus || *token == '+')
            ++token;
        if (!digit(*token))
            return 0;
        int exponent = 0;
        while (digit(*token)) {
            if (exponent < 1000)
                exponent = exponent * 10 + (*token - '0');
            ++token;
            if (*token == '_' && digit(token[1]))
                ++token;
        }
        scale += minus ? -exponent : exponent;
    }
    if (*token)
        return 0;
    if (!mantissa || scale < -340)
        mantissa = 0;
    else if (scale > 308)
        return 0;
    else {
        unsigned magnitude = scale < 0 ? (unsigned)-scale : (unsigned)scale;
        for (unsigned bit = 0; magnitude; ++bit, magnitude >>= 1)
            if (magnitude & 1)
                mantissa = scale < 0 ? mantissa / powers[bit] : mantissa * powers[bit];
    }
    if (mantissa > DBL_MAX)
        return 0;
    *value = negative ? -mantissa : mantissa;
    return 1;
}

static void title(char out[28], char *text, int truncated)
{
    while (space(*text))
        ++text;
    while (*text == '"')
        ++text;
    if (!truncated) {
        char *end = text + strlen(text);
        while (end > text && end[-1] == '"')
            --end;
        *end = 0;
    }
    unsigned n = 0;
    const unsigned char *p = (const unsigned char *)text;
    while (*p && n < 27) {
        unsigned char c = *p++;
        out[n++] = c >= 32 && c <= 126 ? (char)c : '?';
        if (c >= 0xc0)
            while ((*p & 0xc0) == 0x80)
                ++p;
    }
    out[n] = 0;
}

static enum FM_LutCubeError parse_line(struct FM_LutCube *cube, FM_LutCubeRow row,
                                       void *context, int *pause)
{
    cube->line[cube->used] = 0;
    char *tokens = cube->line;
    if (cube->first && cube->used >= 3 && !memcmp(tokens, "\xef\xbb\xbf", 3))
        tokens += 3;
    cube->first = 0;
    char *key = next_token(&tokens);
    if (!*key)
        return FM_LUT_CUBE_OK;
    if (!strcmp(key, "TITLE")) {
        title(cube->title, tokens, cube->overflow);
        return FM_LUT_CUBE_OK;
    }
    if (!strcmp(key, "LUT_1D_SIZE"))
        return FM_LUT_CUBE_1D;
    if (!strcmp(key, "LUT_3D_SIZE")) {
        double edge;
        char *arg = next_token(&tokens);
        if (cube->edge || cube->overflow || *next_token(&tokens) ||
            !decimal(arg, 1, &edge) || edge < 2 || edge > 65)
            return FM_LUT_CUBE_SIZE;
        cube->edge = (unsigned)edge;
        return FM_LUT_CUBE_OK;
    }
    int is_min = !strcmp(key, "DOMAIN_MIN");
    int is_max = !strcmp(key, "DOMAIN_MAX");
    int is_range = !strcmp(key, "LUT_3D_INPUT_RANGE");
    if (is_min || is_max || is_range) {
        for (int i = 0; i < (is_range ? 2 : 3); ++i) {
            double value;
            if (!decimal(next_token(&tokens), 0, &value) || value != (is_max || (is_range && i)))
                return FM_LUT_CUBE_DOMAIN;
        }
        return cube->overflow || *next_token(&tokens) ? FM_LUT_CUBE_DOMAIN : FM_LUT_CUBE_OK;
    }
    unsigned edge = cube->edge;
    if (!edge || cube->overflow || cube->rows >= edge * edge * edge)
        return FM_LUT_CUBE_DATA;
    float rgb[3];
    for (unsigned i = 0; i < 3; ++i) {
        double value;
        if (!decimal(i ? next_token(&tokens) : key, 0, &value) ||
            value >= 0x1.ffffffp127 || value <= -0x1.ffffffp127)
            return FM_LUT_CUBE_DATA;
        rgb[i] = (float)value;
    }
    if (*next_token(&tokens))
        return FM_LUT_CUBE_DATA;
    int action = row ? row(context, edge, cube->rows, rgb) : FM_LUT_CUBE_NEXT;
    if (action == FM_LUT_CUBE_STOP)
        return FM_LUT_CUBE_CALLBACK;
    ++cube->rows;
    *pause = action == FM_LUT_CUBE_PAUSE;
    return FM_LUT_CUBE_OK;
}

void FM_LutCube_init(struct FM_LutCube *cube)
{
    memset(cube, 0, sizeof *cube);
    cube->first = 1;
}

enum FM_LutCubeError FM_LutCube_feed_bounded(struct FM_LutCube *cube, const char *data,
                                            size_t length, size_t *consumed,
                                            FM_LutCubeRow row, void *context)
{
    int pause = 0;
    size_t i = 0;
    while (i < length && !cube->error && (!consumed || !pause)) {
        unsigned char c = data[i++];
        if (c == '\n' || c == '\r' || c == '\v' || c == '\f') {
            cube->error = parse_line(cube, row, context, &pause);
            cube->used = cube->space = cube->comment = cube->overflow = cube->title_line = 0;
        } else if (c == '#') {
            cube->comment = 1;
        } else if (!cube->comment) {
            if (space(c)) {
                if (cube->used == 5 && !memcmp(cube->line, "TITLE", 5))
                    cube->title_line = 1;
                if (cube->used && (!cube->space || cube->title_line) &&
                    cube->space < sizeof cube->line)
                    ++cube->space;
                continue;
            }
            if (!c) {
                cube->error = FM_LUT_CUBE_DATA;
                break;
            }
            while (cube->space && cube->used < sizeof cube->line - 1) {
                cube->line[cube->used++] = ' ';
                --cube->space;
            }
            if (cube->used < sizeof cube->line - 1)
                cube->line[cube->used++] = (char)c;
            else
                cube->overflow = 1;
        }
    }
    if (consumed)
        *consumed = i;
    return cube->error;
}

enum FM_LutCubeError FM_LutCube_feed(struct FM_LutCube *cube, const char *data,
                                    size_t length, FM_LutCubeRow row, void *context)
{
    return FM_LutCube_feed_bounded(cube, data, length, NULL, row, context);
}

enum FM_LutCubeError FM_LutCube_finish(struct FM_LutCube *cube, FM_LutCubeRow row, void *context)
{
    int pause;
    if (!cube->error && cube->used)
        cube->error = parse_line(cube, row, context, &pause);
    unsigned edge = cube->edge;
    if (!cube->error && (!edge || cube->rows != edge * edge * edge))
        cube->error = FM_LUT_CUBE_DATA;
    return cube->error;
}
