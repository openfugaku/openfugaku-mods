#include "InlineText.h"
#include "components_internal.h"

struct cursor { unsigned int run, offset; };
struct token { struct cursor next; const char *chars; unsigned int length, index; float width, height; int box; };

static struct token next_token(const struct Focal_InlineRun *runs, unsigned int count,
                               struct cursor at, const Clay_TextElementConfig *config,
                               int line_start)
{
    struct token t = {0};
    while (at.run < count) {
        const struct Focal_InlineRun *r = &runs[at.run];
        if (r->kind == FOCAL_INLINE_BOX) {
            t.index = at.run; t.box = 1; t.width = r->width; t.height = r->height;
            t.next = (struct cursor){at.run + 1, 0}; return t;
        }
        if (!r->text || at.offset >= r->length) { ++at.run; at.offset = 0; continue; }
        if (line_start) while (at.offset < r->length && r->text[at.offset] == ' ') ++at.offset;
        if (at.offset == r->length) { ++at.run; at.offset = 0; continue; }
        unsigned int start = at.offset;
        while (at.offset < r->length && r->text[at.offset] == ' ') ++at.offset;
        while (at.offset < r->length && r->text[at.offset] != ' ') ++at.offset;
        t.chars = r->text + start; t.length = at.offset - start; t.index = at.run;
        Clay_TextElementConfig copy = *config;
        t.width = Focal_measureText((Clay_StringSlice){.chars = t.chars, .baseChars = r->text,
                                                       .length = (int32_t)t.length}, &copy).width;
        t.next = at; return t;
    }
    t.next = at; return t;
}

void Focal_InlineText(Clay_ElementId id, const struct Focal_InlineRun *runs,
                      unsigned int count, float width,
                      const Clay_TextElementConfig *text, float line_height)
{
    if (!runs || !text || width <= 0 || line_height <= 0) return;
    FOCAL_COMPONENT(InlineText) { FOCAL_KEYED(id.id) {
        CLAY(id, {.layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIT(0)},
                              .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
            struct cursor at = {0, 0}; unsigned int line = 0;
            while (at.run < count) {
                struct cursor end = at, break_at = at;
                float used = 0; unsigned int items = 0;
                int have_break = 0, previous_space = 0;
                for (;;) {
                    struct token t = next_token(runs, count, end, text, !items);
                    if (!t.box && !t.length) { end = t.next; break; }
                    int space = !t.box && t.length && t.chars[0] == ' ';
                    if (items && (t.box || space || previous_space)) {
                        /* Keep the boundary before whitespace, not after it. */
                        if (!previous_space || !have_break) break_at = end;
                        have_break = 1;
                    }
                    if (items && used + t.width > width && have_break) {
                        end = break_at;
                        break;
                    }
                    used += t.width; end = t.next; ++items;
                    previous_space = !t.box && t.length && t.chars[t.length - 1] == ' ';
                }
                if (!items) break;
                CLAY(FOCAL_IDI("line", line++), {.layout = {
                    .sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(line_height)},
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}}) {
                    unsigned int item = 0;
                    while (at.run != end.run || at.offset != end.offset) {
                        struct token t = next_token(runs, count, at, text, !item++);
                        if (!t.box && !t.length) { at = t.next; break; }
                        if (t.box) {
                            CLAY(FOCAL_IDI("box", t.index), {.layout = {.sizing = {
                                CLAY_SIZING_FIXED(t.width), CLAY_SIZING_FIXED(t.height)}}}) {
                                if (runs[t.index].box) runs[t.index].box(runs[t.index].context, t.index);
                            }
                        } else {
                            Clay_String s = {.chars = t.chars, .length = (int32_t)t.length};
                            Clay_TextElementConfig cfg = *text; cfg.wrapMode = CLAY_TEXT_WRAP_NONE;
                            CLAY_TEXT(s, cfg);
                        }
                        at = t.next;
                    }
                }
                at = end;
            }
        }
    } }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

static void preview_lock(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    FOCAL_VECTOR_ICON(.id = X70_ICON_LOCK, .width = 22, .height = 22,
                      .color = Focal_theme()->text);
}

FOCAL_PREVIEW("Inline network status",
              .description = "An inline lock icon stays with its text as a network status wraps onto a second line.", .height = 150) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        static const struct Focal_InlineRun runs[] = {
            {.kind = FOCAL_INLINE_TEXT, .text = "Studio Wi-Fi is protected ", .length = sizeof "Studio Wi-Fi is protected " - 1},
            {.kind = FOCAL_INLINE_BOX, .width = 22, .height = 22, .box = preview_lock},
            {.kind = FOCAL_INLINE_TEXT, .text = " and connects automatically.", .length = sizeof " and connects automatically." - 1},
        };
        const Clay_TextElementConfig text = {.fontSize = 29, .textColor = Focal_theme()->text};
        Focal_InlineText(FOCAL_ID("status"), runs, sizeof runs / sizeof runs[0], 440, &text, 40);
    }
}
#endif
