#include "Image.h"
#include "focal_layer_layout.h"

/* Each image view keeps one renderer slot by its element id; a new id takes
 * the slot used longest ago. */
static uint32_t slot_ids[FOCAL_LAYER_GL_IMAGES];
static unsigned int slot_used[FOCAL_LAYER_GL_IMAGES], uses;

static unsigned int slot_for(uint32_t id)
{
    unsigned int slot, oldest = 0;
    for (slot = 0; slot < FOCAL_LAYER_GL_IMAGES; ++slot) {
        if (slot_ids[slot] == id) break;
        if (slot_used[slot] < slot_used[oldest]) oldest = slot;
    }
    if (slot == FOCAL_LAYER_GL_IMAGES) slot = oldest;
    slot_ids[slot] = id;
    slot_used[slot] = ++uses;
    return slot;
}

void Focal_ImageTinted(Clay_ElementId id, uint32_t key, const struct Focal_LayerGLImage *image,
                       Clay_Color tint, int smooth)
{
    const int drawer = Focal_LayerGL_imageDrawer();
    unsigned int slot;
    unsigned int c[4];
    const float from[4] = {tint.r, tint.g, tint.b, tint.a};

    if (!drawer) return;
    slot = slot_for(key);
    if (Focal_LayerGL_setImage(slot, image)) return;
    for (unsigned int i = 0; i < 4; ++i)
        c[i] = from[i] <= 0.0f ? 0u : from[i] >= 255.0f ? 255u : (unsigned int)(from[i] + 0.5f);
    const struct Focal_LayerGLCustomValues values = {
        Focal_LayerGL_imageValue(slot, c[0], c[1], c[2], c[3], smooth), image->revision};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .custom = {.customData = Focal_LayerLayout_custom((uint32_t)drawer, &values, sizeof values)},
    }) {}
}

void Focal_Image(Clay_ElementId id, const struct Focal_LayerGLImage *image)
{
    const int drawer = Focal_LayerGL_imageDrawer();
    unsigned int slot;

    if (!drawer) return;
    slot = slot_for(id.id);
    if (Focal_LayerGL_setImage(slot, image)) return;
    const struct Focal_LayerGLCustomValues values = {slot, image->revision};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .custom = {.customData = Focal_LayerLayout_custom((uint32_t)drawer, &values, sizeof values)},
    }) {}
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"
#include "KeyHint.h"

struct image_preview {
    uint32_t pixels[6], revision;
};

static uint32_t preview_pixel(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha)
{
    return (red << 24) | (green << 16) | (blue << 8) | alpha;
}

static void swap_image_colors(void *context, uint32_t item)
{
    (void)item;
    struct image_preview *image = context;
    const uint32_t first = image->pixels[0];
    image->pixels[0] = image->pixels[3];
    image->pixels[3] = first;
    ++image->revision;
    Focal_relayout(image);
}

static const struct Focal_KeyHintDelegate image_delegate = {.tapped = swap_image_colors};

FOCAL_PREVIEW("Pixels in a layout box", .height = 280,
              .description = "A two-by-two pixel image stretches to its parent's box, preserves its row pitch, and refreshes when its revision changes.") {
    (void)props;
    FOCAL_COMPONENT(PixelImagePreview) {
        struct image_preview *state = FOCAL_STATE(struct image_preview);
        if (!state) return;
        if (!state->revision) {
            const uint32_t pixels[] = {
                preview_pixel(255, 0, 0, 255), preview_pixel(0, 255, 0, 128), preview_pixel(255, 0, 255, 255),
                preview_pixel(0, 0, 255, 255), preview_pixel(255, 255, 255, 255), preview_pixel(255, 0, 255, 255),
            };
            memcpy(state->pixels, pixels, sizeof pixels);
            state->revision = 1;
        }
        const struct Focal_LayerGLImage image = {
            .pixels = state->pixels, .width = 2, .height = 2, .pitch = 3,
            .revision = state->revision,
        };
        SDK_PREVIEW_PAGE(.padding = {24, 24, 24, 24}, .childGap = 16) {
            CLAY(FOCAL_ID("frame"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(320), CLAY_SIZING_FIXED(160)}},
            }) { Focal_Image(FOCAL_ID("pixels"), &image); }
            FOCAL_KEY_HINT("swap", .glyph = "Q", .label = "SWAP COLORS",
                .delegate = &image_delegate, .context = state);
        }
    }
}
#endif
