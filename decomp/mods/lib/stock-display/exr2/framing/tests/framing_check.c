/* The framing's canvas packets, against independently specified crops and lines. */
#include "fm_exr2_framing.h"
#include "fm_stock_display_framing.h"
#include "fm_canvas_guides.h"
#include "fm_camera_state.h"
#include "x70_menu.h"
#include "ui/panels/panel_descriptor_state_views.h"
#include "ui/render/ov48b_state.h"
#include "drivers/display/output_configuration_state.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The stock packet with a type word (92 bytes). */
struct packet {
    unsigned int type, resource, value, style;
    short x, y;
    unsigned short first, second, width, height;
    unsigned int reserved_1c[3];
    short clip_x, clip_y;
    unsigned short clip_width, clip_height;
    unsigned int reserved_30[3];
    unsigned int attribute, opacity;
    unsigned int reserved_44[6];
};
_Static_assert(sizeof(struct packet) == 92, "packet");

enum { FILL = 0xff000000u, FIRST = 19, SECOND = 23, LINE_COLOR = 0xffffff64u };
struct box { int x, y, width, height; unsigned int opacity; };
static struct box drawn[16];
static unsigned int boxes, custom_draws;
static int portrait_canvas, custom_guide;
static struct x70_frame_rectangle custom_frame;
static unsigned long long stock_setting;

int camera_mode = FM_CAMERA_STATE_REC;
static int overlay_open;
__typeof__(menu_cursor) menu_cursor;
__typeof__(ov48b_palette) ov48b_palette;
__typeof__(display_configuration_selection) display_configuration_selection;
int x70_menu_overlay_active(void) { return overlay_open; }
unsigned long long overlay_setting_value_with_overrides(unsigned int setting)
{
    assert(setting == 230);
    return stock_setting;
}

void overlay_draw_canvas_packet(void *data)
{
    struct packet p;
    struct box box;
    memcpy(&p, data, sizeof p);
    assert(p.resource == FILL && p.style == 5 && p.attribute == 0x12 && ov48b_palette.reuse_disabled);
    /* The fill is overdrawn by a pixel and clipped to its box. */
    assert(p.width == p.clip_width + 1 && p.height == p.clip_height + 1);
    box = (struct box){p.clip_x - p.first, p.clip_y - p.second, p.clip_width, p.clip_height, p.opacity};
    if (portrait_canvas) box = (struct box){box.y, box.x, box.height, box.width, p.opacity};
    assert(boxes < sizeof drawn / sizeof *drawn);
    drawn[boxes++] = box;
}

void FM_CanvasGuides_draw(int guide, const struct x70_frame_rectangle *frame, int portrait, int wide,
                          unsigned int fill, unsigned short first, unsigned short second)
{
    (void)wide;
    assert(fill == FILL && portrait == portrait_canvas && first == FIRST && second == SECOND);
    custom_guide = guide;
    custom_frame = *frame;
    ++custom_draws;
}

static struct FM_StockDisplayFraming answer;
static void answer_query(const struct FM_StockDisplayFramingQuery *query)
{
    const bool previewing = query->picker && answer.previewing;
    if (!answer.framed && !answer.guided) return;
    *query->framing = answer;
    query->framing->previewing = previewing;
}
FM_ON(FM_StockDisplayFramingQuery, answer_query);

/* Encoder-aligned crops of the 4896x3264 picture. */
static const struct { uint16_t aspect[2], photo[2]; } crops[] = {
    {{3, 2}, {4896, 3264}}, {{16, 9}, {4896, 2760}}, {{1, 1}, {3264, 3264}}, {{4, 3}, {4352, 3264}},
    {{65, 24}, {4896, 1808}}, {{17, 6}, {4896, 1728}}, {{3, 4}, {2448, 3264}}, {{7, 6}, {3808, 3264}},
    {{5, 4}, {4080, 3264}},
};
static void crop(unsigned int i)
{
    answer.framed = true;
    answer.aspect_width = crops[i].aspect[0];
    answer.aspect_height = crops[i].aspect[1];
    answer.photo_width = crops[i].photo[0];
    answer.photo_height = crops[i].photo[1];
}

static int nearest(long long n, long long d) { return (int)((n + d / 2) / d); }
static struct box expected_frame(int wide)
{
    const long long width = (long long)answer.photo_width * answer.stretch, height = answer.photo_height * 100LL;
    int w = 720, h = 480;
    if (width * 480 >= height * 720) h = nearest(height * 720, width);
    else w = nearest(width * 480, height);
    if (!wide) w = nearest(w * 8, 9);
    return (struct box){((wide ? 720 : 640) - w) / 2, (480 - h) / 2, w, h, 0};
}

static unsigned int next_line;
static void expect(int x, int y, int width, int height, unsigned int opacity)
{
    const struct box *b = &drawn[next_line++];
    assert(next_line <= boxes);
    if (b->x != x || b->y != y || b->width != width || b->height != height || b->opacity != opacity) {
        fprintf(stderr, "box %u: %d,%d %dx%d %x, expected %d,%d %dx%d %x\n", next_line - 1, b->x, b->y,
                b->width, b->height, b->opacity, x, y, width, height, opacity);
        assert(0);
    }
}

static void expect_guide(struct box f, unsigned long long kind, int wide)
{
    int i, columns, rows, physical, span;
    if (kind == 0 || kind == 3) {
        columns = kind ? 6 : 3;
        rows = kind ? 4 : 3;
        for (i = 1; i < columns; ++i) expect(f.x + nearest(f.width * i, columns) - 1, f.y, 2, f.height, 50);
        for (i = 1; i < rows; ++i) expect(f.x, f.y + nearest(f.height * i, rows) - 1, f.width, 2, 50);
        return;
    }
    /* The largest centered 16:9 frame inside the picture. */
    physical = wide ? f.width : f.width * 9 / 8;
    if (physical * 9 <= f.height * 16) {
        span = nearest(physical * 9, 16);
        expect(f.x, f.y + (f.height - span) / 2, f.width, 2, 50);
        expect(f.x, f.y + (f.height + span) / 2 - 2, f.width, 2, 50);
        return;
    }
    span = nearest(f.height * 16, 9);
    if (!wide) span = nearest(span * 8, 9);
    expect(f.x + (f.width - span) / 2, f.y, 2, f.height, 50);
    expect(f.x + (f.width + span) / 2 - 2, f.y, 2, f.height, 50);
}

static void expect_outside(struct box f, int wide)
{
    const int canvas = wide ? 720 : 640;
    if (answer.outside == FM_STOCK_DISPLAY_OUTSIDE_LINE) {
        expect(f.x, f.y, f.width, 3, LINE_COLOR);
        expect(f.x, f.y + f.height - 3, f.width, 3, LINE_COLOR);
        expect(f.x, f.y + 3, 3, f.height - 6, LINE_COLOR);
        expect(f.x + f.width - 3, f.y + 3, 3, f.height - 6, LINE_COLOR);
        return;
    }
    const unsigned int opacity = answer.outside == FM_STOCK_DISPLAY_OUTSIDE_BLACK ? 100 : 50;
    if (f.x) {
        expect(0, 0, f.x, 480, opacity);
        expect(f.x + f.width, 0, canvas - f.x - f.width, 480, opacity);
    }
    if (f.y) {
        expect(f.x, 0, f.width, f.y, opacity);
        expect(f.x, f.y + f.height, f.width, 480 - f.y - f.height, opacity);
    }
}

static const struct FM_Exr2FramingGrid shown = {FILL, 1}, hidden = {FILL, 0};
static int draw(const struct FM_Exr2FramingGrid *grid, int portrait, int wide)
{
    boxes = next_line = custom_draws = 0;
    portrait_canvas = portrait;
    return FM_Exr2Framing_grid(grid, portrait, wide, FIRST, SECOND);
}

static void check_every_layout(void)
{
    static const unsigned int stretches[] = {100, 125, 133, 150, 160, 180, 200};
    static const int layouts[][2] = {{0, 0}, {1, 0}, {0, 1}};
    unsigned int c, s, l, o;
    int guide;
    for (c = 0; c < sizeof crops / sizeof *crops; ++c)
        for (s = 0; s < sizeof stretches / sizeof *stretches; ++s)
            for (l = 0; l < 3; ++l)
                for (guide = FM_STOCK_DISPLAY_GUIDE_GRID_9; guide <= FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO; ++guide)
                    for (o = 0; o < 3; ++o) {
                        static const unsigned int keys[] = {[FM_STOCK_DISPLAY_GUIDE_GRID_9] = 0,
                            [FM_STOCK_DISPLAY_GUIDE_GRID_24] = 3, [FM_STOCK_DISPLAY_GUIDE_HD_FRAMING] = 1};
                        const int portrait = layouts[l][0], wide = layouts[l][1];
                        struct box frame;
                        crop(c);
                        answer.stretch = (uint16_t)stretches[s];
                        answer.outside = (uint8_t)o;
                        answer.guide = (int8_t)guide;
                        frame = expected_frame(wide);
                        assert(draw(&shown, portrait, wide) == 1);
                        if (guide == FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO)
                            assert(custom_draws == 1 && custom_guide == guide && custom_frame.left == frame.x &&
                                   custom_frame.top == frame.y && custom_frame.width == frame.width &&
                                   custom_frame.height == frame.height);
                        else
                            expect_guide(frame, keys[guide], wide);
                        expect_outside(frame, wide);
                        assert(next_line == boxes);
                        /* Stock's own setting draws the same guide. */
                        if (guide != FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO) {
                            const unsigned int count = boxes;
                            stock_setting = keys[guide];
                            answer.guide = FM_STOCK_DISPLAY_GUIDE_STOCK;
                            assert(draw(&shown, portrait, wide) == 1 && boxes == count);
                        }
                    }
}

static void check_switches(void)
{
    crop(4); /* 65:24: two bands on the wide canvas */
    answer.stretch = 100;
    answer.outside = FM_STOCK_DISPLAY_OUTSIDE_BLACK;
    answer.guide = FM_STOCK_DISPLAY_GUIDE_GRID_9;
    assert(draw(&hidden, 0, 1) == 1 && boxes == 2);
    answer.guide_held = true;
    assert(draw(&hidden, 0, 1) == 1 && boxes == 6);
    answer.guide = FM_STOCK_DISPLAY_GUIDE_NONE;
    assert(draw(&shown, 0, 1) == 1 && boxes == 2);
    answer.guide_held = false;
    /* A menu, another mode or a mounted editor leaves the grid to stock. */
    menu_cursor.active_1368 = 1;
    assert(!draw(&shown, 0, 1) && !boxes);
    menu_cursor.active_1368 = 0;
    camera_mode = 4;
    assert(!draw(&shown, 0, 1) && !boxes);
    camera_mode = 3;
    overlay_open = 1;
    assert(!draw(&shown, 0, 1) && !boxes);
    overlay_open = 0;
    /* Without a feature, stock draws. */
    answer = (struct FM_StockDisplayFraming){0};
    assert(!draw(&shown, 0, 1) && !boxes);
    FM_Exr2Framing_clean(&shown, 0, 1);
    FM_Exr2Framing_review(&shown, 1);
    FM_Exr2Framing_picker(&shown);
    assert(!boxes);
}

static void check_other_screens(void)
{
    answer = (struct FM_StockDisplayFraming){.stretch = 100, .guided = true, .guide = FM_STOCK_DISPLAY_GUIDE_GRID_9};
    crop(4);
    answer.outside = FM_STOCK_DISPLAY_OUTSIDE_LINE;
    boxes = 0;
    FM_Exr2Framing_clean(&shown, 0, 1);
    assert(boxes == 4 && drawn[0].opacity == LINE_COLOR);
    /* The picture after a shot is always covered in black, and only for an added proportion. */
    boxes = 0;
    FM_Exr2Framing_review(&shown, 1);
    assert(boxes == 2 && drawn[0].opacity == 100);
    crop(1);
    boxes = 0;
    FM_Exr2Framing_review(&shown, 1);
    assert(!boxes);
    /* Behind a picker only while it previews. */
    FM_Exr2Framing_picker(&shown);
    assert(!boxes);
    answer.previewing = true;
    FM_Exr2Framing_picker(&shown);
    assert(boxes == 8);
    answer.previewing = false;
}

static void check_viewfinder(void)
{
    /* The live view field of the 1024x768 viewfinder: 1024x682 from row 43. */
    display_configuration_selection.primary_source = 1;
    display_configuration_selection.scale.target_width = 1024;
    display_configuration_selection.scale.target_height = 682;
    crop(0);
    answer.outside = FM_STOCK_DISPLAY_OUTSIDE_LINE;
    answer.guide = FM_STOCK_DISPLAY_GUIDE_NONE;
    assert(draw(&shown, 0, 0) == 1 && boxes == 4);
    assert(drawn[0].x == 0 && drawn[0].y == 27 && drawn[0].width == 639 && drawn[1].y + 3 == 27 + 426);
    display_configuration_selection.primary_source = 0;
}

int main(void)
{
    answer.guided = true;
    check_every_layout();
    check_switches();
    check_other_screens();
    check_viewfinder();
    return 0;
}
