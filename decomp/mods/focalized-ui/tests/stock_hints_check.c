/* Stock's hint line, read and replaced (../xpp/stock_hints.c), on lists as stock queues them. */
#include "../xpp/stock_hints.c"

#include "utest.h"
#include <stdlib.h>

volatile unsigned char ui_mode, osd_output_format;
struct stock_list ov48b_object_lists[20];
static unsigned int screen_width, queued, queued_width, queued_group;
static int font_busy;

unsigned int ov48b_display_width(void) { return screen_width; }
int x70_screen_overlay_register_feature(void (*painter)(void), unsigned int feature)
{
    (void)feature;
    return painter ? 0 : -1;
}
struct ov48b_resource_object *x70_osd_image_in_group(unsigned int group, int x, int y, const void *pixels,
    unsigned int width, unsigned int height, unsigned int stride, unsigned int drawn_width,
    unsigned int drawn_height)
{
    (void)x; (void)y; (void)height; (void)stride; (void)drawn_width; (void)drawn_height;
    ++queued;
    queued_group = group;
    queued_width = width;
    return (struct ov48b_resource_object *)(uintptr_t)pixels;
}

/* The heap, which may be full. */
static unsigned int borrowed;
static int heap_full;
void *x70_malloc(unsigned int bytes)
{
    if (heap_full) return 0;
    ++borrowed;
    return malloc(bytes);
}
void x70_free(void *block)
{
    --borrowed;
    free(block);
}

/* A font of solid 8-pixel letters. */
static unsigned char solid[8 * 16];
static int font_begin(const char *text, unsigned int length, unsigned int size, void **context)
{
    (void)text; (void)length; (void)size;
    *context = solid;
    return font_busy ? X70_GLYPHS_BUSY : 0;
}
static int font_glyph(unsigned int code, unsigned int size, struct x70_glyph_bitmap **cell, void *context)
{
    static struct x70_glyph_bitmap glyph;
    (void)code; (void)size; (void)context;
    memset(solid, 255, sizeof solid);
    glyph = (struct x70_glyph_bitmap){.width = 8, .height = 16, .advance = 8 * X70_GLYPH_SUBPIXEL, .alpha = solid};
    *cell = &glyph;
    return 0;
}
static int font_end(void *context) { (void)context; return 0; }
static const struct x70_glyph_rasterizer font = {.begin = font_begin, .rasterize = font_glyph, .end = font_end};
const struct x70_glyph_rasterizer *x70_glyphs_rasterizer(void) { return &font; }
unsigned int x70_utf8_next(const char **text, const char *end)
{
    unsigned int code = (unsigned char)*(*text)++;
    while (*text < end && ((unsigned char)**text & 0xc0u) == 0x80u) ++*text;
    return code;
}

static struct stock_object line, title, plate[2], header, shade;
static void append(unsigned int group, struct stock_object *object)
{
    struct stock_list *list = &ov48b_object_lists[group];
    object->next = 0;
    if (list->tail) list->tail->next = object;
    else list->head = object;
    list->tail = object;
}

/* CROP as stock queues it: the text's width is still unknown. */
static void crop(const unsigned short *text, int shaded)
{
    memset(ov48b_object_lists, 0, sizeof ov48b_object_lists);
    ui_mode = UI_MODE_PLAY;
    osd_output_format = 0;
    screen_width = LCD_WIDTH;
    queued = 0;
    font_busy = 0;
    static const unsigned short words[] = {'C', 'R', 'O', 'P', 0};
    title = (struct stock_object){.kind = KIND_TEXT, .text = words, .x = 80, .y = 24};
    line = (struct stock_object){.kind = KIND_TEXT, .text = text, .y = 408};
    header = (struct stock_object){.kind = KIND_BOX, .y = 24, .drawn_width = 640, .drawn_height = 48};
    plate[0] = (struct stock_object){.kind = KIND_BOX, .y = 408, .drawn_width = 360, .drawn_height = 48};
    plate[1] = (struct stock_object){.kind = KIND_BOX, .x = 360, .y = 408, .drawn_width = 20, .drawn_height = 24};
    shade = (struct stock_object){.kind = KIND_BOX, .y = 408, .drawn_width = 140, .drawn_height = 49};
    append(GROUP_TEXT, &title);
    append(GROUP_TEXT, &line);
    append(GROUP_PLATE, &plate[0]);
    append(GROUP_PLATE, &header);
    append(GROUP_PLATE, &plate[1]);
    if (shaded) append(GROUP_SHADE, &shade);
}

static const unsigned short yes_cancel[] = {
    0xe120, 0xf001, 'Y', 'E', 'S', ' ', ' ', 0xf000, 'C', 'A', 'N', 'C', 'E', 'L', 0};

UTEST(stock_hints, replaces_only_the_line)
{
    crop(yes_cancel, 1);
    draw();
    ASSERT_EQ(1u, queued);
    ASSERT_EQ((unsigned int)GROUP_TEXT, queued_group);
    ASSERT_TRUE(queued_width > 100 && queued_width < ROW_WIDTH);
    ASSERT_TRUE(ov48b_object_lists[GROUP_TEXT].head == &title && ov48b_object_lists[GROUP_TEXT].tail == &title);
    ASSERT_TRUE(title.next == 0);
    ASSERT_TRUE(ov48b_object_lists[GROUP_PLATE].head == &header && ov48b_object_lists[GROUP_PLATE].tail == &header);
    ASSERT_TRUE(header.next == 0);
    ASSERT_TRUE(!ov48b_object_lists[GROUP_SHADE].head && !ov48b_object_lists[GROUP_SHADE].tail);
}

UTEST(stock_hints, reads_keys_words_and_shade)
{
    crop(yes_cancel, 1);
    draw();
    ASSERT_EQ(2u, shown.count);
    ASSERT_STREQ("OK", shown.item[0].cap);
    ASSERT_STREQ("YES", shown.item[0].word);
    ASSERT_STREQ("BACK", shown.item[1].cap);
    ASSERT_STREQ("CANCEL", shown.item[1].word);
    ASSERT_EQ(1, shown.item[0].shaded);
    ASSERT_EQ(0, shown.item[1].shaded);
    crop(yes_cancel, 0);
    draw();
    ASSERT_EQ(0, shown.item[0].shaded);
}

UTEST(stock_hints, leaves_what_it_cannot_draw)
{
    static const unsigned short other[] = {0xf001, 0x6c7a, 0x5b9a, 0};   /* a word outside the font */
    static const unsigned short plain[] = {'P', 'L', 'E', 'A', 'S', 'E', 0};
    const unsigned short *const lines[] = {other, plain};
    for (unsigned int i = 0; i < 2; ++i) {
        crop(lines[i], 0);
        draw();
        ASSERT_EQ(0u, queued);
        ASSERT_TRUE(ov48b_object_lists[GROUP_TEXT].tail == &line);
    }
    crop(yes_cancel, 0);
    ui_mode = 3;
    draw();
    crop(yes_cancel, 0);
    screen_width = 1024;
    draw();
    shown_width = 0;
    crop(yes_cancel, 0);
    font_busy = 1;
    draw();
    ASSERT_EQ(0u, queued);
    ASSERT_TRUE(ov48b_object_lists[GROUP_TEXT].tail == &line && ov48b_object_lists[GROUP_PLATE].head == &plate[0]);
}

UTEST(stock_hints, borrows_the_picture_while_a_line_shows)
{
    crop(yes_cancel, 0);
    draw();
    crop(yes_cancel, 0);
    draw();
    ASSERT_EQ(1u, queued);
    ASSERT_EQ(1u, borrowed);
    crop(yes_cancel, 0);
    ui_mode = 3;
    draw();
    ASSERT_EQ(0u, borrowed);
    crop(yes_cancel, 0);
    heap_full = 1;
    draw();
    heap_full = 0;
    ASSERT_EQ(0u, queued);
    ASSERT_TRUE(ov48b_object_lists[GROUP_TEXT].tail == &line);
    draw();
    ASSERT_EQ(1u, queued);
}

UTEST_MAIN()
