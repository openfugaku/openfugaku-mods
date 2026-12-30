/* Both the X-T20's multi-line descriptions and X-T3's whole labels use this decoder. */
#include "focal_stock_text.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void labels(void)
{
    const unsigned short source[] = {'A', 0x00e9, 0x4e2d, 0};
    char out[16];
    assert(Focal_StockText_decode(source, out, sizeof out, 0));
    assert(!strcmp(out, "A\xc3\xa9\xe4\xb8\xad"));
    assert(Focal_StockText_decode(source, out, 7, 0));
    assert(!Focal_StockText_decode(source, out, 6, 0));
    assert(out[0] == 0);
    assert(!Focal_StockText_decode(0, out, sizeof out, 0));
    assert(out[0] == 0);
    assert(!Focal_StockText_decode(source, 0, sizeof out, 0));
    out[0] = 'Z';
    assert(!Focal_StockText_decode(source, out, 0, 0));
    assert(out[0] == 'Z');
}

static void glyph_policy(void)
{
    const unsigned short source[] = {0xe0ff, 0xe141, 0xe1ff, 0xe200, 0};
    char out[24];
    assert(Focal_StockText_decode(source, out, sizeof out, 0xe100));
    assert(!strcmp(out, "\xee\x83\xbf" "A\xc3\xbf\xee\x88\x80"));
    assert(Focal_StockText_decode(source, out, sizeof out, 0));
    assert(!strcmp(out, "\xee\x83\xbf\xee\x85\x81\xee\x87\xbf\xee\x88\x80"));
}

static void lines(void)
{
    const unsigned short first[] = {'F', 'I', 'L', 'M', 0};
    const unsigned short empty[] = {0};
    const unsigned short second[] = {0xe141, 0};
    char out[16] = "";
    unsigned int used = 0;
    assert(Focal_StockText_append(first, out, sizeof out, &used, 0xe100));
    assert(used == 4);
    out[used++] = '\n';
    assert(Focal_StockText_append(empty, out, sizeof out, &used, 0xe100));
    assert(used == 5 && !strcmp(out, "FILM\n"));
    out[used++] = '\n';
    assert(Focal_StockText_append(second, out, sizeof out, &used, 0xe100));
    assert(used == 7 && !strcmp(out, "FILM\n\nA"));
    assert(!Focal_StockText_decode(empty, out, sizeof out, 0));
    assert(out[0] == 0);
}

static void partial_line(void)
{
    const unsigned short source[] = {'X', 0x4e2d, 0};
    char out[8] = "FILM";
    unsigned int used = 4, start = used;
    out[used++] = '\n';
    assert(!Focal_StockText_append(source, out, sizeof out, &used, 0xe100));
    assert(used == 6 && out[5] == 'X');
    out[start] = 0; /* The description owner discards this incomplete line. */
    assert(!strcmp(out, "FILM"));
    used = sizeof out;
    assert(!Focal_StockText_append(source, out, sizeof out, &used, 0));
    assert(!strcmp(out, "FILM"));
    assert(!Focal_StockText_append(source, out, sizeof out, 0, 0));
}

static void scan_limit(void)
{
    unsigned short source[128];
    char out[132];
    unsigned int used;
    for (unsigned int i = 0; i < 128; ++i) source[i] = 'A';
    source[127] = 0;
    assert(Focal_StockText_decode(source, out, sizeof out, 0));
    assert(strlen(out) == 127);
    source[127] = 'A'; /* Exactly 128 units, with no accessible terminator. */
    used = 0;
    assert(!Focal_StockText_append(source, out, sizeof out, &used, 0));
    assert(used == 128 && out[128] == 0);
    assert(!Focal_StockText_decode(source, out, sizeof out, 0));
    assert(out[0] == 0);
}

/* Fujifilm's narrow ASCII glyphs (U+E100 + the character) read as ASCII, the pictogram kept: the
 * X-T3's DR100% (its DR badge U+F065, then 1, 0, 0 and % as narrow glyphs). */
static void narrow_ascii(void)
{
    const unsigned short dynamic_range[] = {0xf065, 0xe131, 0xe130, 0xe130, 0xe125, 0};
    const unsigned short self_timer[] = {0xf035, 0xe120, 0xe132, ' ', 'S', 'E', 'C', 0};
    char out[24];
    assert(Focal_StockText_decode(dynamic_range, out, sizeof out, 0xe100));
    assert(!strcmp(out, "\xef\x81\xa5" "100%"));
    assert(Focal_StockText_decode(self_timer, out, sizeof out, 0xe100));
    assert(!strcmp(out, "\xef\x80\xb5" " 2 SEC"));
}

/* A tab title's leading mark is dropped where the rail draws it; text without one is kept whole. */
static void after_pictograms(void)
{
    assert(!strcmp(Focal_StockText_afterPictograms("\xef\x8b\xa3" "IMAGE QUALITY SETTING"),
                   "IMAGE QUALITY SETTING"));
    assert(!strcmp(Focal_StockText_afterPictograms("\xef\x81\xaf" "/STANDARD"), "STANDARD"));
    assert(!strcmp(Focal_StockText_afterPictograms("\xef\x81\x96  \xef\x81\xa2"), "\xef\x81\xa2"));
    assert(!strcmp(Focal_StockText_afterPictograms("\xee\x84\xb1" "0"), "0"));
    assert(!strcmp(Focal_StockText_afterPictograms("/LANG."), "/LANG."));
    assert(!strcmp(Focal_StockText_afterPictograms("SET UP"), "SET UP"));
    /* U+F900 and above are not private use; a cut sequence is kept as it is. */
    assert(!strcmp(Focal_StockText_afterPictograms("\xef\xa4\x80" "X"), "\xef\xa4\x80" "X"));
    assert(!strcmp(Focal_StockText_afterPictograms("\xef\x81"), "\xef\x81"));
    assert(!Focal_StockText_afterPictograms(0));
}

int main(void)
{
    labels();
    glyph_policy();
    lines();
    partial_line();
    scan_limit();
    narrow_ascii();
    after_pictograms();
    puts("shared stock text preserves glyph policy and line boundaries");
}
