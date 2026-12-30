/* Rectangle callbacks recorded as immutable GVFF; stock draws the vector.
 * Capture is scoped to one callback on the stock overlay task. Outside that
 * scope the verified rectangle constructor call passes through unchanged. */
#include "api.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "x70mod_target.h"
#include "fm_overlay_geometry.h"
#include "ui/render/ov48b_state.h"

static struct x70_bitmap_rect_icon *recording;
static int origin_x, origin_y;
static unsigned char colors[2][4];
static unsigned int color_count;
static float display_origin_x, display_origin_y;
static unsigned short display_width, display_height;

static void scalar(unsigned int *word, float value)
{
    union { float value; unsigned int word; } bits;
    bits.value = value; *word = bits.word;
}
static void header(struct x70_bitmap_rect_icon *icon)
{
    unsigned int *words = (unsigned int *)icon->bitmap.data;
    app_copy_bytes(words, "GVFF", 4); words[2] = (1u << 16) | 2; words[4] = 56;
    words[5] = words[6] = icon->used;
    scalar(&words[10], 0); scalar(&words[11], 0);
    scalar(&words[12], (float)icon->bitmap.width);
    scalar(&words[13], -(float)icon->bitmap.height);
}
void x70_bitmap_prepare(unsigned int id)
{
    const struct x70_bitmap_resource *resource = x70_bitmap_resource(id);
    if (resource && resource->prepare) resource->prepare(resource);
}
int x70_bitmap_fixed_colors(unsigned int id)
{
    const struct x70_bitmap_resource *resource = x70_bitmap_resource(id);
    /* Only rectangle recipes prepare their vector; the bitmap leads the icon. */
    return resource && resource->prepare &&
        ((const struct x70_bitmap_rect_icon *)resource)->fixed;
}
void x70_bitmap_rect_bind(struct x70_bitmap_rectangles *storage, unsigned int slot,
                         const void *owner, int index, unsigned int width, unsigned int height,
                         void (*prepare)(const struct x70_bitmap_resource *))
{
    struct x70_bitmap_rect_icon *icon;
    if (!storage || slot >= storage->count || !storage->rectangles) return;
    icon = &storage->icons[slot];
    if (icon->bitmap.magic) return;
    icon->bitmap.magic = X70_BITMAP_RESOURCE_MAGIC;
    icon->bitmap.width = width; icon->bitmap.height = height;
    icon->bitmap.data = storage->data + slot * X70_BITMAP_RECT_BYTES(storage->rectangles);
    icon->bitmap.size = X70_BITMAP_RECT_BYTES(storage->rectangles);
    icon->bitmap.prepare = prepare;
    icon->capacity = storage->rectangles; icon->owner = owner; icon->index = index;
    icon->fixed = storage->fixed;
    header(icon);
}
int x70_bitmap_rect_begin(struct x70_bitmap_rect_icon *icon, int x_origin, int y_origin)
{
    if (recording || !icon || icon->error) return -1;
    recording = icon; origin_x = x_origin; origin_y = y_origin;
    /* Stock rounds each legacy rectangle's endpoints after transforming
     * overlay pixels. Keep that pixel grid inside the combined vector too;
     * otherwise its interior edges acquire fractional coverage. */
    display_origin_x = icon->index < 0 ? X70MOD_MENU_CALLBACK_ICONS_ROW_X : X70MOD_MENU_CALLBACK_ICONS_CHOICE_X;
    display_origin_y = 0;
    display_width = icon->bitmap.width; display_height = icon->bitmap.height;
    fm_overlay_transform_geometry(ov48b_palette.option_secondary, &display_origin_x, &display_origin_y,
                                 &display_width, &display_height);
    icon->used = 0; color_count = 0;
    return 0;
}
/* Capture the call inside overlay_fill_pixel_rectangle, including calls
 * through menu-theme's stock-entry trampoline. Palette selectors have
 * already resolved its SWATCH token and icon-style colors. */
int x70_bitmap_rectangle(int x, int y, unsigned int width, unsigned int height,
                         unsigned short kind, unsigned int id, const unsigned short *text,
                         unsigned short advance, unsigned short metric,
                         short scale_x, short scale_y)
{
    struct x70_bitmap_rect_icon *icon = recording;
    unsigned int n, role = 0, component, *paint, *path;
    const unsigned char *color = ov48b_palette.secondary;
    float pixel_x, pixel_y;
    unsigned short pixel_width = width, pixel_height = height;
    if (!icon) return ov48b_create_resource(x, y, width, height, kind, id, text,
                                          advance, metric, scale_x, scale_y);
    n = icon->used++;
    x -= origin_x; y -= origin_y;
    if (n >= icon->capacity || x < 0 || y < 0 ||
        x + width > icon->bitmap.width || y + height > icon->bitmap.height) {
        icon->error = 1; return -1;
    }
    if (!icon->fixed) {
        for (role = 0; role < color_count; ++role) {
            for (component = 0; component < 4 && colors[role][component] == color[component]; ++component) {}
            if (component == 4) break;
        }
        if (role == color_count) {
            if (color_count == 2) { icon->error = 1; return -1; }
            app_copy_bytes(colors[color_count++], color, 4);
        }
    }
    if (icon->ready) return 0;
    pixel_x = (float)(x + (icon->index < 0 ? X70MOD_MENU_CALLBACK_ICONS_ROW_X : X70MOD_MENU_CALLBACK_ICONS_CHOICE_X));
    pixel_y = (float)y;
    fm_overlay_transform_geometry(ov48b_palette.option_secondary, &pixel_x, &pixel_y, &pixel_width, &pixel_height);
    pixel_x -= display_origin_x; pixel_y -= display_origin_y;
    /* Paints lead paths, each rectangle needs one 36-byte paint and one
     * 92-byte path. Unused declaration slots stay outside the GVFF counts. */
    paint = (unsigned int *)(icon->bitmap.data + 56 + n * 36);
    paint[1] = 0x1b00;
    if (icon->fixed) {
        scalar(&paint[2], color[3] ? (float)color[3] / 255 : -1.0f);
        scalar(&paint[3], (float)color[2] / 255);
        scalar(&paint[4], (float)color[1] / 255);
        /* 2 is clamped to opaque by OpenVG, but does not match stock's
         * three RGBA palette keys; fixed swatches retain literal RGB. */
        scalar(&paint[5], 2.0f);
    } else {
        scalar(&paint[2], (float)role); scalar(&paint[3], (float)role);
        scalar(&paint[4], (float)role); scalar(&paint[5], 1.0f);
    }
    path = (unsigned int *)(icon->bitmap.data + 56 + icon->capacity * 36 + n * 92);
    path[0] = 2; path[2] = 1; path[4] = n; path[5] = 0x29a;
    path[6] = 0x1900; path[7] = 0x1800; path[8] = 0x1700;
    scalar(&path[9], 1); scalar(&path[10], 10); path[11] = 5; path[12] = 32;
    app_copy_bytes(&path[13], "\002\004\004\004\000\000\000\000", 8);
    scalar(&path[15], pixel_x); scalar(&path[16], -pixel_y);
    scalar(&path[17], pixel_x + pixel_width); scalar(&path[18], -pixel_y);
    scalar(&path[19], pixel_x + pixel_width); scalar(&path[20], -(pixel_y + pixel_height));
    scalar(&path[21], pixel_x); scalar(&path[22], -(pixel_y + pixel_height));
    return 0;
}
FM_HOOK_CALL(overlay_fill_pixel_rectangle, ov48b_create_resource, 1, x70_bitmap_rectangle);

int x70_bitmap_rect_end(void)
{
    struct x70_bitmap_rect_icon *icon = recording;
    if (!icon) return -1;
    recording = 0;
    if (icon->error || !icon->used) { icon->error = 1; return -1; }
    if (!icon->ready) {
        unsigned int i;
        unsigned char *destination = (unsigned char *)icon->bitmap.data + 56 + icon->used * 36;
        const unsigned char *source = icon->bitmap.data + 56 + icon->capacity * 36;
        /* Compact the paths after the actual paints; GVFF has no padding
         * between those tables. The source precedes no destination bytes. */
        for (i = 0; i < icon->used * 92; ++i) destination[i] = source[i];
        header(icon);
        scalar((unsigned int *)icon->bitmap.data + 12, (float)display_width);
        scalar((unsigned int *)icon->bitmap.data + 13, -(float)display_height);
        icon->ready = 1;
    }
    if (!icon->fixed) {
        app_copy_bytes(ov48b_palette.primary, colors[0], 4);
        if (color_count > 1) app_copy_bytes(ov48b_palette.secondary, colors[1], 4);
    }
    return 0;
}
