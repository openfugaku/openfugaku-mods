/* The replaced exposure needle on the xe5-112 values: which records are the
 * needle (the narrow scale, the wide scale and the empty scale stock shows
 * off the narrow one), the value a painter is handed in each, on both sides
 * of the scale, and every byte of the box records sent down the chain in the
 * needle's place. And the style color: the Classic Display's color while
 * stock draws the needle update after update, none on any other display. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../../include/fm_stock_display.h"
#include "../../../include/fm_stock_display_style.h"
#include "fm_stock_display_xp5_item.h"
#include "fm_stock_display_xp5_update.h"
#include "stock_display_xp5_items_target.generated.h"

enum { CAPACITY = 8 };

/* Stand-ins for stock's position reader and the metered deviation's block. */
static uint32_t position = 15;
static unsigned position_reads;
uint32_t check_needle_position(void)
{
    ++position_reads;
    return position;
}
static int8_t deviation_block[0x1677];
int8_t *check_deviation_block = deviation_block;

static struct {
    unsigned char bytes[sizeof(struct FM_StockDisplayXp5Item)];
    const void *address;
    const struct FM_StockDisplayChain *next;
} sent[CAPACITY];
static unsigned sent_count;

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{
    if (sent_count < CAPACITY) {
        memcpy(sent[sent_count].bytes, packet, sizeof sent[sent_count].bytes);
        sent[sent_count].address = packet;
        sent[sent_count].next = next;
    }
    ++sent_count;
}

/* Stand-ins for the parts that count stock's display updates and tell a
 * collecting run. */
static uint32_t updates;
uint32_t FM_StockDisplayXp5_updates(void)
{
    return updates;
}
static int collecting;
int FM_StockDisplay_collecting(const struct FM_StockDisplayChain *next)
{
    (void)next;
    return collecting;
}
void FM_StockDisplayXp5_styleFilter(void *packet, const struct FM_StockDisplayChain *next);

static struct FM_StockDisplayReplaced seen;
static unsigned painted;

static void two_boxes(void *self, const struct FM_StockDisplayReplaced *item)
{
    const struct FM_StockDisplayColor white = {0xff, 0xff, 0xff};
    seen = *item;
    ++painted;
    FM_StockDisplay_box(item, 18, 107, 24, 6, *(const struct FM_StockDisplayColor *)self);
    /* Reaches past the item's right and bottom edges, and starts above it. */
    FM_StockDisplay_box(item, 50, -4, 20, 10, (struct FM_StockDisplayColor){0x10, 0x20, 0x30});
    /* Wholly outside: nothing is sent. */
    FM_StockDisplay_box(item, 60, 0, 4, 4, white);
    FM_StockDisplay_box(item, 0, 220, 4, 4, white);
    FM_StockDisplay_box(item, 10, 10, 0, 4, white);
}

static void put16(unsigned char *bytes, unsigned offset, unsigned value)
{
    bytes[offset] = (unsigned char)value;
    bytes[offset + 1] = (unsigned char)(value >> 8);
}

static void box(unsigned char *expected, unsigned left, unsigned top, unsigned width, unsigned height,
                unsigned red, unsigned green, unsigned blue)
{
    memset(expected, 0, sizeof(struct FM_StockDisplayXp5Item));
    expected[0x0b] = 0xff;
    expected[0x18] = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_BOX_KIND;
    put16(expected, 0x20, left);
    put16(expected, 0x22, top);
    put16(expected, 0x24, width);
    put16(expected, 0x26, height);
    put16(expected, 0x38, width);
    put16(expected, 0x3a, height);
    expected[0x48] = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_LAYER;
    expected[0x4c] = 100;
    expected[0x4d] = (unsigned char)blue;
    expected[0x4e] = (unsigned char)green;
    expected[0x4f] = (unsigned char)red;
}

static int same(const char *name, const unsigned char *bytes, const unsigned char *expected)
{
    for (unsigned i = 0; i < sizeof(struct FM_StockDisplayXp5Item); ++i)
        if (bytes[i] != expected[i]) {
            printf("%s: byte +0x%02x is 0x%02x, expected 0x%02x\n", name, i, bytes[i], expected[i]);
            return 0;
        }
    return 1;
}

/* The needle record stock passes in the Classic Display at 0. */
static struct FM_StockDisplayXp5Item needle(uint64_t resource)
{
    struct FM_StockDisplayXp5Item record;
    memset(&record, 0, sizeof record);
    record.resource = resource;
    record.kind = 0x0d;
    record.left = 581;
    record.top = 129;
    record.width = 60;
    record.height = 220;
    record.layer = 0x0b;
    return record;
}

static int forwarded(const char *name, const struct FM_StockDisplayXp5Item *record,
                     const struct FM_StockDisplayChain *next, enum FM_StockDisplayPlace place)
{
    struct FM_StockDisplayColor color = {0, 0, 0};
    struct FM_StockDisplayXp5Item before = *record;
    sent_count = painted = 0;
    FM_StockDisplay_replace((void *)record, next, place, two_boxes, &color);
    if (painted || sent_count != 1 || sent[0].address != record || sent[0].next != next ||
        memcmp(record, &before, sizeof before)) {
        printf("%s: not forwarded unchanged (%u painted, %u sent)\n", name, painted, sent_count);
        return 0;
    }
    return 1;
}

/* One display update of stock's: the items go through the part's filter,
 * then the update ends. */
static void update(const struct FM_StockDisplayChain *next, struct FM_StockDisplayXp5Item *items,
                   unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        FM_StockDisplayXp5_styleFilter(&items[i], next);
    ++updates;
}

static int styled(const char *name, int want)
{
    struct FM_StockDisplayColor color = {1, 2, 3};
    int answer = FM_StockDisplay_styleColor(&color);
    int ok = answer == want;
    if (want)
        ok &= color.red == 0xff && color.green == 0x14 && color.blue == 0x00;
    else
        ok &= color.red == 1 && color.green == 2 && color.blue == 3;
    if (!ok)
        printf("style, %s: answer %d color %02x %02x %02x\n", name, answer, color.red, color.green, color.blue);
    return ok;
}

/* The style color follows the display stock draws: the Classic Display is
 * the one whose updates draw the needle. */
static int check_style(const struct FM_StockDisplayChain *next)
{
    struct FM_StockDisplayXp5Item classic[3], standard[2];
    int ok = 1;
    classic[0] = needle(0xff000697);
    classic[0].kind = 0x0b; /* a readout */
    classic[1] = needle(0xff00069a);
    classic[2] = classic[0];
    standard[0] = classic[0];
    standard[1] = needle(0xff0006a1); /* the needle's kind and size, no picture of it */

    ok &= styled("before any display update", 0);
    /* Every record is forwarded untouched, the needle included. */
    sent_count = 0;
    struct FM_StockDisplayXp5Item before = classic[1];
    FM_StockDisplayXp5_styleFilter(&classic[1], next);
    if (sent_count != 1 || sent[0].address != &classic[1] || sent[0].next != next ||
        memcmp(&classic[1], &before, sizeof before)) {
        printf("style: the needle was not forwarded unchanged\n");
        ok = 0;
    }
    /* Inside the update that draws the needle the plane may already be
     * converted: styled from the needle on. */
    ok &= styled("in the first Classic Display update", 1);
    ++updates;
    ok &= styled("after the first Classic Display update", 1);
    /* Compositions without a display update change nothing, however many. */
    ok &= styled("composed again", 1) && styled("and again", 1);
    update(next, classic, 3);
    ok &= styled("after the second", 1);
    /* The next update is under way and has not reached the needle yet. */
    FM_StockDisplayXp5_styleFilter(&classic[0], next);
    ok &= styled("before the needle of the third", 1);
    FM_StockDisplayXp5_styleFilter(&classic[1], next);
    FM_StockDisplayXp5_styleFilter(&classic[2], next);
    ++updates;
    ok &= styled("after the third", 1);
    /* DISP/BACK or the eye: an update of another display, no needle. */
    update(next, standard, 2);
    ok &= styled("after a standard display update", 0);
    update(next, standard, 2);
    ok &= styled("after a second", 0);
    /* An update that draws nothing (a menu's). */
    update(next, standard, 0);
    ok &= styled("after an empty update", 0);
    /* A collecting run sends the needle through the filters and draws
     * nothing: the display is still the standard one. */
    collecting = 1;
    update(next, classic, 3);
    collecting = 0;
    ok &= styled("after a collecting run", 0);
    /* Back in the Classic Display, on the wide scale and off the scale. */
    classic[1] = needle(0xff00067e);
    update(next, classic, 3);
    ok &= styled("wide scale", 1);
    update(next, standard, 2);
    classic[1] = needle(0xff00066e);
    update(next, classic, 3);
    ok &= styled("empty scale", 1);
    /* One update without the needle is enough to leave. */
    update(next, standard, 2);
    ok &= styled("left again", 0);
    return ok;
}

int main(void)
{
    const struct FM_StockDisplayChain *next = (const struct FM_StockDisplayChain *)&sent;
    unsigned char expected[sizeof(struct FM_StockDisplayXp5Item)];
    struct FM_StockDisplayColor color = {0xff, 0x46, 0x24};
    int ok = 1;

    /* One frame per third of a stop: 0xff000697 is 0, nine frames each way. */
    static const struct {
        uint64_t resource;
        int value;
    } values[] = {
        {0xff000697, 0}, {0xff00069a, 3}, {0xff000694, -3}, {0xff0006a0, 9}, {0xff00068e, -9},
    };
    for (unsigned i = 0; i < sizeof values / sizeof values[0]; ++i) {
        struct FM_StockDisplayXp5Item record = needle(values[i].resource);
        const struct FM_StockDisplayXp5Item before = record;
        sent_count = painted = 0;
        FM_StockDisplay_replace(&record, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE, two_boxes, &color);
        if (painted != 1 || seen.value != values[i].value || !seen.valued || seen.reach != 9 ||
            seen.width != 60 || seen.height != 220) {
            printf("value %d: painted %u times with value %d reach %d box %ux%u\n", values[i].value,
                   painted, seen.value, seen.reach, seen.width, seen.height);
            ok = 0;
        }
        if (memcmp(&record, &before, sizeof before)) {
            printf("value %d: the stock record was written\n", values[i].value);
            ok = 0;
        }
        /* The needle itself is not sent: only the two boxes that are inside. */
        if (sent_count != 2 || sent[0].next != next || sent[1].next != next ||
            sent[0].address == &record || sent[1].address == &record) {
            printf("value %d: %u records sent\n", values[i].value, sent_count);
            ok = 0;
            continue;
        }
        box(expected, 581 + 18, 129 + 107, 24, 6, 0xff, 0x46, 0x24);
        ok &= same("box", sent[0].bytes, expected);
        box(expected, 581 + 50, 129, 10, 6, 0x10, 0x20, 0x30);
        ok &= same("clipped box", sent[1].bytes, expected);
    }

    /* Both position pairs place the item. */
    struct FM_StockDisplayXp5Item moved = needle(0xff000697);
    moved.x = -81;
    moved.y = 11;
    sent_count = painted = 0;
    FM_StockDisplay_replace(&moved, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE, two_boxes, &color);
    box(expected, 500 + 18, 140 + 107, 24, 6, 0xff, 0x46, 0x24);
    ok &= sent_count == 2 && same("moved box", sent[0].bytes, expected);

    /* Every picture of the needle is the painter's: the narrow scale (no
     * position read), the wide scale (no position read), and the empty
     * scale stock shows off the narrow one, whose side comes from stock's
     * position reader, and past the wide scale from the deviation. */
    static const struct {
        const char *name;
        uint64_t resource;
        uint32_t position;
        int8_t deviation;
        int value, valued, reads;
    } states[] = {
        {"narrow 0", 0xff000697, 15, 0, 0, 1, 0},
        {"narrow top end", 0xff0006a0, 15, 0, 9, 1, 0},
        {"narrow bottom end", 0xff00068e, 15, 0, -9, 1, 0},
        {"wide 0", 0xff00067e, 15, 0, 0, 1, 0},
        {"wide +10", 0xff000688, 15, 0, 10, 1, 0},
        {"wide top end", 0xff00068d, 15, 0, 15, 1, 0},
        {"wide bottom end", 0xff00066f, 15, 0, -15, 1, 0},
        {"wide -10", 0xff000674, 15, 0, -10, 1, 0},
        {"just over", 0xff00066e, 25, 0, 10, 1, 1},
        {"over the wide scale's end", 0xff00066e, 30, 0, 15, 1, 1},
        {"just under", 0xff00066e, 5, 0, -10, 1, 1},
        {"under the wide scale's end", 0xff00066e, 0, 0, -15, 1, 1},
        {"far over", 0xff00066e, 15, 40, 40, 1, 1},
        {"far under", 0xff00066e, 15, -40, -40, 1, 1},
        {"past the reader's table", 0xff00066e, 31, 16, 16, 1, 1},
        {"no side: deviation on the scale", 0xff00066e, 15, 3, 0, 0, 1},
        {"no side: position on the scale", 0xff00066e, 20, 0, 0, 0, 1},
    };
    for (unsigned i = 0; i < sizeof states / sizeof states[0]; ++i) {
        struct FM_StockDisplayXp5Item record = needle(states[i].resource);
        position = states[i].position;
        deviation_block[0x1676] = states[i].deviation;
        sent_count = painted = position_reads = 0;
        memset(&seen, 0x5a, sizeof seen);
        FM_StockDisplay_replace(&record, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE, two_boxes, &color);
        if (painted != 1 || sent_count != 2 || seen.value != states[i].value || seen.valued != states[i].valued ||
            seen.reach != 9 || position_reads != (unsigned)states[i].reads) {
            printf("%s: painted %u, %u sent, value %d valued %d reach %d, %u position reads\n", states[i].name,
                   painted, sent_count, seen.value, seen.valued, seen.reach, position_reads);
            ok = 0;
        }
    }
    /* No deviation block: no side, still the painter's. */
    check_deviation_block = 0;
    position = 15;
    struct FM_StockDisplayXp5Item empty = needle(0xff00066e);
    sent_count = painted = 0;
    FM_StockDisplay_replace(&empty, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE, two_boxes, &color);
    if (painted != 1 || seen.valued || seen.value) {
        printf("no block: painted %u, value %d valued %d\n", painted, seen.value, seen.valued);
        ok = 0;
    }
    check_deviation_block = deviation_block;

    /* Past both scales, another kind, another size, another place: stock's own. */
    struct FM_StockDisplayXp5Item other = needle(0xff0006a1);
    ok &= forwarded("frame past the narrow scale", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0xff00066d);
    ok &= forwarded("frame before the wide scale", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0xff00066e);
    other.width = 16;
    other.height = 16;
    ok &= forwarded("the 16x16 picture before the scales", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0x1ff000697);
    ok &= forwarded("wider resource", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0xff000697);
    other.kind = 0x0e;
    ok &= forwarded("kind", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0xff000697);
    other.height = 219;
    ok &= forwarded("size", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);
    other = needle(0xff000697);
    ok &= forwarded("place", &other, next, FM_STOCK_DISPLAY_PLACE_DRIVE);
    other = needle(0xff000697);
    other.x = -600;
    ok &= forwarded("left of the display", &other, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE);

    ok &= check_style(next);

    return ok ? 0 : 1;
}
