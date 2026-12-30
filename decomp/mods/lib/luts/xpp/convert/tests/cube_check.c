#include "cube.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int check_row(void *context, unsigned edge, unsigned ordinal, const float rgb[3])
{
    unsigned *count = context;
    assert(edge == 2 && ordinal == *count);
    assert(rgb[0] == -0.125f && rgb[1] == 1.25f && rgb[2] == 0.125f);
    ++*count;
    return 1;
}

static int pause_on_row(void *context, unsigned edge, unsigned ordinal, const float rgb[3])
{
    check_row(context, edge, ordinal, rgb);
    return FM_LUT_CUBE_PAUSE;
}

static enum FM_LutCubeError parse(const char *text, struct FM_LutCube *cube,
                                  FM_LutCubeRow row, void *context)
{
    FM_LutCube_init(cube);
    /* Every directive, number, title and line ending spans calls. */
    while (*text && !cube->error)
        FM_LutCube_feed(cube, text++, 1, row, context);
    return FM_LutCube_finish(cube, row, context);
}

int main(void)
{
    static const char header[] =
        "\xef\xbb\xbfTITLE \"UTF-8 \xc3\xa9 data\" # comment\r\n"
        "DOMAIN_MIN -0 .0 0e5\n"
        "LUT_3D_SIZE +2\n"
        "LUT_3D_INPUT_RANGE .0 1.000e0\n"
        "DOMAIN_MAX 1. 10e-1 .1e+1\n";
    char source[512];
    strcpy(source, header);
    for (unsigned i = 0; i < 8; ++i)
        strcat(source, " -.125\t1.25e+0 1.2_5e-1");
    /* Add line breaks between records but leave the last record unterminated. */
    for (char *p = source + sizeof header; *p; ++p)
        if (*p == ' ' && p[1] == '-')
            *p = '\n';
    struct FM_LutCube cube;
    unsigned rows = 0;
    assert(parse(source, &cube, check_row, &rows) == FM_LUT_CUBE_OK);
    assert(rows == 8 && cube.rows == 8);
    assert(!strcmp(cube.title, "UTF-8 ? data"));
    FM_LutCube_init(&cube);
    rows = 0;
    size_t length = strlen(source);
    for (size_t offset = 0, consumed; offset < length; offset += consumed) {
        unsigned previous = rows;
        assert(!FM_LutCube_feed_bounded(&cube, source + offset, length - offset, &consumed,
                                        pause_on_row, &rows));
        assert(consumed && (rows == previous + 1 || offset + consumed == length));
    }
    assert(!FM_LutCube_finish(&cube, pause_on_row, &rows));
    assert(rows == 8);
    assert(parse("LUT_1D_SIZE 2", &cube, NULL, NULL) == FM_LUT_CUBE_1D);
    assert(parse("LUT_3D_SIZE 2\nLUT_1D_SIZE 2", &cube, NULL, NULL) == FM_LUT_CUBE_1D);
    assert(parse("LUT_3D_SIZE 1", &cube, NULL, NULL) == FM_LUT_CUBE_SIZE);
    assert(parse("LUT_3D_SIZE 66", &cube, NULL, NULL) == FM_LUT_CUBE_SIZE);
    assert(parse("LUT_3D_SIZE 2\nLUT_3D_SIZE 2", &cube, NULL, NULL) == FM_LUT_CUBE_SIZE);
    assert(parse("LUT_3D_SIZE 2e0", &cube, NULL, NULL) == FM_LUT_CUBE_SIZE);
    assert(parse("DOMAIN_MAX 1 1 0.999", &cube, NULL, NULL) == FM_LUT_CUBE_DOMAIN);
    assert(parse("DOMAIN_MIN 0 0", &cube, NULL, NULL) == FM_LUT_CUBE_DOMAIN);
    assert(parse("LUT_3D_SIZE 2\n0 0 nan", &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    assert(parse("LUT_3D_SIZE 2\n0 0 +Inf", &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    assert(parse("LUT_3D_SIZE 2\n0 0 -3.5e38", &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    assert(parse("LUT_3D_SIZE 2\n0 0 0", &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    assert(parse("LUT_3D_SIZE 2\n0 0 0\nBAD 0 0", &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    strcat(source, "\n0 0 0\n");
    assert(parse(source, &cube, NULL, NULL) == FM_LUT_CUBE_DATA);
    FM_LutCube_init(&cube);
    const char large_header[] = "LUT_3D_SIZE 65\n";
    assert(!FM_LutCube_feed(&cube, large_header, sizeof large_header - 1, NULL, NULL));
    for (unsigned i = 0; i < 65 * 65 * 65; ++i)
        assert(!FM_LutCube_feed(&cube, "0 .5 1\n", 7, NULL, NULL));
    assert(!FM_LutCube_finish(&cube, NULL, NULL));
    assert(cube.rows == 274625);
    puts("cube parsing passed");
}
