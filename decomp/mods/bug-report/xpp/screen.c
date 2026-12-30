/* Best-effort rear LCD snapshot of the displayed video and native OSD planes.
 * The UI task only latches their register descriptors. The worker composes
 * into the TAR's RGB565 entry before asking the UI to draw the panel. */
#include <stdint.h>
#include "../screen_bmp.h"
#include "port.h"

extern const volatile unsigned int report_lcd_output_registers[];

enum {
    LCD_CONTROL = 0x000 / 4,
    LCD_FORMAT = 0x010 / 4,
    LCD_SIZE = 0x014 / 4,
    LCD_VIDEO_SIZE = 0x02c / 4,
    LCD_VIDEO_ADDRESS = 0x030 / 4,
    LCD_OSD_FORMAT = 0x200 / 4,
    LCD_OSD_WINDOW_FLAGS = 0x20c / 4,
    LCD_OSD_ORIGIN = 0x210 / 4,
    LCD_OSD_SIZE = 0x220 / 4,
    LCD_OSD_ADDRESS = 0x230 / 4,
    LCD_OSD_ROW_SKIP = 0x320 / 4,
    LCD_ROW_SKIP_MASK = 0x3fff,
    LCD_WINDOW_ENABLE_MASK = 0x1111,
    LCD_OSD_FORMAT_MASK = 7,
    LCD_STRAIGHT_ABGR = 1,
    LCD_Y0Y1CBCR = 0x333,
    LCD_LAYERS = 4,
};

struct FM_ReportPlane {
    unsigned int address, width, height, pitch;
};

static struct FM_ReportPlane FM_video, FM_osd[LCD_LAYERS];
static int FM_screen_status;

static int FM_ReportPlane(unsigned int address, unsigned int geometry, unsigned int row_skip,
                          unsigned int depth, struct FM_ReportPlane *plane)
{
    unsigned int width = (geometry >> 16) + 1;
    unsigned int height = (geometry & 0xffffu) + 1;
    unsigned int pitch = width + row_skip;
    /* The X-T20 display controller uses physical RAM addresses. Limit the
     * copied view to the LCD/EVF backing width and the body's DRAM envelope. */
    if (pitch > 1024 || height > 768 || (address & 3) ||
        address < XPP_REPORT_PLANE_RAM_START || address >= XPP_REPORT_PLANE_RAM_END ||
        ((height - 1) * pitch + width) * depth > XPP_REPORT_PLANE_RAM_END - address)
        return 0;
    *plane = (struct FM_ReportPlane){address, width, height, pitch};
    return 1;
}

void report_screen_latch(void)
{
    const volatile unsigned int *lcd = report_lcd_output_registers;
    unsigned int control = lcd[LCD_CONTROL];
    unsigned int enabled = (control & 4) ? lcd[LCD_OSD_WINDOW_FLAGS] & LCD_WINDOW_ENABLE_MASK : 0;
    unsigned int i;

    FM_screen_status = FM_REPORT_SCREEN_UNAVAILABLE;
    memset(&FM_video, 0, sizeof FM_video);
    memset(FM_osd, 0, sizeof FM_osd);
    if (lcd[LCD_SIZE] != ((SCREEN_WIDTH - 1u) << 16 | (SCREEN_HEIGHT - 1u)) ||
        (enabled && (lcd[LCD_OSD_FORMAT] & LCD_OSD_FORMAT_MASK) != LCD_STRAIGHT_ABGR))
        return;
    if ((control & 1) && lcd[LCD_VIDEO_ADDRESS]) {
        if (lcd[LCD_FORMAT] != LCD_Y0Y1CBCR ||
            !FM_ReportPlane(lcd[LCD_VIDEO_ADDRESS], lcd[LCD_VIDEO_SIZE], 0, 2, &FM_video) ||
            (FM_video.width & 1))
            return;
    }
    for (i = 0; i < LCD_LAYERS; ++i) {
        if (!(enabled & (1u << (4 * i)))) continue;
        if (lcd[LCD_OSD_ORIGIN + i] ||
            !FM_ReportPlane(lcd[LCD_OSD_ADDRESS + i], lcd[LCD_OSD_SIZE + i],
                            lcd[LCD_OSD_ROW_SKIP + i] & LCD_ROW_SKIP_MASK, 4, &FM_osd[i]))
            return;
    }
    if (enabled || FM_video.address) FM_screen_status = 0;
}

static unsigned int FM_Channel(int value)
{
    value = (value + 128) >> 8;
    if (value < 0) return 0;
    return value > 255 ? 255 : (unsigned int)value;
}

static unsigned int FM_Blend(unsigned int front, unsigned int behind, unsigned int alpha)
{
    unsigned int value = (front * alpha + 127) / 255 +
                         (behind * (255 - alpha) + 127) / 255;
    return value > 255 ? 255 : value;
}

struct report_blob *FM_ReportScreenAdd(void)
{
    struct report_blob *screen = &report_files[report_file_count];
    report_add("screen.bmp", 0, 0);
    screen->status = FM_screen_status;
    if (!FM_screen_status) screen->size = SCREEN_FILE_BYTES;
    return screen;
}

void FM_ReportCaptureScreen(struct report_blob *screen, char *bmp)
{
    unsigned short *pixels = (unsigned short *)(bmp + SCREEN_HEADER_BYTES);
    unsigned int x, y, i;
    for (y = 0; y < SCREEN_HEIGHT; ++y) {
        const unsigned char *video = y < FM_video.height ?
            (const unsigned char *)(uintptr_t)(FM_video.address + y * FM_video.pitch * 2) : 0;
        const unsigned int *layers[LCD_LAYERS];
        for (i = 0; i < LCD_LAYERS; ++i) {
            const struct FM_ReportPlane *plane = &FM_osd[i];
            layers[i] = y < plane->height ?
                (const unsigned int *)(uintptr_t)(plane->address + y * plane->pitch * 4) : 0;
        }
        for (x = 0; x < SCREEN_WIDTH; ++x) {
            unsigned int red = 0, green = 0, blue = 0;
            if (video && x < FM_video.width) {
                const unsigned char *pair = video + (x & ~1u) * 2;
                int luminance = pair[x & 1] > 16 ? (pair[x & 1] - 16) * 298 : 0;
                int cb = pair[2] - 128, cr = pair[3] - 128;
                red = FM_Channel(luminance + 409 * cr);
                green = FM_Channel(luminance - 100 * cb - 208 * cr);
                blue = FM_Channel(luminance + 516 * cb);
            }
            for (i = 0; i < LCD_LAYERS; ++i) {
                unsigned int pixel, alpha;
                if (!layers[i] || x >= FM_osd[i].width) continue;
                pixel = layers[i][x];
                /* Format 1 stores A, B, G, R in successive bytes. */
                alpha = pixel & 255;
                red = FM_Blend(pixel >> 24, red, alpha);
                green = FM_Blend((pixel >> 16) & 255, green, alpha);
                blue = FM_Blend((pixel >> 8) & 255, blue, alpha);
            }
            pixels[y * SCREEN_WIDTH + x] =
                ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3);
        }
    }
    report_bmp_header((unsigned char *)bmp);
    screen->data = bmp;
}
