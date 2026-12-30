/* EXR II: the framing over live view, with stock's canvas packets. The body's framing-callers part
 * puts these drawings where stock draws its grid. */
#include "../../include/fm_stock_display_framing.h"
#include "../../include/fm_stock_display_packet.h"
#include "fm_exr2_framing.h"
#include "fm_canvas_guides.h"
#include "shape_stock_ids.generated.h"
#include "api.h"
#include "fm_camera_state.h"
#include "x70_menu.h"
#include "ui/panels/panel_descriptor_state_views.h"
#include "drivers/display/output_configuration_state.h"
#include "ui/render/ov48b_state.h"
#include <stddef.h>
#include <stdint.h>

/* The stock solid-color canvas primitive, submitted at the grid's position
 * in each REC scene: bars cover the video, while AF/status sprites drawn
 * afterwards remain legible. */
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
struct mask_packet {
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
#else
/* X30 1.03 packet: no type word, kind +4, every later field 4 bytes lower. */
struct mask_packet {
    unsigned int id, kind, value;
    short x, y;
    unsigned short first, second, width, height, wrap, reserved_1a;
    unsigned int reserved_1c[2];
    short clip_x, clip_y;
    unsigned short clip_width, clip_height, cell_height, cell_width;
    unsigned int advance;
    unsigned short scale_x, scale_y;
    unsigned char attribute, reserved_39[3];
    unsigned int primary, secondary, tertiary;
    unsigned short unknown_48;
    unsigned int unknown_4c;
    unsigned short unknown_50, unknown_52;
    unsigned int reserved_54;
    unsigned int enabled;
    unsigned char tail[FM_STOCK_DISPLAY_PACKET_BYTES - 0x5c];
};
typedef char mask_packet_attribute_offset[
    offsetof(struct mask_packet, attribute) == 0x38 ? 1 : -1];
typedef char mask_packet_primary_offset[
    offsetof(struct mask_packet, primary) == 0x3c ? 1 : -1];
#endif
typedef char mask_packet_size[sizeof(struct mask_packet) == FM_STOCK_DISPLAY_PACKET_BYTES ? 1 : -1];
static void rectangle(unsigned int fill, int portrait, int x, int y, int width, int height,
                      unsigned short first, unsigned short second, unsigned int color)
{
    int reuse;
    struct mask_packet packet = {
        .first = first, .second = second, .attribute = 0x12,
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
        .style = 5, .resource = fill, .opacity = color
#else
        .kind = 5, .id = fill, .primary = color
#endif
    };
    if (width <= 0 || height <= 0) return;
    packet.x = portrait ? y : x; packet.y = portrait ? x : y;
    packet.width = portrait ? height : width;
    packet.height = portrait ? width : height;
    /* The stock fill is a small bitmap (X70 ff000000 is 20x24). Its integer percentage scaling can shorten
     * either dimension by one pixel. Overfill and clip at every opacity so
     * no row or column of the unmasked image leaks through. */
    packet.clip_x = packet.x + (short)first;
    packet.clip_y = packet.y + (short)second;
    packet.clip_width = packet.width;
    packet.clip_height = packet.height;
    ++packet.width;
    ++packet.height;
    /* A mask's origin can stay fixed while its size changes (side bar to
     * top bar). Stock's cached VGL handle can retain the old clip/geometry. */
    reuse = ov48b_palette.reuse_disabled;
    ov48b_palette.reuse_disabled = 1;
    overlay_draw_canvas_packet(&packet);
    ov48b_palette.reuse_disabled = reuse;
}
/* The viewfinder is primary source 1 without the HDMI bridge: a 1024x768
 * panel with square pixels that shows the 640x480 logical canvas scaled by
 * 1.6 on both axes. Stock centers the live view there at the size its scale
 * state names (1024x682 for the 3:2 field on X-E2S 1.11, from row 43), and
 * the live view's stretch leaves it alone. Returns the live view
 * field in logical canvas units, or 0 when the output is not the viewfinder. */
#define EVF_WIDTH 1024u
#define EVF_HEIGHT 768u
static int evf_field(struct x70_frame_rectangle *field)
{
    unsigned int width = display_configuration_selection.scale.target_width;
    unsigned int height = display_configuration_selection.scale.target_height;
    if (display_configuration_selection.bridge_mode != 0 ||
        display_configuration_selection.primary_source != 1 ||
        width <= 720 || width > EVF_WIDTH || !height || height > EVF_HEIGHT)
        return 0;
    field->left = ((EVF_WIDTH - width) / 2 * 640 + EVF_WIDTH / 2) / EVF_WIDTH;
    field->top = ((EVF_HEIGHT - height) / 2 * 480 + EVF_HEIGHT / 2) / EVF_HEIGHT;
    field->width = (width * 640 + EVF_WIDTH / 2) / EVF_WIDTH;
    field->height = (height * 480 + EVF_HEIGHT / 2) / EVF_HEIGHT;
    return 1;
}

/* Whether one logical unit is as wide as it is tall on the selected output:
 * the 720-column canvas and the viewfinder. The rear LCD stretches the
 * 640-column canvas by 9/8. */
static int square_pixels(int wide)
{
    struct x70_frame_rectangle field;
    return wide || evf_field(&field);
}

static int picture_frame(const struct FM_StockDisplayFraming *framing, int wide, struct x70_frame_rectangle *frame)
{
    const unsigned int width = framing->photo_width, height = framing->photo_height;
    struct x70_frame_rectangle field;
    struct FM_StockDisplayArea picture;
    if (!width || !height) return 0;
    if (!wide && evf_field(&field)) {
        /* Fit the photo inside the live view field, pixel for pixel. */
        /* Photo sides and logical extents are below 2^13 and 2^10. */
        if (width * field.height >= height * field.width) {
            frame->width = field.width;
            frame->height = (height * field.width + width / 2) / width;
        } else {
            frame->height = field.height;
            frame->width = (width * field.height + height / 2) / height;
        }
        frame->left = field.left + (field.width - frame->width) / 2;
        frame->top = field.top + (field.height - frame->height) / 2;
        return 1;
    }
    if (!FM_StockDisplayFraming_fit(framing, wide != 0, &picture)) return 0;
    *frame = (struct x70_frame_rectangle){picture.left, picture.top, picture.width, picture.height};
    return 1;
}

static void draw_mask(const struct FM_Exr2FramingGrid *grid, const struct x70_frame_rectangle *frame,
                      int portrait, int wide, unsigned short first, unsigned short second, unsigned int opacity)
{
    const int width = wide ? 720 : 640;
    rectangle(grid->fill, portrait, 0, 0, frame->left, 480, first, second, opacity);
    rectangle(grid->fill, portrait, frame->left + frame->width, 0,
              width - frame->left - frame->width, 480, first, second, opacity);
    rectangle(grid->fill, portrait, frame->left, 0, frame->width, frame->top, first, second, opacity);
    rectangle(grid->fill, portrait, frame->left, frame->top + frame->height, frame->width,
              480 - frame->top - frame->height, first, second, opacity);
}

/* The FRAMING GUIDELINE keys: 0 GRID 9, 1 HD FRAMING, 3 GRID 24. */
static unsigned long long stock_guide(int guide)
{
    return guide == FM_STOCK_DISPLAY_GUIDE_GRID_9 ? 0 : guide == FM_STOCK_DISPLAY_GUIDE_GRID_24 ? 3 :
        guide == FM_STOCK_DISPLAY_GUIDE_HD_FRAMING ? 1 :
        overlay_setting_value_with_overrides(SHAPE_NATIVE_GUIDELINE_SETTING);
}

/* A guide the display's own switch or a picker's preview shows, laid over the selected aspect
 * rectangle, so thirds and HD guides divide the post-crop area. */
static void draw_guide(const struct FM_StockDisplayFraming *framing, const struct FM_Exr2FramingGrid *grid,
                       const struct x70_frame_rectangle *rectangle_, int portrait, int wide,
                       unsigned short first, unsigned short second)
{
    const struct x70_frame_rectangle frame = *rectangle_;
    const unsigned int fill = grid->fill;
    unsigned long long setting;
    int columns, rows, i, physical_width, span;
    if (framing->guide == FM_STOCK_DISPLAY_GUIDE_NONE || (!framing->guide_held && !grid->shown)) return;
    if (framing->guide >= FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO) {
        FM_CanvasGuides_draw(framing->guide, &frame, portrait, wide, fill, first, second);
        return;
    }
    setting = stock_guide(framing->guide);
    if (setting == 0 || setting == 3) {
        columns = setting == 3 ? 6 : 3;
        rows = setting == 3 ? 4 : 3;
        for (i = 1; i < columns; ++i)
            rectangle(fill, portrait, frame.left + (frame.width * i + columns / 2) / columns - 1,
                      frame.top, 2, frame.height, first, second, 50);
        for (i = 1; i < rows; ++i)
            rectangle(fill, portrait, frame.left,
                      frame.top + (frame.height * i + rows / 2) / rows - 1,
                      frame.width, 2, first, second, 50);
    } else if (setting == 1) {
        /* Largest centered 16:9 frame inside the retained image. On a
         * panoramic crop its vertical boundaries replace stock's horizontal pair. */
        physical_width = square_pixels(wide) ? frame.width : frame.width * 9 / 8;
        if (physical_width * 9 <= frame.height * 16) {
            span = (physical_width * 9 + 8) / 16;
            rectangle(fill, portrait, frame.left, frame.top + (frame.height - span) / 2,
                      frame.width, 2, first, second, 50);
            rectangle(fill, portrait, frame.left, frame.top + (frame.height + span) / 2 - 2,
                      frame.width, 2, first, second, 50);
        } else {
            span = (frame.height * 16 + 4) / 9;
            if (!square_pixels(wide)) span = (span * 8 + 4) / 9;
            rectangle(fill, portrait, frame.left + (frame.width - span) / 2, frame.top,
                      2, frame.height, first, second, 50);
            rectangle(fill, portrait, frame.left + (frame.width + span) / 2 - 2, frame.top,
                      2, frame.height, first, second, 50);
        }
    }
}
/* LINE: a white stroke on the retained image's own edge pixels, so all four
 * sides show even where the crop meets the LCD edge. */
#define LINE_WEIGHT 3
static void draw_line(const struct FM_Exr2FramingGrid *grid, const struct x70_frame_rectangle *picture,
                      int portrait, unsigned short first, unsigned short second)
{
    const struct x70_frame_rectangle frame = *picture;
    int i, weight = LINE_WEIGHT;
    if (frame.width <= 2 * weight || frame.height <= 2 * weight) return;
    /* Draw after the mask at full opacity, independent of mask opacity. */
    struct x70_frame_rectangle edges[4] = {
        {frame.left, frame.top, frame.width, weight},
        {frame.left, frame.top + frame.height - weight, frame.width, weight},
        {frame.left, frame.top + weight, weight, frame.height - 2 * weight},
        {frame.left + frame.width - weight, frame.top + weight, weight, frame.height - 2 * weight}
    };
    for (i = 0; i < 4; ++i)
        rectangle(grid->fill, portrait, edges[i].left, edges[i].top, edges[i].width, edges[i].height,
                  first, second, ((255u << 24) | (255u << 16) | (255u << 8) | 100u));
}

static void draw_outside(const struct FM_StockDisplayFraming *framing, const struct FM_Exr2FramingGrid *grid,
                         const struct x70_frame_rectangle *frame, int portrait, int wide,
                         unsigned short first, unsigned short second)
{
    if (framing->outside == FM_STOCK_DISPLAY_OUTSIDE_LINE) draw_line(grid, frame, portrait, first, second);
    else draw_mask(grid, frame, portrait, wide, first, second,
                   framing->outside == FM_STOCK_DISPLAY_OUTSIDE_BLACK ? 100 : 50);
}

static int chosen(const struct FM_StockDisplayFraming *framing) { return framing->framed || framing->guided; }

static int recording(void) { return FM_CameraState_mode() == FM_CAMERA_STATE_REC; }

int FM_Exr2Framing_grid(const struct FM_Exr2FramingGrid *grid, int portrait, int wide,
                        unsigned short first, unsigned short second)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct x70_frame_rectangle frame;
    /* Normal menus and mounted editors suppress the framing. */
    if (!chosen(&framing) || !recording() || menu_cursor.active_1368 || x70_menu_overlay_active() ||
        !picture_frame(&framing, wide, &frame)) return 0;
    draw_guide(&framing, grid, &frame, portrait, wide, first, second);
    draw_outside(&framing, grid, &frame, portrait, wide, first, second);
    return 1;
}

/* Native dimensions and rotation are established before this draw; SHOT and chrome are
 * submitted afterwards. */
void FM_Exr2Framing_clean(const struct FM_Exr2FramingGrid *grid, int portrait, int wide)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct x70_frame_rectangle frame;
    if (chosen(&framing) && recording() && !menu_cursor.active_1368 && !x70_menu_overlay_active() &&
        picture_frame(&framing, wide, &frame))
        draw_outside(&framing, grid, &frame, portrait, wide, 0, 0);
}

/* These native selector renderers omit REC's grid slot. Submit framing
 * before their own packets so the title, caption, strip and Q glass remain
 * above it. Both selectors use the 640x480 logical LCD canvas. */
void FM_Exr2Framing_picker(const struct FM_Exr2FramingGrid *grid)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(true);
    struct x70_frame_rectangle frame;
    if (!framing.previewing || !recording() || x70_menu_overlay_active() || !picture_frame(&framing, 0, &frame))
        return;
    draw_guide(&framing, grid, &frame, 0, 0, 0, 0);
    draw_outside(&framing, grid, &frame, 0, 0, 0, 0);
}

bool FM_Exr2Framing_crops(const struct FM_StockDisplayFraming *framing)
{
    const unsigned int width = framing->aspect_width, height = framing->aspect_height;
    return chosen(framing) && 2 * width != 3 * height && 9 * width != 16 * height && width != height;
}

/* POSTVIEW uses the capture display plane, before the JPEG encoder's crop.
 * Cover its discarded area before stock draws review information. Review
 * always shows the saved frame, independent of the REC surround preference.
 * Native aspects already have stock capture/display geometry. */
void FM_Exr2Framing_review(const struct FM_Exr2FramingGrid *grid, int wide)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct x70_frame_rectangle frame;
    if (FM_Exr2Framing_crops(&framing) && picture_frame(&framing, wide, &frame))
        draw_mask(grid, &frame, 0, wide, 0, 0, 100);
}
