/* Host check for display lists: writing items and text, overflow with the
 * space given back, replacing a span and compacting, and empty spans. */
#include "focal_display_list.h"
#include "utest.h"

#include <stdint.h>
#include <string.h>

static int *check_result;

/* The arena text an ASCII text of `n` bytes takes: its bytes and its run. */
#define T(n) ((n) + FOCAL_DL_RUN_BYTES(n))

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

#define CHECK_VALUE(condition) do { \
    if (!(condition)) *check_result = UTEST_TEST_FAILURE; \
} while (0)

static struct Focal_DLItem *add_rect(struct Focal_DLWriter *writer, int x)
{
    struct Focal_DLItem *item = Focal_DL_write(writer, FOCAL_DL_RECT);

    CHECK_VALUE(item);
    item->x = (int16_t)x;
    item->rgba = 0x1000u + (uint32_t)x;
    item->arg = 0x2000u + (uint32_t)x;
    return item;
}

static struct Focal_DLItem *add_text(struct Focal_DLWriter *writer, const char *utf8)
{
    struct Focal_DLItem *item = Focal_DL_writeText(writer, utf8, (uint32_t)strlen(utf8));

    CHECK_VALUE(item);
    return item;
}

static void expect_rect(const struct Focal_DLItem *item, int x)
{
    CHECK(item->op == FOCAL_DL_RECT);
    CHECK(item->x == x);
    CHECK(item->rgba == 0x1000u + (uint32_t)x);
    CHECK(item->arg == 0x2000u + (uint32_t)x);
}

static void expect_text(const struct Focal_DLArena *arena, const struct Focal_DLItem *item,
                        const char *utf8, uint32_t offset)
{
    uint32_t length = (uint32_t)strlen(utf8);

    CHECK(item->op == FOCAL_DL_TEXT);
    CHECK(FOCAL_DL_TEXT_LENGTH(item->arg) == length);
    CHECK(FOCAL_DL_TEXT_OFFSET(item->arg) == offset);
    CHECK(memcmp(Focal_DL_text(arena, item), utf8, length) == 0);
}

static void expect_span(const struct Focal_DLSpan *span, uint32_t first, uint32_t count,
                        uint32_t text_first, uint32_t text_bytes)
{
    CHECK(span->first == first);
    CHECK(span->count == count);
    CHECK(span->text_first == text_first);
    CHECK(span->text_bytes == text_bytes);
}

/* Focal_DLSpan_difference with every changed item's box joined into `box`. */
static unsigned int boxes_heard;
static void join_changed(void *context, const int16_t changed[4])
{
    int16_t *box = context;
    for (unsigned int i = 0; i < 4; ++i)
        if (!boxes_heard || (i < 2 ? changed[i] < box[i] : changed[i] > box[i])) box[i] = changed[i];
    ++boxes_heard;
}

static enum Focal_DLDifference difference(const struct Focal_DLArena *arena,
                                          const struct Focal_DLSpan *a,
                                          const struct Focal_DLSpan *b, int16_t box[4])
{
    boxes_heard = 0;
    return Focal_DLSpan_difference(arena, a, b, box ? join_changed : 0, box);
}

UTEST(display_list, writes_items_and_text)
{
    check_result = utest_result;
    struct Focal_DLItem items[8];
    char text[64];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = { 99, 99, 99, 99 };
    struct Focal_DLItem *rect, *label;

    /* Stale bytes must not show through fields an operation does not name. */
    memset(items, 0xa5, sizeof items);
    Focal_DLArena_init(&arena, items, 8, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);

    rect = Focal_DL_write(&writer, FOCAL_DL_RECT);
    CHECK(rect);
    CHECK(rect->op == FOCAL_DL_RECT && rect->a == 0 && rect->b == 0 && rect->c == 0);
    CHECK(rect->x == 0 && rect->y == 0 && rect->w == 0 && rect->h == 0);
    CHECK(rect->rgba == 0 && rect->arg == 0);
    rect->x = 8;
    rect->y = 16;
    rect->w = 800;
    rect->h = 320;
    rect->rgba = 0x112233ffu;
    rect->arg = 0x04040404u;

    label = Focal_DL_writeText(&writer, "SET-UP", 6);
    CHECK(label);
    label->x = 16;
    label->y = 24;
    label->w = 120;
    label->h = 24;
    label->a = 1;
    label->b = 24;
    label->c = 0xff; /* letter spacing -1 */
    label->rgba = 0xffffffffu;

    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    expect_span(&span, 0, 2, 0, T(6));
    CHECK(arena.items_used == 2 && arena.text_used == T(6));
    CHECK(items[0].x == 8 && items[0].rgba == 0x112233ffu && items[0].arg == 0x04040404u);
    expect_text(&arena, &items[1], "SET-UP", 0);
    CHECK(items[1].x == 16 && items[1].a == 1 && items[1].b == 24);
    CHECK((int8_t)items[1].c == -1);
}

UTEST(display_list, item_overflow_gives_back_the_space)
{
    check_result = utest_result;
    struct Focal_DLItem items[3];
    char text[32];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan kept = { 0, 0, 0, 0 }, refused = { 7, 7, 7, 7 }, again = { 0, 0, 0, 0 };

    Focal_DLArena_init(&arena, items, 3, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 1);
    add_text(&writer, "ab");
    CHECK(Focal_DLWriter_end(&writer, &kept) == 0);
    expect_span(&kept, 0, 2, 0, T(2));

    /* One slot remains; the second item overflows the arena. */
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_write(&writer, FOCAL_DL_RECT) == &items[2]);
    CHECK(Focal_DL_write(&writer, FOCAL_DL_RECT) == 0);
    CHECK(writer.overflow);
    CHECK(Focal_DL_writeText(&writer, "c", 1) == 0);
    CHECK(Focal_DLWriter_end(&writer, &refused) == -1);
    expect_span(&refused, 7, 7, 7, 7);
    CHECK(arena.items_used == 2 && arena.text_used == T(2));
    expect_rect(&items[0], 1);
    expect_text(&arena, &items[1], "ab", 0);

    /* The returned slot is available to the next list. */
    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 2);
    CHECK(Focal_DLWriter_end(&writer, &again) == 0);
    expect_span(&again, 2, 1, T(2), 0);
    expect_rect(&items[2], 2);
}

UTEST(display_list, text_overflow_gives_back_the_space)
{
    check_result = utest_result;
    struct Focal_DLItem items[8];
    char text[T(6) + T(2)];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan kept, refused = { 5, 5, 5, 5 };

    Focal_DLArena_init(&arena, items, 8, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "abcdef");
    CHECK(Focal_DLWriter_end(&writer, &kept) == 0);
    expect_span(&kept, 0, 1, 0, T(6));

    /* Room for "gh" remains, not for "i" too. */
    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "gh");
    CHECK(Focal_DL_writeText(&writer, "i", 1) == 0);
    CHECK(writer.overflow);
    CHECK(Focal_DLWriter_end(&writer, &refused) == -1);
    expect_span(&refused, 5, 5, 5, 5);
    CHECK(arena.items_used == 1 && arena.text_used == T(6));
    expect_text(&arena, &items[0], "abcdef", 0);
}

UTEST(display_list, text_length_is_limited_to_255_bytes)
{
    check_result = utest_result;
    struct Focal_DLItem items[4];
    char text[1024];
    char source[256];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span;
    struct Focal_DLItem *item;

    memset(source, 'a', sizeof source);
    Focal_DLArena_init(&arena, items, 4, text, sizeof text);

    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeText(&writer, source, 256) == 0);
    CHECK(writer.overflow);
    CHECK(Focal_DLWriter_end(&writer, &span) == -1);
    CHECK(arena.items_used == 0 && arena.text_used == 0);

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_writeText(&writer, source, 255);
    CHECK(item);
    CHECK(FOCAL_DL_TEXT_LENGTH(item->arg) == 255);
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    expect_span(&span, 0, 1, 0, T(255));
    CHECK(memcmp(Focal_DL_text(&arena, item), source, 255) == 0);
}

UTEST(display_list, text_offset_is_limited_to_24_bits)
{
    check_result = utest_result;
    struct Focal_DLItem items[2];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = { 3, 3, 3, 3 };

    /* The refusal writes nothing, so the text buffer is never touched. */
    Focal_DLArena_init(&arena, items, 2, 0, 0xffffffffu);
    arena.text_used = 0xfffffdu;
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeText(&writer, "abcd", 4) == 0);
    CHECK(writer.overflow);
    CHECK(Focal_DLWriter_end(&writer, &span) == -1);
    expect_span(&span, 3, 3, 3, 3);
    CHECK(arena.items_used == 0 && arena.text_used == 0xfffffdu);
}

UTEST(display_list, replaced_middle_span_compacts_in_position_order)
{
    check_result = utest_result;
    struct Focal_DLItem items[32];
    char text[256];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan a, b, c, b2, after_d;
    struct Focal_DLSpan *const named[] = { &c, &a, &b2 };

    Focal_DLArena_init(&arena, items, 32, text, sizeof text);

    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 1);
    add_text(&writer, "alpha");
    add_rect(&writer, 2);
    CHECK(Focal_DLWriter_end(&writer, &a) == 0);
    expect_span(&a, 0, 3, 0, T(5));

    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "beta");
    add_rect(&writer, 3);
    CHECK(Focal_DLWriter_end(&writer, &b) == 0);
    expect_span(&b, 3, 2, T(5), T(4));

    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 4);
    add_text(&writer, "gamma");
    CHECK(Focal_DLWriter_end(&writer, &c) == 0);
    expect_span(&c, 5, 2, T(5) + T(4), T(5));

    /* Replacing B appends a new list and leaves B's items and text as a hole. */
    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 5);
    add_text(&writer, "bee");
    add_rect(&writer, 6);
    CHECK(Focal_DLWriter_end(&writer, &b2) == 0);
    expect_span(&b2, 7, 3, 2 * T(5) + T(4), T(3));
    CHECK(arena.items_used == 10 && arena.text_used == 2 * T(5) + T(4) + T(3));

    /* The named order differs from the position order on purpose. */
    Focal_DLArena_compact(&arena, named, 3);
    expect_span(&a, 0, 3, 0, T(5));
    expect_span(&c, 3, 2, T(5), T(5));
    expect_span(&b2, 5, 3, 2 * T(5), T(3));
    CHECK(arena.items_used == 8 && arena.text_used == 2 * T(5) + T(3));

    expect_rect(&items[0], 1);
    expect_text(&arena, &items[1], "alpha", 0);
    expect_rect(&items[2], 2);
    expect_rect(&items[3], 4);
    expect_text(&arena, &items[4], "gamma", T(5));
    expect_rect(&items[5], 5);
    expect_text(&arena, &items[6], "bee", 2 * T(5));
    expect_rect(&items[7], 6);

    /* New lists append after the compacted ends. */
    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "z");
    CHECK(Focal_DLWriter_end(&writer, &after_d) == 0);
    expect_span(&after_d, 8, 1, 2 * T(5) + T(3), T(1));
    expect_text(&arena, &items[8], "z", 2 * T(5) + T(3));
}

UTEST(display_list, empty_spans_are_left_alone)
{
    check_result = utest_result;
    struct Focal_DLItem items[8];
    char text[T(2)];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan empty_a, dropped, x, empty_b, y;
    struct Focal_DLSpan *const live[] = { &empty_a, &x, &empty_b, &y };
    struct Focal_DLSpan *const empties[] = { &empty_a, &empty_b };

    Focal_DLArena_init(&arena, items, 8, text, sizeof text);

    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DLWriter_end(&writer, &empty_a) == 0);
    expect_span(&empty_a, 0, 0, 0, 0);
    CHECK(arena.items_used == 0 && arena.text_used == 0);
    /* Stale positions on an empty span: compaction must not rewrite them. */
    empty_a.first = 77;
    empty_a.text_first = 88;

    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 7);
    CHECK(Focal_DLWriter_end(&writer, &x) == 0);

    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 8);
    CHECK(Focal_DLWriter_end(&writer, &dropped) == 0);

    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DLWriter_end(&writer, &empty_b) == 0);
    expect_span(&empty_b, 2, 0, 0, 0);

    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "hi");
    CHECK(Focal_DLWriter_end(&writer, &y) == 0);
    expect_span(&y, 2, 1, 0, T(2));

    /* Only the live spans named here survive, moved down over the dropped one. */
    Focal_DLArena_compact(&arena, live, 4);
    expect_span(&empty_a, 77, 0, 88, 0);
    expect_span(&empty_b, 2, 0, 0, 0);
    expect_span(&x, 0, 1, 0, 0);
    expect_span(&y, 1, 1, 0, T(2));
    CHECK(arena.items_used == 2 && arena.text_used == T(2));
    expect_rect(&items[0], 7);
    expect_text(&arena, &items[1], "hi", 0);

    /* With no live span named, every span is dropped and the arena is empty. */
    Focal_DLArena_compact(&arena, empties, 2);
    expect_span(&empty_a, 77, 0, 88, 0);
    expect_span(&empty_b, 2, 0, 0, 0);
    CHECK(arena.items_used == 0 && arena.text_used == 0);
}

UTEST(display_list, custom_payload_copy_compact_and_compare)
{
    check_result = utest_result;
    struct Focal_DLItem items[8];
    char bytes[256];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan dead, a, b, c;
    struct Focal_DLSpan *live[] = {&c, &a, &b};
    unsigned char payload[] = {0, 255, 7, 0, 1};
    Focal_DLArena_init(&arena, items, 8, bytes, sizeof bytes);
    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "drop");
    CHECK(Focal_DLWriter_end(&writer, &dead) == 0);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeCustom(&writer, UINT32_MAX, payload, sizeof payload));
    CHECK(Focal_DLWriter_end(&writer, &a) == 0);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeCustom(&writer, UINT32_MAX, payload, sizeof payload));
    CHECK(Focal_DLWriter_end(&writer, &b) == 0);
    CHECK(items[a.first].rgba != items[b.first].rgba);
    CHECK(Focal_DLSpan_paintsSame(&arena, &a, &b));
    payload[2] ^= 1;
    CHECK(memcmp(Focal_DL_customPayload(&arena, &items[a.first]), payload, sizeof payload));
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeCustom(&writer, UINT32_MAX, payload, sizeof payload));
    CHECK(Focal_DLWriter_end(&writer, &c) == 0);
    CHECK(!Focal_DLSpan_paintsSame(&arena, &a, &c));
    Focal_DLArena_compact(&arena, live, 3);
    CHECK(a.first == 0 && b.first == 1 && c.first == 2);
    CHECK(items[a.first].rgba == 0 && Focal_DL_customSize(&items[a.first]) == sizeof payload);
    CHECK(Focal_DLSpan_paintsSame(&arena, &a, &b));
    CHECK(!Focal_DLSpan_paintsSame(&arena, &a, &c));
    items[b.first].arg ^= 1;
    CHECK(!Focal_DLSpan_paintsSame(&arena, &a, &b));
}

UTEST(display_list, custom_payload_limits_and_rollback)
{
    check_result = utest_result;
    struct Focal_DLItem items[2];
    static char bytes[FOCAL_DL_CUSTOM_PAYLOAD + 1];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {1, 2, 3, 4};
    Focal_DLArena_init(&arena, items, 2, bytes, sizeof bytes);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeCustom(&writer, 0, 0, 0));
    CHECK(Focal_DL_writeCustom(&writer, 1, bytes, FOCAL_DL_CUSTOM_PAYLOAD));
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    CHECK(Focal_DL_customSize(&items[1]) == FOCAL_DL_CUSTOM_PAYLOAD);
    Focal_DLArena_init(&arena, items, 2, bytes, sizeof bytes);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(!Focal_DL_writeCustom(&writer, 0, bytes, FOCAL_DL_CUSTOM_PAYLOAD + 1));
    CHECK(!Focal_DL_writeCustom(&writer, 0, 0, 0));
    CHECK(Focal_DLWriter_end(&writer, &span) == -1);
    CHECK(arena.items_used == 0 && arena.text_used == 0 && span.count == 2);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(!Focal_DL_writeCustom(&writer, 0, 0, 1));
    CHECK(Focal_DLWriter_end(&writer, &span) == -1);
    Focal_DLArena_init(&arena, items, 2, bytes, 2);
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(!Focal_DL_writeCustom(&writer, 0, bytes, 3));
    CHECK(Focal_DLWriter_end(&writer, &span) == -1);
}

static struct Focal_DLItem *add_item(struct Focal_DLWriter *writer, enum Focal_DLOp op,
                                    int x, int y, int w, int h)
{
    struct Focal_DLItem *item = Focal_DL_write(writer, op);

    CHECK_VALUE(item);
    item->x = (int16_t)x; item->y = (int16_t)y;
    item->w = (int16_t)w; item->h = (int16_t)h;
    item->rgba = 0xffffffffu;
    return item;
}

UTEST(display_list, difference_boxes_items_changed_in_place)
{
    check_result = utest_result;
    struct Focal_DLItem items[16];
    char text[16];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan a, b;
    struct Focal_DLItem *changed, *other;
    int16_t box[4];

    /* A stock value: a solid, a glyph and a second glyph. */
    Focal_DLArena_init(&arena, items, 16, text, 16);
    Focal_DLWriter_begin(&writer, &arena);
    add_item(&writer, FOCAL_DL_RECT, 80 * 8, 436 * 8, 560 * 8, 30 * 8);
    add_item(&writer, FOCAL_DL_IMAGE, 191 * 8, 436 * 8, 14 * 8, 30 * 8)->arg = 3;
    add_item(&writer, FOCAL_DL_IMAGE, 205 * 8, 436 * 8, 14 * 8, 30 * 8)->arg = 6;
    CHECK(Focal_DLWriter_end(&writer, &a) == 0);
    Focal_DLWriter_begin(&writer, &arena);
    add_item(&writer, FOCAL_DL_RECT, 80 * 8, 436 * 8, 560 * 8, 30 * 8);
    other = add_item(&writer, FOCAL_DL_IMAGE, 191 * 8, 436 * 8, 14 * 8, 30 * 8);
    other->arg = 3;
    changed = add_item(&writer, FOCAL_DL_IMAGE, 205 * 8, 436 * 8, 14 * 8, 30 * 8);
    changed->arg = 6;
    CHECK(Focal_DLWriter_end(&writer, &b) == 0);

    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_SAME);
    /* The last glyph's artwork changes: its box, one pixel around it. */
    changed->arg = 1;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    CHECK(box[0] == 204 && box[1] == 435 && box[2] == 220 && box[3] == 467);
    CHECK(difference(&arena, &a, &b, 0) == FOCAL_DL_DIFFERENT);
    CHECK(!Focal_DLSpan_paintsSame(&arena, &a, &b));
    /* Subpixel boxes round outward; two changes join. */
    other->x = 190 * 8 + 3;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    CHECK(box[0] == 189 && box[1] == 435 && box[2] == 220 && box[3] == 467);
    other->x = 191 * 8;
    /* A frame decoration is drawn in frame coordinates: no box. */
    changed->op |= FOCAL_DL_IN_FRAME;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    changed->op = FOCAL_DL_IMAGE;
    /* A different operation in the same place: no box. */
    changed->op = FOCAL_DL_RECT;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    changed->op = FOCAL_DL_IMAGE;
    /* Shadows, custom drawers and text can paint outside their boxes. */
    changed->op = FOCAL_DL_SHADOW;
    items[a.first + 2].op = FOCAL_DL_SHADOW;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    changed->op = items[a.first + 2].op = FOCAL_DL_CUSTOM;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
}

UTEST(display_list, difference_refuses_lists_that_do_not_line_up)
{
    check_result = utest_result;
    struct Focal_DLItem items[16];
    char text[2 * T(1)];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan a, b;
    struct Focal_DLItem *clip;
    int16_t box[4];

    Focal_DLArena_init(&arena, items, 16, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);
    add_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 80, 80);
    add_item(&writer, FOCAL_DL_RECT, 0, 0, 8, 8);
    add_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0);
    add_text(&writer, "A");
    CHECK(Focal_DLWriter_end(&writer, &a) == 0);
    Focal_DLWriter_begin(&writer, &arena);
    clip = add_item(&writer, FOCAL_DL_CLIP_PUSH, 0, 0, 80, 80);
    add_item(&writer, FOCAL_DL_RECT, 0, 0, 8, 8);
    add_item(&writer, FOCAL_DL_CLIP_POP, 0, 0, 0, 0);
    add_text(&writer, "B");
    CHECK(Focal_DLWriter_end(&writer, &b) == 0);
    /* Changed text: no box. */
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    items[b.first + 3] = items[a.first + 3];
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_SAME);
    /* A changed clip reveals or hides other items: no box. */
    clip->w = 40;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    clip->w = 80;
    /* One text item fewer: text has no box. */
    b.count = 3;
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
}

/* Stock REC items as the stock display lays them out: (op, x, y, w, h,
 * artwork) in whole pixels. */
struct stock_item { enum Focal_DLOp op; int x, y, w, h, arg; };

static void stock_span(struct Focal_DLArena *arena, const struct stock_item *list,
                       unsigned int count, struct Focal_DLSpan *span)
{
    struct Focal_DLWriter writer;
    unsigned int i;
    Focal_DLWriter_begin(&writer, arena);
    for (i = 0; i < count; ++i)
        add_item(&writer, list[i].op, list[i].x * 8, list[i].y * 8, list[i].w * 8,
                 list[i].h * 8)->arg = (uint32_t)list[i].arg;
    CHECK(Focal_DLWriter_end(&writer, span) == 0);
}

#define BAR {FOCAL_DL_RECT, 80, 436, 560, 30, 0}
#define ICON {FOCAL_DL_IMAGE, 322, 7, 36, 36, 0x84}
#define DIGIT_3 {FOCAL_DL_IMAGE, 360, 50, 14, 30, 3}
#define DIGIT_1 {FOCAL_DL_IMAGE, 374, 50, 14, 30, 1}
#define MARK {FOCAL_DL_IMAGE, 431, 458, 6, 8, 0x7e}

/* X-E2S 1.11 emulator, Q close after a menu round (2026-12-13): stock's next
 * REC frame inserted a row of 19 digits before its last item, and the whole
 * screen-sized stock layer was repainted. */
UTEST(display_list, difference_boxes_items_added_or_removed_between_equal_ends)
{
    check_result = utest_result;
    static const struct stock_item before[] = {BAR, ICON, MARK};
    static const struct stock_item inserted[] = {BAR, ICON, DIGIT_3, DIGIT_1, MARK};
    static const struct stock_item at_start[] = {DIGIT_3, DIGIT_1, ICON, MARK};
    static const struct stock_item appended[] = {BAR, ICON, MARK, DIGIT_3};
    static const struct stock_item moved[] = {BAR, {FOCAL_DL_IMAGE, 330, 7, 36, 36, 0x84},
                                              DIGIT_3, DIGIT_1, MARK};
    static const struct stock_item shadowed[] = {BAR, ICON, DIGIT_3,
                                                 {FOCAL_DL_SHADOW, 374, 50, 14, 30, 1}, MARK};
    static const struct stock_item clipped[] = {BAR, ICON, DIGIT_3,
                                                {FOCAL_DL_CLIP_PUSH, 374, 50, 14, 30, 0}, MARK};
    struct Focal_DLItem items[64];
    char text[16];
    struct Focal_DLArena arena;
    struct Focal_DLSpan a, b;
    int16_t box[4];

#define SPANS(left, right)                                                             \
    do {                                                                               \
        Focal_DLArena_init(&arena, items, 64, text, 16);                               \
        stock_span(&arena, left, sizeof left / sizeof left[0], &a);                    \
        stock_span(&arena, right, sizeof right / sizeof right[0], &b);                 \
    } while (0)
#define BOX(x0, y0, x1, y1) \
    CHECK(box[0] == (x0) && box[1] == (y0) && box[2] == (x1) && box[3] == (y1))

    /* Inserted between equal ends, and removed again: only their boxes. */
    SPANS(before, inserted);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    BOX(359, 49, 389, 81);
    CHECK(difference(&arena, &a, &b, 0) == FOCAL_DL_DIFFERENT);
    CHECK(difference(&arena, &b, &a, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    BOX(359, 49, 389, 81);
    /* At the start, in place of the bar: the digits and the bar. */
    SPANS(before, at_start);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    BOX(79, 49, 641, 467);
    /* Appended at the end. */
    SPANS(before, appended);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    BOX(359, 49, 375, 81);
    /* An item changed in place beside the insert joins the box. */
    SPANS(before, moved);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT_IN_BOXES);
    BOX(321, 6, 389, 81);
    /* An inserted item that paints outside its box, or a clip: no box. */
    SPANS(before, shadowed);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
    SPANS(before, clipped);
    CHECK(difference(&arena, &a, &b, box) == FOCAL_DL_DIFFERENT);
#undef BOX
#undef SPANS
}

UTEST(display_list, a_text_reserves_an_unresolved_run)
{
    check_result = utest_result;
    struct Focal_DLItem items[4];
    char text[64];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span;
    struct Focal_DLItem *item;
    const unsigned char *run;

    memset(text, 0xa5, sizeof text);
    Focal_DLArena_init(&arena, items, 4, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);
    /* "ISO" and U+00B0, a two-byte sequence: four code points. */
    item = Focal_DL_writeText(&writer, "ISO\xc2\xb0", 5);
    CHECK(item);
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    expect_span(&span, 0, 1, 0, 5 + FOCAL_DL_RUN_BYTES(4));
    run = Focal_DL_textRun(&arena, item);
    CHECK(run == (const unsigned char *)text + 5);
    CHECK(FOCAL_DL_RUN_SLOTS(run) == 4);
    CHECK(run[0] == 0 && run[1] == 0 && run[2] == 0);
    for (unsigned int i = 4; i < FOCAL_DL_RUN_HEADER; ++i) CHECK(run[i] == 0);
}

UTEST(display_list, runs_carry_to_the_same_text_laid_out_again)
{
    check_result = utest_result;
    struct Focal_DLItem items[8];
    char text[128];
    struct Focal_DLArena arena;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan a, b, c;
    unsigned char *from, *to;

    Focal_DLArena_init(&arena, items, 8, text, sizeof text);
    Focal_DLWriter_begin(&writer, &arena);
    add_rect(&writer, 1);
    add_text(&writer, "ON");
    CHECK(Focal_DLWriter_end(&writer, &a) == 0);
    from = Focal_DL_textRun(&arena, &items[a.first + 1]);
    memset(from, 7, 3);
    from[FOCAL_DL_RUN_HEADER] = 9;

    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "ON");
    CHECK(Focal_DLWriter_end(&writer, &b) == 0);
    Focal_DLSpan_keepRuns(&arena, &a, &b);
    to = Focal_DL_textRun(&arena, &items[b.first]);
    CHECK(memcmp(from, to, FOCAL_DL_RUN_BYTES(2)) == 0);

    /* Text of another length keeps its own unresolved run. */
    Focal_DLWriter_begin(&writer, &arena);
    add_text(&writer, "OFF");
    CHECK(Focal_DLWriter_end(&writer, &c) == 0);
    Focal_DLSpan_keepRuns(&arena, &a, &c);
    to = Focal_DL_textRun(&arena, &items[c.first]);
    CHECK(to[0] == 0 && FOCAL_DL_RUN_SLOTS(to) == 3);
}

UTEST_MAIN()
