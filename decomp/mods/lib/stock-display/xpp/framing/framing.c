/* X-Processor Pro: the framing over live view drawn as OSD rectangles, on the
 * shooting screens and, with the previewed values, behind a mod chooser.
 *
 * The OSD is an object list rebuilt on each screen draw: the UI thread submits
 * static 0x54-byte objects with osd_line_object_draw (0x23b6fec) and the seg5
 * render thread draws them. Type-7 objects are rectangles: +0x10/+0x12 x/y,
 * +0x14/+0x16 the screen offset, +0x18/+0x1a w/h, +0x3c..+0x3f alpha %, b, g,
 * r.
 *
 * The rectangles go in at the shooting screens' guide drawers (grid 0x245ede4,
 * custom lines 0x245e504 and 0x245f39c), which each shooting screen's draw
 * function calls before its own objects, so the framing lies under the
 * shooting information as the X70's does. The drawers run inside the stock
 * rotation-reset bracket (0x23b7e10/0x23b7e58), so the geometry is in canvas
 * coordinates.
 *
 * Geometry: the picture area is the firmware's own OSD image rectangle
 * (osd_image_rect_x/y/w/h, the getters the stock grid draws its lines with) in
 * the OSD canvas (osd_canvas: +0 rotation, +2 w, +6 h). The rear screen's
 * canvas is 720x480 and the rectangle 0,0,720x480; the EVF's rectangle is
 * 640x427 at y 27 in the 640x480 OSD canvas (0x23eca8c evaluates the 6400x4800
 * geometry for dev 1-3; xpro-lab aspect_ratio research, "The crop overlay" and
 * "The EVF"). The ratio's crop of the L photo scales into that area; the
 * surround covers the rest of the canvas.
 *
 * The menu canvas is 640x480 while the rear screen's picture rectangle is the
 * full 720x480; the output scales the menu canvas over all 720 columns
 * (measured behind the Fn chooser), so a picture wider than the canvas is
 * scaled into it.
 */
#include "../../include/fm_stock_display_framing.h"
#include "fm_canvas_guides.h"
#include "fm_xpp_framing_live.h"
#include "fm_aspect_bounds.h"
#include "fm_hook.h"
#include "x70_bitmaps.h"
#include "x70_frame.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"

/* The added guides' line fill: stock icon 0, the 20x24 stamp the stock
 * guides stretch into lines, as on the X70 family (lib/xpp-icons/canvas submits stock IDs unchanged). */
#define GUIDE_FILL X70_STOCK_BITMAP(0)

#ifndef XPP_SETP_OSD_FRAME
#define XPP_SETP_OSD_FRAME 0xf1      /* X-T20 UI_SETP_OSD_FRAME */
#endif

enum {
    OBJECT_SIZE = 0x54,
    PHOTO_WIDTH = 6000, PHOTO_HEIGHT = 4000,   /* L 3:2 */
    LINE_WEIGHT = 3,   /* as on EXR II */
    SEEN_ENTRIES = 24,
    OBJECTS = 16,      /* 0-3 bands, 4-7 LINE, 8-15 the stock grid over a crop */
    GRID_FIRST = 8,
    /* UI_SETP_OSD_FRAME (the body's located ID from lib/menu/xpp-layout; X-T20 0xf1, X-T2 0x112):
     * the X70 values, which the X-T20 and X-T2 grid drawers test as well. */
    OSD_FRAME_SETTING = XPP_OSD_FRAME_SETTING, GRID_9 = 0, HD_FRAMING = 1, GRID_24 = 3,
    /* The image rectangle getters' output selector: the X-T2 getters take one and stock passes
     * 4 (the rectangle its guides draw in); the X-T20 getters take none and ignore r0. */
    IMAGE_RECT_OUTPUT = 4,
    GRID_OPACITY = 50, GRID_WEIGHT = 2,   /* the stock grid objects (0x2714a00) */
};

extern char osd_canvas[];               /* +0 rotation, +2 w, +6 h (u16) */
#ifdef XPP_FRAMING_XE3
extern unsigned int ov48b_display_width(void);
extern unsigned int ov48b_display_height(void);
#endif
extern char osd_rectangle_template[];   /* osd_custom_frame_line_objs[0], type 7 */
extern void osd_line_object_draw(void *object);
extern int osd_image_rect_x(unsigned int output);
extern int osd_image_rect_y(unsigned int output);
extern int osd_image_rect_w(unsigned int output);
extern int osd_image_rect_h(unsigned int output);
extern int osd_rotation_get(void);
extern void osd_rotation_set(int degrees);
extern unsigned int osd_element_shown(unsigned int element);   /* 0: DISP. CUSTOM has it off */
extern unsigned long long osd_setp_get64(unsigned int property);

volatile unsigned int xt20_framing_submitted;
/* Test aid: the last draws, oldest first; `_seen` counts all. */
volatile unsigned int xt20_framing_seen[SEEN_ENTRIES][8];
volatile unsigned int xt20_framing_seen_count;
/* Test aid: stock grid lines drawn over a crop, and the last such frame
 * (left, top, width, height). */
volatile unsigned int xt20_framing_grid_lines;
volatile int xt20_framing_grid_frame[4];

/* A unique static name: the audit attributes the stock reader pairs to this object. */
static unsigned char framing_draw_objects[OBJECTS][OBJECT_SIZE] __attribute__((aligned(4)));
static int objects_ready;
static int submitted_this_frame;

static void copy_template(void)
{
    unsigned int i, j;
    for (i = 0; i < OBJECTS; ++i)
        for (j = 0; j < OBJECT_SIZE; ++j) framing_draw_objects[i][j] = (unsigned char)osd_rectangle_template[j];
    objects_ready = 1;
}

static void put16(unsigned char *object, unsigned int offset, int value)
{
    object[offset] = (unsigned char)value;
    object[offset + 1] = (unsigned char)(value >> 8);
}

static void canvas_size(int *width, int *height)
{
    const unsigned char *canvas = (const unsigned char *)osd_canvas;
#ifdef XPP_FRAMING_XE3
    /* The X-E3's EVF picture rectangle is already in display pixels. */
    if (ov48b_display_width() == 1024) {
        *width = 1024;
        *height = (int)ov48b_display_height();
        return;
    }
#endif
    *width = canvas[2] | canvas[3] << 8;
    *height = canvas[6] | canvas[7] << 8;
}

static __attribute__((noinline)) struct FM_XppFramingRect picture_area(void)
{
    return (struct FM_XppFramingRect){ osd_image_rect_x(IMAGE_RECT_OUTPUT), osd_image_rect_y(IMAGE_RECT_OUTPUT),
                               osd_image_rect_w(IMAGE_RECT_OUTPUT), osd_image_rect_h(IMAGE_RECT_OUTPUT) };
}

/* The ratio's crop of the L photo fitted into the picture area without changing
 * the crop's own proportions; 0 when the ratio fills the picture area.
 *
 * The fit is in the area's physical pixels: `wide` canvases (the 720x480 rear
 * screen, the EVF) have square pixels, while the 640-column menu canvas is
 * scaled over the 720 output columns, so its columns are 9/8 as wide. The
 * picture area is the camera's own displayed aspect (osd_image_rect): the full
 * 3:2 frame for an added ratio carried by 3:2, but stock's native 16:9 or 1:1
 * window when the camera's aspect itself is that ratio. A native window is
 * already the crop, so scaling the crop's width and height by the photo's
 * separate factors gives it a second, wrong shape: 1:1 in stock's 480x480
 * window read 4000/6000 of 480 by 480 (320x480, 2:3), and 16:9 in the 720x405
 * window read 720x342. Fit both axes by one factor instead, and treat a frame
 * that covers the area as no crop so stock's own drawing stays. */
static int framing_crop(struct FM_XppFramingRect picture, const struct FM_XppFramingAspect ratio, int wide,
                        struct FM_XppFramingRect *frame)
{
    struct FM_crop_rect bounds = {0, 0, PHOTO_WIDTH, PHOTO_HEIGHT};
    /* The menu canvas's 640 columns are shown over 720 output columns, so its
     * columns are 9/8 as wide as its rows; a wide canvas has square pixels. */
    int columns = wide ? 1 : 9, rows = wide ? 1 : 8;
    if (!ratio.width || !ratio.height ||
        !FM_aspect_fit(&bounds, ratio.width, ratio.height, 16, 8)) return 0;
    if (bounds.width == PHOTO_WIDTH && bounds.height == PHOTO_HEIGHT) return 0;
    if ((long)bounds.width * picture.height * rows >= (long)bounds.height * picture.width * columns) {
        /* Width-limited: the crop's width fills the area, its height follows at that scale. */
        frame->width = picture.width;
        frame->height = (int)(((long)bounds.height * picture.width * columns +
                                (long)bounds.width * rows / 2) / ((long)bounds.width * rows));
    } else {
        frame->height = picture.height;
        frame->width = (int)(((long)bounds.width * picture.height * rows +
                               (long)bounds.height * columns / 2) / ((long)bounds.height * columns));
    }
    if (frame->width <= 0 || frame->height <= 0) return 0;
    frame->left = picture.left + (picture.width - frame->width) / 2;
    frame->top = picture.top + (picture.height - frame->height) / 2;
    /* Rounding may leave a pixel at one edge; the ratio still fills the area. */
    if (frame->width + 1 >= picture.width && frame->height + 1 >= picture.height) return 0;
    return 1;
}

static __attribute__((noinline)) void surround_rectangles(
    struct FM_XppFramingRect areas[4], const struct FM_XppFramingRect *frame,
    int width, int height, int line)
{
    const int left = frame->left, top = frame->top;
    const int frame_width = frame->width, frame_height = frame->height;
    const int right = left + frame_width, bottom = top + frame_height;
    if (line) {
        const int inner = frame_height - 2 * LINE_WEIGHT;
        areas[0] = (struct FM_XppFramingRect){left, top, frame_width, LINE_WEIGHT};
        areas[1] = (struct FM_XppFramingRect){left, bottom - LINE_WEIGHT, frame_width, LINE_WEIGHT};
        areas[2] = (struct FM_XppFramingRect){left, top + LINE_WEIGHT, LINE_WEIGHT, inner};
        areas[3] = (struct FM_XppFramingRect){right - LINE_WEIGHT, top + LINE_WEIGHT, LINE_WEIGHT, inner};
    } else {
        areas[0] = (struct FM_XppFramingRect){0, 0, left, height};
        areas[1] = (struct FM_XppFramingRect){right, 0, width - right, height};
        areas[2] = (struct FM_XppFramingRect){left, 0, frame_width, top};
        areas[3] = (struct FM_XppFramingRect){left, bottom, frame_width, height - bottom};
    }
}

#ifdef FM_XT20_STOCK_MENU
int FM_XppFraming_liveSurround(const struct FM_XppFramingAspect *picked, int width, int height,
                              struct FM_XppFramingRect areas[4])
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    const struct FM_XppFramingAspect aspect = picked ? *picked :
        (struct FM_XppFramingAspect){framing.aspect_width, framing.aspect_height};
    const int native = 2 * aspect.width == 3 * aspect.height || 9 * aspect.width == 16 * aspect.height ||
        aspect.width == aspect.height;
    struct FM_XppFramingRect frame;
    if (!framing.framed || native || !framing_crop(picture_area(), aspect, 1, &frame)) return 0;
    surround_rectangles(areas, &frame, width, height, framing.outside == FM_STOCK_DISPLAY_OUTSIDE_LINE);
    return framing.outside + 1;
}
#endif

static void submit(unsigned int index, struct FM_XppFramingRect area, int canvas_w, int canvas_h,
                   int x_offset, int y_offset, unsigned int opacity, unsigned int white)
{
    unsigned char *object = framing_draw_objects[index];
    if (area.left < 0) { area.width += area.left; area.left = 0; }
    if (area.top < 0) { area.height += area.top; area.top = 0; }
    if (area.left + area.width > canvas_w) area.width = canvas_w - area.left;
    if (area.top + area.height > canvas_h) area.height = canvas_h - area.top;
    if (area.width <= 0 || area.height <= 0) return;
    put16(object, 0x10, area.left);
    put16(object, 0x12, area.top);
    put16(object, 0x14, x_offset);
    put16(object, 0x16, y_offset);
    put16(object, 0x18, area.width);
    put16(object, 0x1a, area.height);
    object[0x3c] = (unsigned char)opacity;
    object[0x3d] = object[0x3e] = object[0x3f] = white ? 0xff : 0;
    osd_line_object_draw(object);
    ++xt20_framing_submitted;
    ++submitted_this_frame;
}

static void grid_line(unsigned int *index, struct FM_XppFramingRect line, int width, int height,
                      int x_offset, int y_offset)
{
    if (*index >= OBJECTS) return;
    submit((*index)++, line, width, height, x_offset, y_offset, GRID_OPACITY, 0);
    ++xt20_framing_grid_lines;
}

/* The stock guide selected in SCREEN
 * SET-UP laid over the crop, so thirds and HD guides divide the retained
 * image. The stock drawer would divide the whole picture (0x245ede4: the
 * same values, its lines at the image rectangle's thirds/sixths, HD at 5/64
 * and 59/64 of its height). Nonzero when it drew, which replaces the stock
 * grid for this call. Only stock's own gate shows it: the DISP. CUSTOM
 * element (osd_element_shown(0) == 1, as 0x245ee38). */
static int draw_stock_grid(struct FM_XppFramingRect frame, int wide, int width, int height,
                           int x_offset, int y_offset)
{
    unsigned long long setting;
    unsigned int index = GRID_FIRST;
    int columns, rows, i, physical_width, span;
    if (osd_element_shown(0) != 1) return 0;
    setting = osd_setp_get64(OSD_FRAME_SETTING);
    if (setting == GRID_9 || setting == GRID_24) {
        columns = setting == GRID_24 ? 6 : 3;
        rows = setting == GRID_24 ? 4 : 3;
        for (i = 1; i < columns; ++i)
            grid_line(&index, (struct FM_XppFramingRect){
                frame.left + (frame.width * i + columns / 2) / columns - 1, frame.top,
                GRID_WEIGHT, frame.height}, width, height, x_offset, y_offset);
        for (i = 1; i < rows; ++i)
            grid_line(&index, (struct FM_XppFramingRect){
                frame.left, frame.top + (frame.height * i + rows / 2) / rows - 1,
                frame.width, GRID_WEIGHT}, width, height, x_offset, y_offset);
    } else if (setting == HD_FRAMING) {
        /* The largest centred 16:9 frame inside the retained image; on a
         * crop wider than 16:9 its vertical boundaries. */
        physical_width = wide ? frame.width : frame.width * 9 / 8;
        if (physical_width * 9 <= frame.height * 16) {
            span = (physical_width * 9 + 8) / 16;
            grid_line(&index, (struct FM_XppFramingRect){frame.left, frame.top + (frame.height - span) / 2,
                frame.width, GRID_WEIGHT}, width, height, x_offset, y_offset);
            grid_line(&index, (struct FM_XppFramingRect){frame.left,
                frame.top + (frame.height + span) / 2 - GRID_WEIGHT, frame.width, GRID_WEIGHT},
                width, height, x_offset, y_offset);
        } else {
            span = (frame.height * 16 + 4) / 9;
            if (!wide) span = (span * 8 + 4) / 9;
            grid_line(&index, (struct FM_XppFramingRect){frame.left + (frame.width - span) / 2, frame.top,
                GRID_WEIGHT, frame.height}, width, height, x_offset, y_offset);
            grid_line(&index, (struct FM_XppFramingRect){
                frame.left + (frame.width + span) / 2 - GRID_WEIGHT, frame.top,
                GRID_WEIGHT, frame.height}, width, height, x_offset, y_offset);
        }
    } else {
        return 0;
    }
    xt20_framing_grid_frame[0] = frame.left;
    xt20_framing_grid_frame[1] = frame.top;
    xt20_framing_grid_frame[2] = frame.width;
    xt20_framing_grid_frame[3] = frame.height;
    return 1;
}

/* An added guide, shown by the display's own switch, the DISP. CUSTOM SETTING
 * framing-guideline element, or held by an open preview. 1 when it took the
 * place of stock's. */
static int draw_added_guide(const struct FM_StockDisplayFraming *framing, const struct x70_frame_rectangle *frame,
                            int wide, int x_offset, int y_offset)
{
    if (framing->guide == FM_STOCK_DISPLAY_GUIDE_NONE) return 1;
    if (framing->guide < FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO) return 0;
    if (framing->guide_held || osd_element_shown(0) != 0)
        FM_CanvasGuides_draw(framing->guide, frame, 0, wide, GUIDE_FILL,
                             (unsigned short)x_offset, (unsigned short)y_offset);
    return 1;
}

/* Draws what is outside the picture and then the added guide over the frame:
 * the ratio's crop, or the whole picture when the ratio fills it. Nonzero when
 * a guide drew or is off, which replaces the stock
 * grid. With `grid` (the guide drawers)
 * and a crop, the stock grid is drawn over the crop without an added guide,
 * also replacing the stock one. The canvas is `wide` when it is shown with
 * square pixels (the 720x480 rear and the 640x480 EVF canvas); the 640-column
 * menu canvas stretched over the 720 output is not. Portrait is not drawn
 * yet: the drawers run with the rotation reset. */
static int draw_framing(const struct FM_StockDisplayFraming *framing, int grid, int x_offset,
                        int y_offset)
{
    const struct FM_XppFramingAspect aspect = {framing->aspect_width, framing->aspect_height};
    const int surround = framing->outside;
    struct FM_XppFramingRect frame;
    struct x70_frame_rectangle guide_frame;
    int width, height, rotation, cropped, wide = 1, guided;
    struct FM_XppFramingRect picture = picture_area();
    canvas_size(&width, &height);
    if (width <= 0 || height <= 0) return 0;
    if (picture.width > width) {      /* the menu canvas: 640 columns scaled over the 720 output */
        wide = 0;
        picture.left = picture.left * width / picture.width;
        picture.width = width;
    }
    if (picture.height > height) {
        picture.top = picture.top * height / picture.height;
        picture.height = height;
    }
    cropped = framing_crop(picture, aspect, wide, &frame);
    if (!cropped) frame = picture;
    if (frame.width <= 0 || frame.height <= 0) return 0;
    if (!objects_ready) copy_template();
    rotation = osd_rotation_get();
    if (rotation) osd_rotation_set(0);        /* canvas coordinates, as the grid */
    if (cropped) {
        struct FM_XppFramingRect areas[4];
        const int line = surround == FM_STOCK_DISPLAY_OUTSIDE_LINE;
        const unsigned int opacity = surround == FM_STOCK_DISPLAY_OUTSIDE_DIM ? 50 : 100;
        surround_rectangles(areas, &frame, width, height, line);
        for (unsigned int i = 0; i < 4; ++i)
            submit(i + (line ? 4u : 0u), areas[i], width, height, x_offset, y_offset, opacity, line);
    }
    guide_frame = (struct x70_frame_rectangle){frame.left, frame.top, frame.width, frame.height};
    guided = draw_added_guide(framing, &guide_frame, wide, x_offset, y_offset);
    if (!guided && cropped && grid)
        guided = draw_stock_grid(frame, wide, width, height, x_offset, y_offset);
    if (rotation) osd_rotation_set(rotation);
    return guided;
}

/* Test aid: the last drawer calls with their state; `_seen` counts all.
 * Columns: canvas w, h, rotation, picture x, y, w, h, objects submitted. */
static void note_frame(struct FM_XppFramingRect picture)
{
    unsigned int slot = xt20_framing_seen_count % SEEN_ENTRIES;
    volatile unsigned int *entry = xt20_framing_seen[slot];
    int width, height;
    canvas_size(&width, &height);
    entry[0] = (unsigned int)width;
    entry[1] = (unsigned int)height;
    entry[2] = (unsigned int)osd_rotation_get();
    entry[3] = (unsigned int)picture.left;
    entry[4] = (unsigned int)picture.top;
    entry[5] = (unsigned int)picture.width;
    entry[6] = (unsigned int)picture.height;
    entry[7] = submitted_this_frame;
    ++xt20_framing_seen_count;
}

/* The shooting screens' guide drawers (grid 0x245ede4, custom lines
 * 0x245e504, 0x245f39c): each shooting screen's draw function calls them
 * before its own objects, so the rectangles lie under the shooting
 * information. They run inside the rotation-reset bracket the stock guide
 * uses, which is why the framing draws in canvas coordinates. */
int guide_grid_hook(unsigned int *args)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    int guided;
    if (!framing.framed && !framing.guided) return 0;
    submitted_this_frame = 0;
    guided = draw_framing(&framing, 1, args[0], args[1]);   /* the drawers' screen offset, r0/r1 */
    note_frame(picture_area());
    return guided;   /* a mod guide replaces the stock one */
}
int guide_lines_hook(unsigned int *args) { return guide_grid_hook(args); }
int guide_lines_second_hook(unsigned int *args) { return guide_grid_hook(args); }

FM_HOOK_ENTRY_ARGS(guide_grid, guide_grid_hook);
FM_HOOK_ENTRY_ARGS(guide_lines, guide_lines_hook);
FM_HOOK_ENTRY_ARGS(guide_lines_second, guide_lines_second_hook);
#ifdef XPP_FRAMING_XE3
/* The X-E3's second set of stock grid drawers uses the same offsets and
 * canvas template as the first set. Both callers share the custom-line drawer. */
int guide_grid_third_hook(unsigned int *args) { return guide_grid_hook(args); }
int guide_grid_fourth_hook(unsigned int *args) { return guide_grid_hook(args); }
FM_HOOK_ENTRY_ARGS(guide_grid_third, guide_grid_third_hook);
FM_HOOK_ENTRY_ARGS(guide_grid_fourth, guide_grid_fourth_hook);
#endif

#ifndef XPP_FRAMING_XE3
/* The screens that call no guide drawer: the info-off view (DISP from REC) and
 * the info views. Their draw functions are the per-family records at 0x26964bc
 * (word +8), called once per screen draw from the UI thread before the
 * screen's own objects; each is referenced only from that table (no code
 * branch), so it runs exactly when one of its screens is drawn, in stills REC.
 * They submit the same rectangles at the start of the draw, so the framing is
 * under the screen's objects. Their content draws call no guide, so nothing is
 * submitted twice (measured; see tests/test_framing_views.py). */
static int draw(const struct FM_StockDisplayFraming *framing)
{
    submitted_this_frame = 0;
    draw_framing(framing, 0, 0, 0);   /* no stock grid on these screens */
    note_frame(picture_area());
    return 0;
}
static int draw_view(void)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    return framing.framed || framing.guided ? draw(&framing) : 0;
}

#ifndef XPP_FRAMING_NO_OSDOFF_VIEW
int osdoff_view_hook(unsigned int *args) { return draw_view(); }
#endif
int osdoff_view_evf_h_hook(unsigned int *args) { return draw_view(); }
int osdoff_view_evf_v_hook(unsigned int *args) { return draw_view(); }
int info_view_hook(unsigned int *args) { return draw_view(); }

#ifndef XPP_FRAMING_NO_OSDOFF_VIEW
FM_HOOK_ENTRY_ARGS(osdoff_view, osdoff_view_hook);
#endif
FM_HOOK_ENTRY_ARGS(osdoff_view_evf_h, osdoff_view_evf_h_hook);
FM_HOOK_ENTRY_ARGS(osdoff_view_evf_v, osdoff_view_evf_v_hook);
FM_HOOK_ENTRY_ARGS(info_view, info_view_hook);

/* The Fn chooser strip is the menu screen (0x104), whose view draw (record
 * 0x26964bc, word +8) runs for every menu. It submits the framing only while a
 * mod chooser is the open table, so the bands preview the highlighted ratio (the engine applies a
 * chooser's value on every cursor move) and the surround view behind the strip;
 * every other menu draws as stock. */
int menu_view_hook(unsigned int *args)
{
    struct FM_StockDisplayFraming framing;
    (void)args;
    if (!xpp_menu_chooser_entry() && !xpp_menu_chooser_item()) return 0;
    framing = FM_StockDisplay_framing(true);
    return framing.framed ? draw(&framing) : 0;
}

FM_HOOK_ENTRY_ARGS(menu_view, menu_view_hook);
#endif
