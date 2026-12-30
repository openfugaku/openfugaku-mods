/* Host check for the X-Processor 4 stock-display contract:
 * - the 0x54-byte UILIB part-record layout (stock.c)
 *   and its offset agreement with FM_STOCK_DISPLAY_PACKET_* (packet-typed);
 * - fm_arm32_entry_words.h's prologue checks used by arch/arm32/stock.c
 *   (including the X-T3/X-T4/X-S10 and GFX100S vpush prologues and unsafe rejects);
 * - the 640x480 bounds, group-offset, degenerate-part, rewrite/add, collecting-run,
 *   and nested-draw filter-chain contract via collect.c. */
#include "fm_stock_display.h"
#include "fm_stock_display_packet.h"
#include "fm_arm32_entry_words.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    XP4_LAYOUT_WIDTH = 640,
    XP4_LAYOUT_HEIGHT = 480,
    XP4_PART_BYTES = 0x54,
    XP4_KIND_ICON_XT4 = 0x0b,
    XP4_KIND_FILL_XT4 = 0x0c,
    XP4_KIND_TEXT_XT4 = 0x0d,
    XP4_KIND_TEXT_ALT_XT4 = 0x29,
    XP4_ICON_BASE = 0xff000000u,
    XP4_RES_BACKGROUND = 0xff000195u,
    XP4_RES_REWRITE = 0xff00011cu,
    XP4_RES_ADD = 0xff000116u,
    XP4_RES_ADDED_COPY = 0xff000114u,
    XP4_RES_NEST_TRIGGER = 0xff000201u,
    XP4_RES_NEST_INNER = 0xff000202u,
};

/* The 0x54-byte UILIB part record (hud_layout_xpp.h). */
struct xp4_uilib_part {
    uint32_t header;         /* +0x00 */
    uint32_t resource;       /* +0x04: message id or icon id >= 0xff000000 */
    uint32_t reserved_08;    /* +0x08 */
    uint32_t kind;           /* +0x0c: X-T4 0xb/0xc icon/fill (X-T3 7/8), 0xd/0x29 text */
    int16_t x, y;            /* +0x10, +0x12 */
    int16_t group_x, group_y;/* +0x14, +0x16 */
    uint16_t width, height;  /* +0x18, +0x1a */
    uint8_t reserved_1c[6];  /* +0x1c..+0x21 */
    int16_t clip_x, clip_y;  /* +0x22, +0x24 */
    uint16_t clip_w, clip_h; /* +0x26, +0x28 */
    uint8_t tail[XP4_PART_BYTES - 0x2a]; /* +0x2a..+0x53 */
};

_Static_assert(sizeof(struct xp4_uilib_part) == XP4_PART_BYTES, "XP4 UILIB part is 0x54 bytes");
_Static_assert(offsetof(struct xp4_uilib_part, resource) == 0x04, "resource at +0x04");
_Static_assert(offsetof(struct xp4_uilib_part, kind) == 0x0c, "kind at +0x0c");
_Static_assert(offsetof(struct xp4_uilib_part, x) == 0x10, "x at +0x10");
_Static_assert(offsetof(struct xp4_uilib_part, y) == 0x12, "y at +0x12");
_Static_assert(offsetof(struct xp4_uilib_part, group_x) == 0x14, "group_x at +0x14");
_Static_assert(offsetof(struct xp4_uilib_part, group_y) == 0x16, "group_y at +0x16");
_Static_assert(offsetof(struct xp4_uilib_part, width) == 0x18, "width at +0x18");
_Static_assert(offsetof(struct xp4_uilib_part, height) == 0x1a, "height at +0x1a");
_Static_assert(offsetof(struct xp4_uilib_part, clip_x) == 0x22, "clip_x at +0x22");
_Static_assert(offsetof(struct xp4_uilib_part, clip_y) == 0x24, "clip_y at +0x24");
_Static_assert(offsetof(struct xp4_uilib_part, clip_w) == 0x26, "clip_w at +0x26");
_Static_assert(offsetof(struct xp4_uilib_part, clip_h) == 0x28, "clip_h at +0x28");

/* Offset agreement with the packet-typed header constants (total size differs: 0x54 vs 0x5c). */
_Static_assert(offsetof(struct xp4_uilib_part, resource) == FM_STOCK_DISPLAY_PACKET_ID, "ID offset");
_Static_assert(offsetof(struct xp4_uilib_part, kind) == FM_STOCK_DISPLAY_PACKET_STYLE, "STYLE offset");
_Static_assert(offsetof(struct xp4_uilib_part, x) == FM_STOCK_DISPLAY_PACKET_POSITION, "POSITION offset");
_Static_assert(offsetof(struct xp4_uilib_part, width) == FM_STOCK_DISPLAY_PACKET_SIZE, "SIZE offset");

/* stock.c entry-hook prologue contract: accepted XP4 uilib_part_draw words. */
_Static_assert(FM_ARM32_ENTRY_SUPPORTED(0xe92d4ff0u), "push {r4-r11, lr} accepted");
_Static_assert(FM_ARM32_ENTRY_NEXT_SUPPORTED(0xe92d4ff0u, 0xe28db020u),
               "X-T3/X-T4/X-S10 prologue add fp, sp, #0x20 accepted");
_Static_assert(FM_ARM32_ENTRY_NEXT_SUPPORTED(0xe92d4ff0u, 0xed2d8b0au),
               "GFX100S prologue vpush {d8-d12} accepted");

/* stock.c entry-hook prologue contract: rejected unsafe words. */
_Static_assert(!FM_ARM32_ENTRY_SUPPORTED(0xe92d8ff0u), "push with pc rejected");
_Static_assert(!FM_ARM32_ENTRY_SUPPORTED(0xe92d0000u), "empty push rejected");
_Static_assert(!FM_ARM32_ENTRY_SUPPORTED(0xe59f0000u), "pc-relative ldr rejected");
_Static_assert(!FM_ARM32_ENTRY_SUPPORTED(0xea000000u), "branch rejected");
_Static_assert(!FM_ARM32_ENTRY_NEXT_SUPPORTED(0xe92d4ff0u, 0x028db020u),
               "conditional second word after non-flag-setting push rejected");

/* Host chain harness matching collect_check.c. */
typedef void (*slot)(void *packet, const struct FM_StockDisplayChain *next);

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{
    const slot *at = (const slot *)(const void *)next;
    (*at)(packet, (const struct FM_StockDisplayChain *)(const void *)(at + 1));
}

struct recorded {
    struct xp4_uilib_part parts[16];
    int count;
};

static int stock_draws;
static int collected_in_filter;
static int stock_in_filter;
static struct xp4_uilib_part last_stock_part;
static int drop_degenerate;
static int drop_offscreen;
static int nested_ran;

static int is_text_kind(uint32_t kind)
{
    return kind == XP4_KIND_TEXT_XT4 || kind == XP4_KIND_TEXT_ALT_XT4;
}

static int part_visible_on_layout(const struct xp4_uilib_part *part)
{
    /* Compute drawn coordinates in wider signed type to avoid int16 overflow. */
    const int64_t left = (int64_t)part->x + (int64_t)part->group_x;
    const int64_t top = (int64_t)part->y + (int64_t)part->group_y;
    const int64_t right = left + (int64_t)part->width;
    const int64_t bottom = top + (int64_t)part->height;

    /* Unsized text parts are sized by their string; check only origin against canvas. */
    if (part->width == 0 && part->height == 0 && is_text_kind(part->kind)) {
        return left >= 0 && left < XP4_LAYOUT_WIDTH && top >= 0 && top < XP4_LAYOUT_HEIGHT;
    }
    if (part->width == 0 || part->height == 0) return 0;
    return right > 0 && left < XP4_LAYOUT_WIDTH && bottom > 0 && top < XP4_LAYOUT_HEIGHT;
}

static void bounds_filter(void *data, const struct FM_StockDisplayChain *next)
{
    const struct xp4_uilib_part *part = data;
    if (FM_StockDisplay_collecting(next)) ++collected_in_filter;
    else ++stock_in_filter;

    /* Icon/fill with exactly one zero dimension draws nothing in uilib_part_draw. */
    if (!is_text_kind(part->kind) && ((part->width == 0) != (part->height == 0))) {
        ++drop_degenerate;
        return;
    }
    if (drop_offscreen && !part_visible_on_layout(part)) {
        return;
    }
    if (part->resource == XP4_RES_NEST_TRIGGER && !nested_ran) {
        struct xp4_uilib_part inner = {0};
        nested_ran = 1;
        inner.resource = XP4_RES_NEST_INNER;
        inner.kind = XP4_KIND_ICON_XT4;
        inner.x = 12;
        inner.y = 24;
        inner.width = 16;
        inner.height = 16;
        FM_StockDisplay_draw(&inner);
    }
    FM_StockDisplay_next(data, next);
}

static void __attribute__((noinline)) rewrite_shifted(const struct xp4_uilib_part *original,
                                                      int16_t dx, int16_t dy,
                                                      const struct FM_StockDisplayChain *next)
{
    struct xp4_uilib_part copy = *original;
    copy.x = (int16_t)((int32_t)copy.x + (int32_t)dx);
    copy.y = (int16_t)((int32_t)copy.y + (int32_t)dy);
    if (copy.clip_w != 0) {
        copy.clip_x = (int16_t)((int32_t)copy.clip_x + (int32_t)dx);
        copy.clip_y = (int16_t)((int32_t)copy.clip_y + (int32_t)dy);
    }
    FM_StockDisplay_next(&copy, next);
}

static void rewrite_filter(void *data, const struct FM_StockDisplayChain *next)
{
    const struct xp4_uilib_part *part = data;
    if (part->resource == XP4_RES_REWRITE) {
        rewrite_shifted(part, 10, -20, next);
        return;
    }
    FM_StockDisplay_next(data, next);
}

static void add_filter(void *data, const struct FM_StockDisplayChain *next)
{
    const struct xp4_uilib_part *part = data;
    FM_StockDisplay_next(data, next);
    if (part->resource == XP4_RES_ADD) {
        struct xp4_uilib_part extra = *part;
        extra.resource = XP4_RES_ADDED_COPY;
        extra.x = (int16_t)(part->x + 32);
        FM_StockDisplay_next(&extra, next);
    }
}

static void stock_slot(void *data, const struct FM_StockDisplayChain *next)
{
    (void)next;
    ++stock_draws;
    memcpy(&last_stock_part, data, sizeof(last_stock_part));
}

const slot fixture_filters[4] = {bounds_filter, rewrite_filter, add_filter, stock_slot};
_Static_assert(sizeof(slot) == 8, "the table bounds below count 8-byte slots");
#ifdef __APPLE__
#define SYMBOL(name) "_" #name
#else
#define SYMBOL(name) #name
#endif
__asm__(".globl " SYMBOL(__x70_stock_display_filters_start) "\n"
        ".globl " SYMBOL(__x70_stock_display_filters_end) "\n"
        ".set " SYMBOL(__x70_stock_display_filters_start) ", " SYMBOL(fixture_filters) "\n"
        ".set " SYMBOL(__x70_stock_display_filters_end) ", " SYMBOL(fixture_filters) " + 4 * 8\n");
extern const slot __x70_stock_display_filters_start[];

void FM_StockDisplay_draw(void *packet)
{
    FM_StockDisplay_next(packet, (const struct FM_StockDisplayChain *)(const void *)__x70_stock_display_filters_start);
}

static void sink(void *self, const void *packet)
{
    struct recorded *out = self;
    if (out->count < 16) {
        memcpy(&out->parts[out->count++], packet, sizeof(struct xp4_uilib_part));
    }
}

static uint32_t read_u32_at(const struct xp4_uilib_part *part, size_t offset)
{
    uint32_t value = 0;
    memcpy(&value, (const unsigned char *)part + offset, sizeof(value));
    return value;
}

static void fill_pattern(struct xp4_uilib_part *part, uint8_t seed)
{
    unsigned char *bytes = (unsigned char *)part;
    for (size_t i = 0; i < sizeof(*part); ++i) {
        bytes[i] = (uint8_t)(seed + i * 3u);
    }
}

static int failures;
#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (0)

static void test_packed_reads_and_signed_coords(void)
{
    struct xp4_uilib_part part = {0};
    part.resource = XP4_ICON_BASE | 0x11cu;
    part.kind = XP4_KIND_ICON_XT4;
    part.x = -92;
    part.y = 88;
    part.width = 60;
    part.height = 30;

    uint32_t expected_pos = (uint32_t)(uint16_t)part.x | ((uint32_t)(uint16_t)part.y << 16);
    uint32_t expected_size = (uint32_t)part.width | ((uint32_t)part.height << 16);

    CHECK(read_u32_at(&part, FM_STOCK_DISPLAY_PACKET_ID) == part.resource);
    CHECK(read_u32_at(&part, FM_STOCK_DISPLAY_PACKET_STYLE) == part.kind);
    CHECK(read_u32_at(&part, FM_STOCK_DISPLAY_PACKET_POSITION) == expected_pos);
    CHECK(read_u32_at(&part, FM_STOCK_DISPLAY_PACKET_SIZE) == expected_size);
}

static void test_bounds_and_group_offsets(void)
{
    /* ACROS hint-bar style negative group offset (-92, +88) landing inside 640x480. */
    struct xp4_uilib_part acros = {0};
    acros.kind = XP4_KIND_ICON_XT4;
    acros.x = 182;
    acros.y = 360;
    acros.group_x = -92;
    acros.group_y = 88;
    acros.width = 176;
    acros.height = 30;
    CHECK(part_visible_on_layout(&acros) == 1);

    /* Extreme int16 coordinates must not overflow during bounds arithmetic. */
    struct xp4_uilib_part extreme_lo = {0};
    extreme_lo.kind = XP4_KIND_ICON_XT4;
    extreme_lo.x = INT16_MIN;
    extreme_lo.group_x = -10;
    extreme_lo.width = 20;
    extreme_lo.height = 20;
    CHECK(part_visible_on_layout(&extreme_lo) == 0);

    struct xp4_uilib_part extreme_hi = {0};
    extreme_hi.kind = XP4_KIND_ICON_XT4;
    extreme_hi.x = INT16_MAX;
    extreme_hi.group_x = 10;
    extreme_hi.width = 20;
    extreme_hi.height = 20;
    CHECK(part_visible_on_layout(&extreme_hi) == 0);

    /* Full 640x480 background is visible. */
    struct xp4_uilib_part bg = {0};
    bg.resource = XP4_RES_BACKGROUND;
    bg.kind = XP4_KIND_FILL_XT4;
    bg.width = XP4_LAYOUT_WIDTH;
    bg.height = XP4_LAYOUT_HEIGHT;
    CHECK(part_visible_on_layout(&bg) == 1);

    /* Off-screen edges. */
    struct xp4_uilib_part edge = bg;
    edge.width = 10;
    edge.height = 10;
    edge.x = -10;
    edge.y = 0;
    CHECK(part_visible_on_layout(&edge) == 0);
    edge.x = XP4_LAYOUT_WIDTH;
    CHECK(part_visible_on_layout(&edge) == 0);
    edge.x = 0;
    edge.y = XP4_LAYOUT_HEIGHT;
    CHECK(part_visible_on_layout(&edge) == 0);
    edge.y = -10;
    CHECK(part_visible_on_layout(&edge) == 0);

    /* Unsized text parts stay visible when origin is on the layout. */
    struct xp4_uilib_part text = {0};
    text.kind = XP4_KIND_TEXT_XT4;
    text.x = 520;
    text.y = 450;
    CHECK(part_visible_on_layout(&text) == 1);
    text.kind = XP4_KIND_TEXT_ALT_XT4;
    text.x = XP4_LAYOUT_WIDTH;
    CHECK(part_visible_on_layout(&text) == 0);
}

static void test_filter_chain_collect_and_nesting(void)
{
    struct recorded seen = {0};
    struct xp4_uilib_part unowned, saved, bg, degen_w, degen_h, unsized_text, rewrite, clipped, added, nest;

    /* Pass-through preserves every byte of an unowned 0x54-byte record. */
    fill_pattern(&unowned, 0x11);
    unowned.resource = 0x1234u;
    unowned.kind = XP4_KIND_ICON_XT4;
    unowned.x = 20;
    unowned.y = 30;
    unowned.width = 16;
    unowned.height = 16;
    saved = unowned;
    CHECK(FM_StockDisplay_collect(&unowned, sink, &seen) == 1);
    CHECK(memcmp(&unowned, &saved, sizeof(unowned)) == 0);
    CHECK(seen.count == 1 && memcmp(&seen.parts[0], &saved, sizeof(saved)) == 0);

    /* Full 640x480 background passes through unchanged. */
    memset(&bg, 0, sizeof(bg));
    bg.resource = XP4_RES_BACKGROUND;
    bg.kind = XP4_KIND_FILL_XT4;
    bg.width = XP4_LAYOUT_WIDTH;
    bg.height = XP4_LAYOUT_HEIGHT;
    CHECK(FM_StockDisplay_collect(&bg, sink, &seen) == 1);
    CHECK(seen.count == 2 && memcmp(&seen.parts[1], &bg, sizeof(bg)) == 0);

    /* Degenerate icon/fill parts (exactly one zero dimension) are dropped. */
    memset(&degen_w, 0, sizeof(degen_w));
    degen_w.kind = XP4_KIND_ICON_XT4;
    degen_w.width = 0;
    degen_w.height = 30;
    CHECK(FM_StockDisplay_collect(&degen_w, sink, &seen) == 1);
    degen_h = degen_w;
    degen_h.kind = XP4_KIND_FILL_XT4;
    degen_h.width = 30;
    degen_h.height = 0;
    CHECK(FM_StockDisplay_collect(&degen_h, sink, &seen) == 1);
    CHECK(drop_degenerate == 2 && seen.count == 2);

    /* Unsized text (width == 0 && height == 0) is kept. */
    memset(&unsized_text, 0, sizeof(unsized_text));
    unsized_text.resource = 0x3u;
    unsized_text.kind = XP4_KIND_TEXT_XT4;
    unsized_text.x = 520;
    unsized_text.y = 450;
    CHECK(FM_StockDisplay_collect(&unsized_text, sink, &seen) == 1);
    CHECK(seen.count == 3 && seen.parts[2].kind == XP4_KIND_TEXT_XT4);

    /* Rewrite filter translates copy without mutating caller's record; clip follows only if clip_w != 0. */
    fill_pattern(&rewrite, 0x42);
    rewrite.resource = XP4_RES_REWRITE;
    rewrite.kind = XP4_KIND_ICON_XT4;
    rewrite.x = 460;
    rewrite.y = 447;
    rewrite.width = 60;
    rewrite.height = 30;
    rewrite.clip_x = 100;
    rewrite.clip_y = 200;
    rewrite.clip_w = 0;
    saved = rewrite;
    CHECK(FM_StockDisplay_collect(&rewrite, sink, &seen) == 1);
    CHECK(memcmp(&rewrite, &saved, sizeof(rewrite)) == 0);
    CHECK(seen.count == 4);
    CHECK(seen.parts[3].x == 470 && seen.parts[3].y == 427);
    CHECK(seen.parts[3].clip_x == 100 && seen.parts[3].clip_y == 200);

    clipped = rewrite;
    clipped.clip_w = 40;
    saved = clipped;
    CHECK(FM_StockDisplay_collect(&clipped, sink, &seen) == 1);
    CHECK(memcmp(&clipped, &saved, sizeof(clipped)) == 0);
    CHECK(seen.count == 5);
    CHECK(seen.parts[4].clip_x == 110 && seen.parts[4].clip_y == 180);

    /* Add filter forwards original and injects a second 0x54-byte part. */
    memset(&added, 0, sizeof(added));
    added.resource = XP4_RES_ADD;
    added.kind = XP4_KIND_ICON_XT4;
    added.x = 90;
    added.y = 448;
    added.width = 24;
    added.height = 24;
    CHECK(FM_StockDisplay_collect(&added, sink, &seen) == 1);
    CHECK(seen.count == 7);
    CHECK(seen.parts[5].resource == XP4_RES_ADD && seen.parts[5].x == 90);
    CHECK(seen.parts[6].resource == XP4_RES_ADDED_COPY && seen.parts[6].x == 122);

    /* Collecting never called stock; every filter saw collecting == 1. */
    CHECK(stock_draws == 0);
    CHECK(collected_in_filter == 8 && stock_in_filter == 0);

    /* NULL sink is refused. */
    CHECK(FM_StockDisplay_collect(&unowned, 0, &seen) == 0);

    /* Off-screen guard drops off-layout part while keeping on-layout part. */
    drop_offscreen = 1;
    unowned.x = 700;
    CHECK(FM_StockDisplay_collect(&unowned, sink, &seen) == 1);
    CHECK(seen.count == 7);
    drop_offscreen = 0;

    /* Nested FM_StockDisplay_draw inside a filter restarts from slot 0 without clobbering outer draw. */
    memset(&nest, 0, sizeof(nest));
    nest.resource = XP4_RES_NEST_TRIGGER;
    nest.kind = XP4_KIND_ICON_XT4;
    nest.x = 40;
    nest.y = 50;
    nest.width = 16;
    nest.height = 16;
    FM_StockDisplay_draw(&nest);
    CHECK(nested_ran == 1);
    CHECK(stock_draws == 2);
    CHECK(stock_in_filter == 2);
    CHECK(last_stock_part.resource == XP4_RES_NEST_TRIGGER);
}

int main(void)
{
    test_packed_reads_and_signed_coords();
    test_bounds_and_group_offsets();
    test_filter_chain_collect_and_nesting();
    if (failures) return EXIT_FAILURE;
    puts("stock_display_xp4: ok");
    return 0;
}
