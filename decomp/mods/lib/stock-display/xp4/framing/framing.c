/* X-Processor 4 (X-T3 5.11, X-Pro3 2.00): what is outside the selected
 * ratio's picture in the REC live view on the rear screen and in the electronic viewfinder.
 *
 * The picture is the ratio's centered crop of the L 3:2 photo (6240x4160, 16x8-aligned, as the X70
 * crops), scaled to the 3:2 live view: the whole rear screen frame (X-T3 720x480, X-Pro3 900x600),
 * and rows 54..905 of the viewfinder frame (1280x960), between its black information bars. It shows
 * only in REC with no menu open, outside the optical viewfinder and with the native aspect at 3:2
 * (input_aspect, MODE_ASPECT_3_2), and not for 3:2 itself.
 * BLACK and SEMI-TRANSPARENT bands are cleared in the vglib surface, not painted into the display
 * pixmap: vglib clears the whole surface, draws its objects and copies the surface into the pixmap
 * (vg_render_frame), so clearing the band rectangles to opaque black or 50 % black between stock's
 * clear and its objects puts the shooting information in front of the bands without a per-pixel
 * pass on the CPU. LINE is a lib/menu/screen-overlays painter that draws a
 * three-pixel white edge on the picture's own edge pixels. FM_Xp4Framing_picture gives the picture's
 * bounds to the guides (guides.c). */
#include "fm_aspect_bounds.h"
#include "fm_event.h"
#include "x70_osd_frame.h"
#include "x70_screen_overlay.h"
#include "framing_picture.h"
#include "fm_hook.h"

/* Target symbols: the native UI mode (3 REC), the menu-open byte and the INPUT eAspect byte. */
extern volatile unsigned char ui_mode, menu_open, input_aspect;

enum {
    UI_REC = 3,
    NATIVE_ASPECT_3_2 = 1,
    PHOTO_WIDTH = 6240, PHOTO_HEIGHT = 4160,
    LINE_WIDTH = 3,
    LINE_WHITE = 0xffffffffu,
    /* The surfaces (x70_osd_frame.h, the target header): X-T3 rear screen 720x480, X-Pro3 900x600;
     * the viewfinder frame's live view: 1280x852 from row 54. */
    LCD_WIDTH = XPP_OVERLAY_LCD_WIDTH, LCD_HEIGHT = XPP_OVERLAY_LCD_HEIGHT, EVF_WIDTH = XPP_OVERLAY_EVF_WIDTH,
    EVF_FRAME_HEIGHT = XPP_OVERLAY_EVF_HEIGHT, EVF_LIVE_TOP = XPP_OVERLAY_EVF_LIVE_TOP,
    EVF_LIVE_HEIGHT = XPP_OVERLAY_EVF_LIVE_HEIGHT,
    /* vglib's clear color parameter and the IEEE single 1.0 and 0.5 the band colors use. */
    VG_CLEAR_COLOR = 0x1121,
    FLOAT_ONE = 0x3f800000u, FLOAT_HALF = 0x3f000000u,
};

/* vglib (stock): vg_set_parameter_fv is vgSetfv, vg_clear_rect is vgClear (x, y, width, height from
 * the bottom left), vg_clear_color_stock is the clear color vg_render_frame installs. */
extern void vg_set_parameter_fv(unsigned int parameter, int count, const unsigned int *values);
extern const unsigned int vg_clear_color_stock[];
void framing_clear_hook_stock(void);

struct framing_rect { int x, y, width, height; };

/* True in an optical viewfinder mode (the target's UI display device byte: 0 LCD, 1 EVF, 2 OVF,
 * 3 OVF_SW), where the electronic overlay lies over the optical scene and the live view's crop
 * geometry does not match it. A body without the byte (XPP_UI_DEVICE_ADDR) has no OVF. */
static int in_optical_finder(void)
{
#ifdef XPP_UI_DEVICE_ADDR
    return *(volatile unsigned char *)XPP_UI_DEVICE_ADDR - 2u < 2u;
#else
    return 0;
#endif
}

/* The picture in a frame of this size: the viewfinder frame's live view is the rows between its bars. */
static int picture_in(const struct FM_StockDisplayFraming *framing, unsigned int width, unsigned int height,
                      struct FM_crop_rect *picture)
{
    struct FM_crop_rect crop = {0, 0, PHOTO_WIDTH, PHOTO_HEIGHT};
    unsigned int top = 0, x, y;
    if (ui_mode != UI_REC || menu_open || input_aspect != NATIVE_ASPECT_3_2 || in_optical_finder()) return 0;
    if (!framing->aspect_width || !framing->aspect_height ||
        !FM_aspect_fit(&crop, framing->aspect_width, framing->aspect_height, 16, 8)) return 0;
    if (height == EVF_FRAME_HEIGHT) {
        top = EVF_LIVE_TOP;
        height = EVF_LIVE_HEIGHT;
    }
    x = crop.left * width / PHOTO_WIDTH;
    y = crop.top * height / PHOTO_HEIGHT;
    picture->left = x;
    picture->top = top + y;
    picture->width = width - 2 * x;
    picture->height = height - 2 * y;
    return 1;
}

int FM_Xp4Framing_picture(const struct FM_StockDisplayFraming *framing, struct FM_crop_rect *picture)
{
    return picture_in(framing, x70_osd_frame_width(), x70_osd_frame_height(), picture);
}

int FM_Xp4Framing_pictureShown(const struct FM_StockDisplayFraming *framing)
{
    struct FM_crop_rect picture;
    return picture_in(framing, LCD_WIDTH, LCD_HEIGHT, &picture);
}

/* The picture to frame in a frame of this size: none for 3:2 itself. */
static int surround_picture(const struct FM_StockDisplayFraming *framing, unsigned int width, unsigned int height,
                            struct FM_crop_rect *picture)
{
    return framing->framed && framing->aspect_width * 2u != framing->aspect_height * 3u &&
        picture_in(framing, width, height, picture);
}

/* LINE: the painter on every present. */
static void framing_draw(void)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct FM_crop_rect picture;
    int x, y, w, h;
    if (framing.outside != FM_STOCK_DISPLAY_OUTSIDE_LINE ||
        !surround_picture(&framing, x70_osd_frame_width(), x70_osd_frame_height(), &picture)) return;
    x = (int)picture.left;
    y = (int)picture.top;
    w = (int)picture.width;
    h = (int)picture.height;
    x70_osd_fill_rect_under(x, y, w, LINE_WIDTH, LINE_WHITE);
    x70_osd_fill_rect_under(x, y + h - LINE_WIDTH, w, LINE_WIDTH, LINE_WHITE);
    x70_osd_fill_rect_under(x, y + LINE_WIDTH, LINE_WIDTH, h - 2 * LINE_WIDTH, LINE_WHITE);
    x70_osd_fill_rect_under(x + w - LINE_WIDTH, y + LINE_WIDTH, LINE_WIDTH, h - 2 * LINE_WIDTH, LINE_WHITE);
}

/* vg_render_frame(display flag, width, height, ...) draws one surface per call: remember the size of
 * the rear screen's or the viewfinder's, and take stock's full clear that follows to clear the bands. */
static unsigned int armed_width, armed_height;

int framing_render_frame_hook(unsigned int *args)
{
    unsigned int width = args[1], height = args[2];
    int rear = width == LCD_WIDTH && height == LCD_HEIGHT;
    int finder = width == EVF_WIDTH && height == EVF_FRAME_HEIGHT;
    armed_width = rear || finder ? width : 0;
    armed_height = height;
    return 0;
}
FM_HOOK_ENTRY_ARGS(vg_render_frame, framing_render_frame_hook);

/* vg_clear_rect(0, 0, width, height) is stock's full clear of the surface, the call before it draws
 * its objects: run it, then clear the four bands (top-left frame rows, bottom-left vglib rows) to the
 * band color and put back stock's clear color. */
int framing_clear_hook(unsigned int *args)
{
    struct FM_StockDisplayFraming framing;
    struct FM_crop_rect picture;
    unsigned int width = armed_width, height = armed_height, color[4] = {0, 0, 0, 0}, top = 0, live = height;
    void (*clear)(int, int, int, int) = FM_ENTRY_ARGS_STOCK(framing_clear_hook, void (int, int, int, int));
    struct framing_rect bands[4];
    int i;
    if (!width || args[0] || args[1] || args[2] != width || args[3] != height) return 0;
    armed_width = 0;
    clear(0, 0, (int)width, (int)height);
    framing = FM_StockDisplay_framing(false);
    if (framing.outside == FM_STOCK_DISPLAY_OUTSIDE_LINE ||
        !surround_picture(&framing, width, height, &picture)) return 1;
    if (height == EVF_FRAME_HEIGHT) {
        top = EVF_LIVE_TOP;
        live = EVF_LIVE_HEIGHT;
    }
    bands[0] = (struct framing_rect){0, (int)top, (int)width, (int)(picture.top - top)};
    bands[1] = (struct framing_rect){0, (int)(picture.top + picture.height), (int)width,
                                     (int)(top + live - picture.top - picture.height)};
    bands[2] = (struct framing_rect){0, (int)picture.top, (int)picture.left, (int)picture.height};
    bands[3] = (struct framing_rect){(int)(picture.left + picture.width), (int)picture.top,
                                     (int)(width - picture.left - picture.width), (int)picture.height};
    color[3] = framing.outside == FM_STOCK_DISPLAY_OUTSIDE_DIM ? FLOAT_HALF : FLOAT_ONE;
    vg_set_parameter_fv(VG_CLEAR_COLOR, 4, color);
    for (i = 0; i < 4; i++)
        if (bands[i].width > 0 && bands[i].height > 0)
            clear(bands[i].x, (int)height - bands[i].y - bands[i].height, bands[i].width, bands[i].height);
    vg_set_parameter_fv(VG_CLEAR_COLOR, 4, vg_clear_color_stock);
    return 1;
}
FM_HOOK_ENTRY_ARGS(vg_clear_rect, framing_clear_hook);

/* Rear-screen keep (X-Pro3 2.00, camera 2026-12-12): about 1 s after the rear screen comes up in REC, stock
 * calls disp_layer_bit4_set(handle, 0) outside a present (0x1f909b4 / 0x1f994e4); bit 4 of the rear output state
 * +0xf5 goes 1 -> 0, and the surround and the MF box stop showing while stock's information stays, with no render or
 * present; a half-press presents again, and the present sets the bit back from its fifth argument. While the rear
 * screen shows REC with no menu, a call that turns the rear screen's bit off is followed by one that turns it on,
 * the state right after a present. Other outputs and other states are left to stock. */
#if defined(XPP_UI_DEVICE_ADDR) && defined(XP4_REAR_LAYER_KEEP)
/* The display driver's rear output state (target symbol); +0xf5 bit 4 is the overlay layer. A body whose
 * target header does not define XP4_REAR_LAYER_KEEP keeps stock behaviour. */
extern volatile unsigned char disp_rear_output_state[];
/* Diagnostics: rear-screen bit-4 clears seen and put back. */
volatile unsigned int framing_rear_layer_clears, framing_rear_layer_keeps;
void framing_layer_bit_hook_stock(void);
int framing_layer_bit_hook(unsigned int *args)
{
    int (*stock)(unsigned int, unsigned int) = FM_ENTRY_ARGS_STOCK(framing_layer_bit_hook, int (unsigned int, unsigned int));
    volatile const unsigned char *bits = disp_rear_output_state + 0xf5;
    unsigned int before = *bits & 0x10u;
    int r = stock(args[0], args[1]);
    if (before && !(*bits & 0x10u)) {
        ++framing_rear_layer_clears;
        if (*(volatile const unsigned char *)XPP_UI_DEVICE_ADDR == 0u && ui_mode == UI_REC && !menu_open) {
            stock(args[0], 1u);
            ++framing_rear_layer_keeps;
        }
    }
    args[0] = (unsigned int)r;
    return 1;
}
FM_HOOK_ENTRY_ARGS(disp_layer_bit4_set, framing_layer_bit_hook);
#endif

/* LINE spans the frame, outside the corner the X-T4's live view gives painters by default
 * (x70_screen_overlay_register_full_frame). Called from an interrupt callback: it only reads. */
static int framing_full_frame(void)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    struct FM_crop_rect picture;
    return framing.outside == FM_STOCK_DISPLAY_OUTSIDE_LINE &&
        surround_picture(&framing, LCD_WIDTH, LCD_HEIGHT, &picture);
}

/* LINE first, then the guides. */
static void framing_init(void)
{
    x70_screen_overlay_register(framing_draw);
    x70_screen_overlay_register(FM_Xp4Framing_guides);
    (void)x70_screen_overlay_register_full_frame(framing_full_frame);
    (void)x70_screen_overlay_register_full_frame(FM_Xp4Framing_guidesFullFrame);
}
FM_ON(FM_BootScreenOn, framing_init);
