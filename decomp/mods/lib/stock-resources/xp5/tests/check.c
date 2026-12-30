/* The X-Processor 5 text provider against a stand-in for stock's texts. */
#include <assert.h>
#include <string.h>
#include "fm_stock_resources.h"

unsigned char check_ready = 1;

/* Text 1: plain. 2: second-width digits and a unit. 3: a picture, then
 * words. 4: two lines. 5: a line stock answers as null between two. 6: no
 * lines. 7: an accented letter and a kana. 8: a lone surrogate. 9: more
 * lines than a text of stock's has. */
static const uint16_t plain[] = {'I', 'S', 'O', 0};
static const uint16_t narrow[] = {0xe132, 0xe131, 0xe16d, 0xe16d, 0};
static const uint16_t picture[] = {0xf2e3, 'I', 'M', 'A', 'G', 'E', 0};
static const uint16_t first[] = {'S', 'E', 'T', 0};
static const uint16_t second[] = {'U', 'P', 0};
static const uint16_t wide[] = {0x00e9, 0x30ab, 0};
static const uint16_t surrogate[] = {'A', 0xd83d, 'B', 0};

int check_lines(uint64_t id)
{
    static const int lines[] = {0, 1, 1, 1, 2, 3, 0, 1, 1, 9};
    /* Stock's reads are never asked for a number past stock's last. */
    assert(id < 10);
    return lines[id];
}

const uint16_t *check_utf16(uint64_t id, uint32_t line)
{
    switch (id) {
    case 1: return plain;
    case 2: return narrow;
    case 3: return picture;
    case 4: return line ? second : first;
    case 5: return line == 0 ? first : line == 2 ? second : 0;
    case 7: return wide;
    case 8: return surrogate;
    case 9: return first;
    default: return 0;
    }
}

static int read(FM_StockResource handle, char *out, unsigned int capacity)
{
    unsigned int bytes = 999;
    int result;
    memset(out, 'x', capacity);
    result = FM_StockResources_text(handle, out, capacity, &bytes);
    assert(result != 1 || (bytes == strlen(out) && bytes < capacity));
    return result;
}

int main(void)
{
    char text[32];
    assert(read(1, text, sizeof text) == 1 && !strcmp(text, "ISO"));
    /* Stock's second-width characters are ASCII. */
    assert(read(2, text, sizeof text) == 1 && !strcmp(text, "21mm"));
    /* A picture of stock's font stays, as UTF-8. */
    assert(read(3, text, sizeof text) == 1 && !strcmp(text, "\xef\x8b\xa3IMAGE"));
    /* Lines join with one space, and a line stock has not is no gap. */
    assert(read(4, text, sizeof text) == 1 && !strcmp(text, "SET UP"));
    assert(read(5, text, sizeof text) == 1 && !strcmp(text, "SET UP"));
    assert(read(7, text, sizeof text) == 1 && !strcmp(text, "\xc3\xa9\xe3\x82\xab"));
    assert(read(8, text, sizeof text) == 1 && !strcmp(text, "AB"));
    /* No text: none, a text without lines, more lines than a text has, and
     * a number past stock's last, which stock's reads are never asked. */
    assert(read(0, text, sizeof text) == 0);
    assert(read(6, text, sizeof text) == 0);
    assert(read(9, text, sizeof text) == 0);
    assert(read(10, text, sizeof text) == 0);
    /* The text and its end must fit. */
    assert(read(1, text, 4) == 1 && read(1, text, 3) == -1 && text[0] == 'x');
    assert(read(4, text, 7) == 1 && read(4, text, 6) == -1);
    /* Nothing is read before stock has loaded its UI library. */
    check_ready = 0;
    assert(read(1, text, sizeof text) == 0);
    check_ready = 2;
    assert(read(1, text, sizeof text) == 0);
    check_ready = 1;
    assert(FM_StockResources_language() == 0 && FM_StockResources_fontReady() == 0);
    return 0;
}
