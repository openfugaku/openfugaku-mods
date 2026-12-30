/* A thin straight line (Line.h): one quad per segment, drawn by a custom
 * layer the size of the element's parent. Every other toolkit box is
 * axis-aligned, so a leader or a connector needs its own triangles. */
#include "api.h"
#include "Line.h"
#include "Custom.h"
#include "focal_ui.h"
#include "focal_layer_gl.h"
#include "focal_layer_layout.h"
#include "x70_gles.h"

#define LINE_SLOTS 8
#define LINE_SEGMENTS (FOCAL_LINE_POINTS - 1)
#define LINE_VERTICES (4 * LINE_SEGMENTS)

struct line_vertex {
    short x, y;
    unsigned char rgba[4];
};

struct line_slot {
    struct line_vertex vertices[LINE_VERTICES];
    unsigned int signature;   /* the geometry drawn, so a still line keeps its serial */
    unsigned char segments;
    unsigned int serial;
    unsigned int used;
};

/* What the page asked for and what the layer actually drew, for the tools. */
volatile unsigned int Focalized_lineDraws;
volatile unsigned int Focalized_lineLastBox[4];

static struct line_slot lines[LINE_SLOTS];
static unsigned int line_serial;
static unsigned int line_use;
static int line_drawer;

static const unsigned short line_indices[] = {
    0, 1, 2, 0, 2, 3,
    4, 5, 6, 4, 6, 7,
};

static int line_draw(void *context, const struct Focal_LayerGLCustomFrame *frame)
{
    struct line_vertex screen[LINE_VERTICES];
    const struct line_slot *line;
    const struct Focal_LayerGLCustomValues values = Focal_LayerGL_readValues(frame);
    (void)context;
    if (values.param >= LINE_SLOTS) return 0;
    line = &lines[values.param];
    if (!line->serial || !line->segments || values.value != line->serial) return 0;
    Focalized_lineLastBox[0] = frame->box[0];
    Focalized_lineLastBox[1] = frame->box[1];
    Focalized_lineLastBox[2] = frame->box[2];
    Focalized_lineLastBox[3] = frame->box[3];
    ++Focalized_lineDraws;
    if (frame->box[2] <= frame->box[0]) return 0;
    /* A custom layer draws in screen coordinates: its own box's origin is the
     * origin the line's points are measured from. */
    for (unsigned int i = 0; i < LINE_VERTICES; ++i) {
        screen[i] = line->vertices[i];
        screen[i].x = (short)(screen[i].x + frame->box[0]);
        screen[i].y = (short)(screen[i].y + frame->box[1]);
        for (unsigned int color = 0; frame->light != 1.0f && color < 3; ++color)
            screen[i].rgba[color] =
                (unsigned char)((float)screen[i].rgba[color] * frame->light + 0.5f);
    }
    gles_disable(GL_TEXTURE_2D);
    gles_disable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_COLOR_ARRAY);
    gles_enable(GL_BLEND);
    gles_bind_buffer(GL_ARRAY_BUFFER, 0);
    gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gles_vertex_pointer(2, GL_SHORT, sizeof(struct line_vertex), &screen[0].x);
    gles_color_pointer(4, GL_UNSIGNED_BYTE, sizeof(struct line_vertex), &screen[0].rgba);
    gles_draw_elements(GL_TRIANGLES, (int)(6 * line->segments), GL_UNSIGNED_SHORT, line_indices);
    return 0;
}

static void line_register(void)
{
    if (line_drawer) return;
    line_drawer = Focal_LayerGL_registerEnabledCustom(&(struct Focal_LayerGLCustom){
        .draw = line_draw, .context = 0, .dims = 1,
    });
}

static int line_isqrt(int value)
{
    unsigned int root = 0, bit = 1u << 30, square = (unsigned int)value;
    while (bit > square) bit >>= 2;
    while (bit) {
        if (square >= root + bit) { square -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    return (int)root;
}

/* One segment as a quad: each end is a run of pixels across the axis the
 * segment moves least along, as long as the stroke is thick there. A quad
 * turned square to the segment would round a stroke one pixel wide to no
 * pixels at every slant. */
static void line_segment(struct line_vertex *out, int x1, int y1, int x2, int y2,
                         int width, const unsigned char *rgba)
{
    const int dx = x2 - x1, dy = y2 - y1;
    const int across = dx < 0 ? -dx : dx, down = dy < 0 ? -dy : dy;
    const int steep = down > across, longest = steep ? down : across;
    const int stroke = width > 0 ? width : 1;
    const int run = longest ?
        (stroke * line_isqrt(dx * dx + dy * dy) + longest / 2) / longest : stroke;
    const int before = run / 2, after = run - before;
    for (unsigned int i = 0; i < 4; ++i) {
        const int side = i < 2 ? -before : after;
        const int x = i == 0 || i == 3 ? x1 : x2, y = i == 0 || i == 3 ? y1 : y2;
        out[i].x = (short)(steep ? x + side : x);
        out[i].y = (short)(steep ? y : y + side);
        out[i].rgba[0] = rgba[0];
        out[i].rgba[1] = rgba[1];
        out[i].rgba[2] = rgba[2];
        out[i].rgba[3] = rgba[3];
    }
}

static unsigned int line_signature(const struct Focal_LineProps *props)
{
    unsigned int hash = 2166136261u;
    const unsigned char *bytes = (const unsigned char *)props->points;
    hash = (hash ^ props->count) * 16777619u;
    hash = (hash ^ (unsigned int)props->color.r) * 16777619u;
    hash = (hash ^ (unsigned int)props->color.g) * 16777619u;
    hash = (hash ^ (unsigned int)props->color.b) * 16777619u;
    hash = (hash ^ (unsigned int)props->color.a) * 16777619u;
    hash = (hash ^ (unsigned int)(props->width * 4.0f)) * 16777619u;
    for (unsigned int i = 0; i < props->count * (unsigned int)sizeof(struct Focal_LinePoint); ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

void Focal_Line(struct Focal_LineProps props)
{
    struct line_slot *line;
    unsigned int slot, signature;
    unsigned char rgba[4];
    if (!line_drawer) line_register();
    if (line_drawer < 1 || props.count < 2 || props.count > FOCAL_LINE_POINTS) return;
    signature = line_signature(&props);
    slot = LINE_SLOTS;
    unsigned int oldest = 0;
    for (unsigned int i = 0; i < LINE_SLOTS; ++i) {
        if (lines[i].serial && lines[i].signature == signature) {
            slot = i;
            break;
        }
        if (lines[i].used < lines[oldest].used) oldest = i;
    }
    if (slot == LINE_SLOTS) slot = oldest;
    line = &lines[slot];
    line->used = ++line_use;
    if (line->signature != signature || !line->serial) {
        rgba[0] = props.color.r;
        rgba[1] = props.color.g;
        rgba[2] = props.color.b;
        rgba[3] = props.color.a;
        line->segments = (unsigned char)(props.count - 1u);
        for (unsigned int i = 0; i < line->segments; ++i)
            line_segment(&line->vertices[4 * i],
                         (int)props.points[i].x, (int)props.points[i].y,
                         (int)props.points[i + 1u].x, (int)props.points[i + 1u].y,
                         (int)props.width, rgba);
        line->signature = signature;
        line->serial = ++line_serial;
    }
    /* The toolkit draws a custom only inside an element of its own size: a
     * floating box the size of the parent, holding the custom. */
    CLAY(FOCAL_ID("line"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(props.box_width),
                              CLAY_SIZING_FIXED(props.box_height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 1},
    }) {
        Focal_Custom(FOCAL_ID("line-drawer"), (uint32_t)line_drawer, line->serial, slot,
                     props.box_width, props.box_height);
    }
}
