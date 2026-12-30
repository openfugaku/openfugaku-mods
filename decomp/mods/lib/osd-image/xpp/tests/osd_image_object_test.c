/* Host-side XPP image-object constructor check; linked with xpp/osd_image.c. */
#include "x70_osd_image.h"
#include "xpp_osd_image.h"

struct ov48b_resource_object {
    unsigned int alignment[0xc0 / sizeof(unsigned int)];
};

static struct ov48b_resource_object object;
static unsigned int event, allocation_count, append_count, appended_bank;
static unsigned int display_width = 720, display_height = 480;
static unsigned char expected_transform;
volatile unsigned char osd_output_format;
static const unsigned int pixels[48 * 24];

struct ov48b_resource_object *ov48b_allocate_object(unsigned int bank)
{
    if (event != 0 || bank != 1) return 0;
    ++allocation_count;
    event = 1;
    return &object;
}

void ov48b_apply_palette_options(struct ov48b_resource_object *value)
{
    if (value != &object || event != 1) return;
    event = 2;
    ((unsigned char *)value)[0x44] = 0xa5; /* palette setup overwrites transform */
}

void ov48b_apply_item_components(struct ov48b_resource_object *value)
{
    if (value != &object || event != 2 || ((unsigned char *)value)[0x44] != expected_transform)
        return;
    event = 3;
}

void ov48b_append_object(unsigned int bank, struct ov48b_resource_object *value)
{
    if (value != &object || event != 3 || bank != 1) return;
    ++append_count;
    appended_bank = bank;
    event = 4;
}

unsigned int ov48b_display_width(void) { return display_width; }
unsigned int ov48b_display_height(void) { return display_height; }

static void reset(void)
{
    unsigned char *bytes = (unsigned char *)&object;
    unsigned int i;
    for (i = 0; i < sizeof object; ++i) bytes[i] = 0;
    event = allocation_count = append_count = appended_bank = 0;
}

static unsigned short u16(unsigned int offset)
{
    const unsigned char *bytes = (const unsigned char *)&object;
    return (unsigned short)(bytes[offset] | ((unsigned short)bytes[offset + 1] << 8));
}

static int check_canvas(unsigned int rotation, unsigned int canvas_width, unsigned int canvas_height)
{
    struct ov48b_resource_object *queued;
    unsigned int expected_x = rotation ? 422 : 170;
    unsigned int expected_y = rotation ? 262 : 422;

    reset();
    display_width = canvas_width;
    display_height = canvas_height;
    expected_transform = 0;
    queued = xpp_osd_canvas_image_in_group(7, 170, 422, pixels, 48, 24, 48, 48, 24,
        (enum xpp_osd_view_rotation)rotation);
    if (queued != &object || allocation_count != 1 || append_count != 1 || appended_bank != 1 || event != 4)
        return 0;
    if (((const unsigned char *)&object)[0x44] != 0 || ((const unsigned char *)&object)[0x45] != 7)
        return 0;
    if ((short)u16(0x2c) != (short)expected_x || (short)u16(0x2e) != (short)expected_y)
        return 0;
    if (u16(0x30) != (rotation ? 0 : 0) ||
        u16(0x32) != (rotation ? (unsigned short)(480 - canvas_width) : 0) ||
        u16(0x34) != (rotation ? canvas_height : canvas_width) ||
        u16(0x36) != (rotation ? canvas_width : canvas_height))
        return 0;
    if (u16(0x3a) != (rotation ? 270 : 0) ||
        ((const unsigned char *)&object)[0x3d] != (rotation ? 1 : 0))
        return 0;
    return 1;
}

static int check_native_api(void)
{
    struct ov48b_resource_object *queued;

    reset();
    expected_transform = 0x0f;
    queued = x70_osd_image_in_group(7, 170, 422, pixels, 48, 24, 48, 48, 24);
    return queued == &object && allocation_count == 1 && append_count == 1 && event == 4 &&
        ((const unsigned char *)&object)[0x44] == 0x0f &&
        (short)u16(0x2c) == 170 && (short)u16(0x2e) == 422 &&
        u16(0x20) == 48 && u16(0x22) == 24 && u16(0x24) == 48 &&
        u16(0x26) == 48 && u16(0x28) == 24 &&
        u16(0x12) == 100 && u16(0x14) == 100 &&
        u16(0x30) == 0 && u16(0x32) == 0 && u16(0x34) == 720 && u16(0x36) == 480 &&
        u16(0x3a) == 0 && ((const unsigned char *)&object)[0x3d] == 0;
}

static int check_invalid_rotation(void)
{
    reset();
    return xpp_osd_canvas_image_in_group(7, 170, 422, pixels, 48, 24, 48, 48, 24,
               (enum xpp_osd_view_rotation)180) == 0 &&
        allocation_count == 0 && append_count == 0 && event == 0;
}

static int check_invalid_inputs(void)
{
    reset();
    expected_transform = 0;
    if (xpp_osd_canvas_image_in_group(7, 170, 422, 0, 48, 24, 48, 48, 24,
            XPP_OSD_VIEW_ROTATION_0) != 0 || allocation_count != 0 || append_count != 0)
        return 0;
    if (xpp_osd_canvas_image_in_group(7, 170, 422, pixels, 0, 24, 48, 48, 24,
            XPP_OSD_VIEW_ROTATION_0) != 0 || allocation_count != 0 || append_count != 0)
        return 0;
    if (xpp_osd_canvas_image_in_group(7, 170, 422, pixels, 48, 0, 48, 48, 24,
            XPP_OSD_VIEW_ROTATION_0) != 0 || allocation_count != 0 || append_count != 0)
        return 0;
    if (xpp_osd_canvas_image_in_group(20, 170, 422, pixels, 48, 24, 48, 48, 24,
            XPP_OSD_VIEW_ROTATION_0) != 0 || allocation_count != 0 || append_count != 0)
        return 0;
    return event == 0;
}

static int run_tests(void)
{
    if (!check_native_api()) return 1;
    if (!check_canvas(0, 720, 480)) return 2;
    if (!check_canvas(0, 1024, 768)) return 3;
    if (!check_canvas(90, 1024, 768)) return 4;
    if (!check_canvas(270, 1024, 768)) return 5;
    if (!check_invalid_rotation()) return 6;
    if (!check_invalid_inputs()) return 7;
    return 0;
}

__attribute__((noreturn)) void _start(void)
{
    int result = run_tests();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(result) : "memory");
    __builtin_unreachable();
}
