/* Display list arena, writer and compaction. The contract is in
 * include/focal_display_list.h. */
#include "focal_display_list.h"

#include <string.h>



static int span_is_live(const struct Focal_DLSpan *span)
{
    return span->count != 0 || span->text_bytes != 0;
}

void Focal_DLArena_init(struct Focal_DLArena *arena,
                       struct Focal_DLItem *items, uint32_t item_capacity,
                       char *text, uint32_t text_capacity)
{
    arena->items = items;
    arena->item_capacity = item_capacity;
    arena->items_used = 0;
    arena->text = text;
    arena->text_capacity = text_capacity;
    arena->text_used = 0;
}

void Focal_DLWriter_begin(struct Focal_DLWriter *writer,
                         struct Focal_DLArena *arena)
{
    writer->arena = arena;
    writer->first = arena->items_used;
    writer->text_first = arena->text_used;
    writer->overflow = 0;
}

/* Once a list overflows, nothing more is appended to it: writer_end gives
 * back everything it wrote, so later items would only be discarded. */
struct Focal_DLItem *Focal_DL_write(struct Focal_DLWriter *writer,
                                 enum Focal_DLOp op)
{
    struct Focal_DLArena *arena = writer->arena;
    struct Focal_DLItem *item;

    if (writer->overflow || arena->items_used >= arena->item_capacity) {
        writer->overflow = 1;
        return 0;
    }
    item = &arena->items[arena->items_used++];
    memset(item, 0, sizeof *item);
    item->op = (uint8_t)op;
    return item;
}

/* The code points of `length` UTF-8 bytes: the bytes that do not continue
 * a sequence. */
static uint32_t code_points(const char *utf8, uint32_t length)
{
    uint32_t count = 0;
    while (length--) count += ((unsigned char)*utf8++ & 0xc0u) != 0x80u;
    return count;
}

struct Focal_DLItem *Focal_DL_writeText(struct Focal_DLWriter *writer,
                                      const char *utf8, uint32_t length)
{
    struct Focal_DLArena *arena = writer->arena;
    uint32_t offset = arena->text_used;
    const uint32_t slots = length ? code_points(utf8, length) : 0;
    const uint32_t bytes = length + FOCAL_DL_RUN_BYTES(slots);
    struct Focal_DLItem *item;
    unsigned char *run;

    /* The text and its run must fit the arena, the 8-bit length and the
     * 24-bit offset. */
    if (writer->overflow || length > FOCAL_DL_TEXT_MAX_BYTES
        || bytes > arena->text_capacity - arena->text_used
        || offset > FOCAL_DL_TEXT_OFFSET_LIMIT - bytes) {
        writer->overflow = 1;
        return 0;
    }
    item = Focal_DL_write(writer, FOCAL_DL_TEXT);
    if (!item)
        return 0;
    if (length)
        memcpy(arena->text + offset, utf8, length);
    run = (unsigned char *)arena->text + offset + length;
    memset(run, 0, FOCAL_DL_RUN_HEADER);
    run[3] = (unsigned char)slots;
    arena->text_used += bytes;
    item->arg = FOCAL_DL_TEXT_ARG(offset, length);
    return item;
}

struct Focal_DLItem *Focal_DL_writeCustom(struct Focal_DLWriter *writer,
                                        uint32_t drawer, const void *payload,
                                        uint32_t size)
{
    struct Focal_DLArena *arena = writer->arena;
    struct Focal_DLItem *item;
    if (writer->overflow || size > FOCAL_DL_CUSTOM_PAYLOAD || (size && !payload) ||
        size > arena->text_capacity - arena->text_used) {
        writer->overflow = 1;
        return 0;
    }
    item = Focal_DL_write(writer, FOCAL_DL_CUSTOM);
    if (!item) return 0;
    item->arg = drawer;
    item->rgba = arena->text_used;
    item->a = (uint8_t)size;
    item->b = (uint8_t)(size >> 8);
    if (size) memcpy(arena->text + arena->text_used, payload, size);
    arena->text_used += size;
    return item;
}

int Focal_DLWriter_end(struct Focal_DLWriter *writer, struct Focal_DLSpan *span)
{
    struct Focal_DLArena *arena = writer->arena;

    if (writer->overflow) {
        arena->items_used = writer->first;
        arena->text_used = writer->text_first;
        return -1;
    }
    span->first = writer->first;
    span->count = arena->items_used - writer->first;
    span->text_first = writer->text_first;
    span->text_bytes = arena->text_used - writer->text_first;
    return 0;
}

/* Spans are visited in ascending order of their item position. Each pass
 * picks the lowest live position above the last one moved, so no scratch
 * storage is needed and the caller's array stays untouched. A moved span
 * now starts at or below the last position moved, so it is never picked
 * again. Items and text are in the same order (the writer appends both in
 * step, and compaction preserves that), so each move slides down over
 * ground that is already free. */
void Focal_DLArena_compact(struct Focal_DLArena *arena,
                          struct Focal_DLSpan *const *spans, uint32_t count)
{
    uint32_t items_end = 0, text_end = 0;
    uint32_t cursor = 0;
    int moved_any = 0;

    for (;;) {
        struct Focal_DLSpan *next = 0;
        uint32_t i, j;

        for (i = 0; i < count; i++) {
            struct Focal_DLSpan *span = spans[i];

            if (!span || !span_is_live(span))
                continue;
            if (moved_any && span->first <= cursor)
                continue;
            if (!next || span->first < next->first)
                next = span;
        }
        if (!next)
            break;

        cursor = next->first;
        moved_any = 1;
        if (next->count)
            memmove(&arena->items[items_end], &arena->items[cursor],
                    next->count * sizeof arena->items[0]);
        if (next->text_bytes)
            memmove(arena->text + text_end, arena->text + next->text_first,
                    next->text_bytes);
        for (j = 0; j < next->count; j++) {
            struct Focal_DLItem *item = &arena->items[items_end + j];

            if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT) {
                uint32_t offset = FOCAL_DL_TEXT_OFFSET(item->arg);

                item->arg = FOCAL_DL_TEXT_ARG(
                    offset - next->text_first + text_end,
                    FOCAL_DL_TEXT_LENGTH(item->arg));
            } else if (FOCAL_DL_OP(item) == FOCAL_DL_CUSTOM) {
                item->rgba = item->rgba - next->text_first + text_end;
            }
        }
        next->first = items_end;
        next->text_first = text_end;
        items_end += next->count;
        text_end += next->text_bytes;
    }
    arena->items_used = items_end;
    arena->text_used = text_end;
}

/* The span walks and comparisons below are called from several places in
 * Focal_DLSpan_difference; inlined at this library's -O3 they cost about
 * 2.7 KB of camera code. */
#define OUT_OF_LINE __attribute__((noinline))

/* The next item at or after `i` of the span that paints or clips. */
static OUT_OF_LINE uint32_t next_drawing(const struct Focal_DLArena *arena,
                                         const struct Focal_DLSpan *span, uint32_t i)
{
    for (; i < span->count; ++i) {
        enum Focal_DLOp op = FOCAL_DL_OP(&arena->items[span->first + i]);
        if (Focal_DLOp_paints(op) || op == FOCAL_DL_CLIP_PUSH || op == FOCAL_DL_CLIP_POP)
            break;
    }
    return i;
}

static OUT_OF_LINE int items_equal(const struct Focal_DLArena *arena,
                                   const struct Focal_DLItem *x, const struct Focal_DLItem *y)
{
    if (FOCAL_DL_OP(x) == FOCAL_DL_CUSTOM)
        return x->op == y->op && x->a == y->a && x->b == y->b && x->c == y->c &&
            x->x == y->x && x->y == y->y && x->w == y->w && x->h == y->h &&
            x->arg == y->arg &&
            (!Focal_DL_customSize(x) ||
             !memcmp(Focal_DL_customPayload(arena, x), Focal_DL_customPayload(arena, y),
                     Focal_DL_customSize(x)));
    if (FOCAL_DL_OP(x) != FOCAL_DL_TEXT) return !memcmp(x, y, sizeof *x);
    return x->op == y->op && x->a == y->a && x->b == y->b && x->c == y->c &&
        x->x == y->x && x->y == y->y && x->w == y->w && x->h == y->h &&
        x->rgba == y->rgba &&
        FOCAL_DL_TEXT_LENGTH(x->arg) == FOCAL_DL_TEXT_LENGTH(y->arg) &&
        !memcmp(Focal_DL_text(arena, x), Focal_DL_text(arena, y),
                FOCAL_DL_TEXT_LENGTH(x->arg));
}

/* Operations that paint only inside their box, in content coordinates. */
static int boxed(const struct Focal_DLItem *item)
{
    const enum Focal_DLOp op = FOCAL_DL_OP(item);
    return !(item->op & FOCAL_DL_IN_FRAME) &&
        (op == FOCAL_DL_RECT || op == FOCAL_DL_BORDER || op == FOCAL_DL_IMAGE ||
         op == FOCAL_DL_GRADIENT);
}

/* log2(FOCAL_DL_SUBPIXEL). */
#define SUBPIXEL_SHIFT 3

/* Where the changed items go. */
struct changes {
    Focal_DLChanged changed;
    void *context;
};

static int16_t coordinate(int value)
{
    return (int16_t)(value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value);
}

/* Report the item's box in whole pixels, rounded outward and one more pixel
 * on each side for edge coverage. Layout writes no negative sizes. */
static void report(const struct changes *out, const struct Focal_DLItem *item)
{
    const int x0 = (item->x >> SUBPIXEL_SHIFT) - 1, y0 = (item->y >> SUBPIXEL_SHIFT) - 1;
    const int x1 = -(-(item->x + item->w) >> SUBPIXEL_SHIFT) + 1;
    const int y1 = -(-(item->y + item->h) >> SUBPIXEL_SHIFT) + 1;
    const int16_t box[4] = {coordinate(x0), coordinate(y0), coordinate(x1), coordinate(y1)};
    out->changed(out->context, box);
}

/* The last item before `end`, and at or after `floor`, of the span that
 * paints or clips; `end` when there is none. */
static OUT_OF_LINE uint32_t previous_drawing(const struct Focal_DLArena *arena,
                                             const struct Focal_DLSpan *span, uint32_t end,
                                             uint32_t floor)
{
    uint32_t i = end;
    while (i > floor) {
        enum Focal_DLOp op = FOCAL_DL_OP(&arena->items[span->first + --i]);
        if (Focal_DLOp_paints(op) || op == FOCAL_DL_CLIP_PUSH || op == FOCAL_DL_CLIP_POP)
            return i;
    }
    return end;
}

static OUT_OF_LINE uint32_t drawing_count(const struct Focal_DLArena *arena,
                                          const struct Focal_DLSpan *span, uint32_t i,
                                          uint32_t end)
{
    uint32_t count = 0;
    for (i = next_drawing(arena, span, i); i < end; i = next_drawing(arena, span, i + 1))
        ++count;
    return count;
}

/* Every item of [i, end) that paints or clips paints only inside its box,
 * which is reported. */
static int report_boxed(const struct Focal_DLArena *arena, const struct Focal_DLSpan *span,
                        uint32_t i, uint32_t end, const struct changes *out)
{
    for (i = next_drawing(arena, span, i); i < end; i = next_drawing(arena, span, i + 1)) {
        const struct Focal_DLItem *item = arena->items + span->first + i;
        if (!boxed(item)) return 0;
        report(out, item);
    }
    return 1;
}

enum Focal_DLDifference Focal_DLSpan_difference(const struct Focal_DLArena *arena,
                                               const struct Focal_DLSpan *a,
                                               const struct Focal_DLSpan *b,
                                               Focal_DLChanged changed, void *context)
{
    const struct changes out = {changed, context};
    uint32_t i = next_drawing(arena, a, 0), j = next_drawing(arena, b, 0);
    uint32_t end_a = a->count, end_b = b->count;
    /* The items both spans begin and end with paint the same, in the same
     * order relative to each other; only the items between them changed. */
    while (i < end_a && j < end_b &&
           items_equal(arena, arena->items + a->first + i, arena->items + b->first + j)) {
        i = next_drawing(arena, a, i + 1);
        j = next_drawing(arena, b, j + 1);
    }
    for (;;) {
        const uint32_t x = previous_drawing(arena, a, end_a, i);
        const uint32_t y = previous_drawing(arena, b, end_b, j);
        if (x == end_a || y == end_b ||
            !items_equal(arena, arena->items + a->first + x, arena->items + b->first + y))
            break;
        end_a = x;
        end_b = y;
    }
    const uint32_t changed_a = drawing_count(arena, a, i, end_a);
    const uint32_t changed_b = drawing_count(arena, b, j, end_b);
    if (!changed_a && !changed_b) return FOCAL_DL_SAME;
    if (!changed) return FOCAL_DL_DIFFERENT;
    if (changed_a == changed_b) {
        /* Items changed in place: only those that differ damage. */
        for (; i < end_a && j < end_b;
             i = next_drawing(arena, a, i + 1), j = next_drawing(arena, b, j + 1)) {
            const struct Focal_DLItem *x = arena->items + a->first + i;
            const struct Focal_DLItem *y = arena->items + b->first + j;
            if (items_equal(arena, x, y)) continue;
            if (x->op != y->op || !boxed(x)) return FOCAL_DL_DIFFERENT;
            report(&out, x);
            report(&out, y);
        }
    } else if (!report_boxed(arena, a, i, end_a, &out) ||
               !report_boxed(arena, b, j, end_b, &out))
        return FOCAL_DL_DIFFERENT; /* items added or removed between them */
    return FOCAL_DL_DIFFERENT_IN_BOXES;
}

int Focal_DLSpan_paintsSame(const struct Focal_DLArena *arena,
                            const struct Focal_DLSpan *a,
                            const struct Focal_DLSpan *b)
{
    return Focal_DLSpan_difference(arena, a, b, 0, 0) == FOCAL_DL_SAME;
}

void Focal_DLSpan_keepRuns(const struct Focal_DLArena *arena, const struct Focal_DLSpan *from,
                           const struct Focal_DLSpan *to)
{
    uint32_t i = 0, j = 0;
    for (;; ++i, ++j) {
        while (i < from->count && FOCAL_DL_OP(&arena->items[from->first + i]) != FOCAL_DL_TEXT) ++i;
        while (j < to->count && FOCAL_DL_OP(&arena->items[to->first + j]) != FOCAL_DL_TEXT) ++j;
        if (i >= from->count || j >= to->count) return;
        const struct Focal_DLItem *x = &arena->items[from->first + i];
        const struct Focal_DLItem *y = &arena->items[to->first + j];
        const unsigned char *source = Focal_DL_textRun(arena, x);
        unsigned char *target = Focal_DL_textRun(arena, y);
        if (FOCAL_DL_TEXT_LENGTH(x->arg) != FOCAL_DL_TEXT_LENGTH(y->arg) ||
            FOCAL_DL_RUN_SLOTS(source) != FOCAL_DL_RUN_SLOTS(target))
            return;
        if (source != target)
            memcpy(target, source, FOCAL_DL_RUN_BYTES(FOCAL_DL_RUN_SLOTS(source)));
    }
}
