/* The box and text builders write exactly the records that drew in the
 * emulated X-E5 1.12: every byte of the
 * 0x68-byte record is compared, so a field the draw reads cannot change
 * unnoticed. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_stock_display_packet.h"
#include "fm_stock_display_xp5_item.h"
#include "stock_display_xp5_items_target.generated.h"

_Static_assert(sizeof(struct FM_StockDisplayXp5Item) == FM_STOCK_DISPLAY_PACKET_BYTES, "the part's record size");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, resource) == FM_STOCK_DISPLAY_PACKET_ID, "resource");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, kind) == FM_STOCK_DISPLAY_PACKET_KIND, "kind");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, width) == FM_STOCK_DISPLAY_PACKET_SIZE, "size word");

static void put16(unsigned char *bytes, unsigned offset, unsigned value)
{
    bytes[offset] = (unsigned char)value;
    bytes[offset + 1] = (unsigned char)(value >> 8);
}

static int same(const char *name, const struct FM_StockDisplayXp5Item *item, const unsigned char *expected)
{
    const unsigned char *bytes = (const unsigned char *)item;
    for (unsigned i = 0; i < sizeof *item; ++i)
        if (bytes[i] != expected[i]) {
            printf("%s: byte +0x%02x is 0x%02x, expected 0x%02x\n", name, i, bytes[i], expected[i]);
            return 0;
        }
    return 1;
}

int main(void)
{
    static const char text[] = "-12.5";
    const struct FM_StockDisplayXp5Color red = {100, 0, 20, 255};
    struct FM_StockDisplayXp5Item item;
    unsigned char expected[0x68];
    int ok = 1;

    /* A used record must not leak into the next one. */
    memset(&item, 0xa5, sizeof item);
    FM_StockDisplayXp5_box(&item, 636, 240, 4, 16, red);
    memset(expected, 0, sizeof expected);
    expected[0x0b] = 0xff;                    /* resource 0xff000000: no atlas frame */
    expected[0x18] = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_BOX_KIND;
    put16(expected, 0x20, 636);
    put16(expected, 0x22, 240);
    put16(expected, 0x24, 4);
    put16(expected, 0x26, 16);
    put16(expected, 0x38, 4);
    put16(expected, 0x3a, 16);
    expected[0x48] = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_LAYER;
    expected[0x4c] = 100;                     /* alpha, blue, green, red */
    expected[0x4d] = 0;
    expected[0x4e] = 20;
    expected[0x4f] = 255;
    ok &= same("box", &item, expected);

    static const struct {
        enum FM_StockDisplayXp5Font font;
        unsigned char kind;
        const char *name;
    } fonts[] = {
        {FM_STOCK_DISPLAY_XP5_FONT_TEXT, STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_TEXT_KIND, "text"},
        {FM_STOCK_DISPLAY_XP5_FONT_SMALL_TEXT, STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_SMALL_TEXT_KIND, "small text"},
        {FM_STOCK_DISPLAY_XP5_FONT_DIGITS, STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_DIGITS_KIND, "digits"},
    };
    for (unsigned i = 0; i < sizeof fonts / sizeof fonts[0]; ++i) {
        memset(&item, 0xa5, sizeof item);
        FM_StockDisplayXp5_text(&item, fonts[i].font, text, 200, 330, 11, 16, red);
        memset(expected, 0, sizeof expected);
        uintptr_t pointer = (uintptr_t)text;
        memcpy(expected + 0x10, &pointer, sizeof pointer);
        expected[0x18] = fonts[i].kind;
        put16(expected, 0x20, 200);
        put16(expected, 0x22, 330);
        put16(expected, 0x24, 11);
        put16(expected, 0x26, 16);
        expected[0x48] = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_LAYER;
        expected[0x4c] = 100;
        expected[0x4e] = 20;
        expected[0x4f] = 255;
        ok &= same(fonts[i].name, &item, expected);
    }

    return ok ? 0 : 1;
}
