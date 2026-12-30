#include "focal_effects_layout.h"
#include <string.h>

static unsigned int byte(float value)
{
    if (!(value > 0.0f)) return 0;
    return value >= 255.0f ? 255 : (unsigned int)(value + 0.5f);
}

static struct Focal_EffectsBackdrop material(enum Focal_EffectsBackdropKind kind, float blur,
    float saturation, float quality, float refraction, int thumb_refraction)
{
    const unsigned int loss = byte((1 - quality) * 100);
    return (struct Focal_EffectsBackdrop){
        .param = byte(blur * 4) << 8 | byte(saturation * 16) << 16 |
            (loss > 100 ? 100 : loss) | (thumb_refraction ? FOCAL_EFFECTS_THUMB_REFRACTION : 0),
        .refraction = (uint8_t)byte(refraction),
        .kind = (uint8_t)kind,
    };
}

struct backdrop_paint {
    struct Focal_EffectsBackdrop material;
    Clay_Color fill;
    Clay_CornerRadius corners;
};

static float radius(float value)
{
    if (!(value > 0.0f)) return 0.0f;
    if (value >= 255.9375f) return 255.9375f;
    return (unsigned int)(value * 16.0f + 0.5f) / 16.0f;
}

static void paint_backdrop(struct Focal_LayerPainter *painter, const void *context)
{
    const struct backdrop_paint *paint = context;
    if (Focal_Effects_drawers.backdrop)
        Focal_LayerPainter_custom(painter, (uint32_t)Focal_Effects_drawers.backdrop,
                                  &paint->material, sizeof paint->material);
    Focal_LayerPainter_roundedFill(painter, paint->fill, paint->corners);
}

void *Focal_Effects_backdrop(Clay_Color fill, Clay_CornerRadius corners, float blur,
                            float saturation, float quality, float refraction, int thumb_refraction)
{
    struct backdrop_paint paint = {
        .material = material(FOCAL_EFFECTS_BACKDROP_PANE, blur, saturation, quality, refraction, thumb_refraction),
        .fill = fill, .corners = corners,
    };
    paint.material.radii[0] = radius(corners.topLeft);
    paint.material.radii[1] = radius(corners.topRight);
    paint.material.radii[2] = radius(corners.bottomLeft);
    paint.material.radii[3] = radius(corners.bottomRight);
    return Focal_LayerLayout_paint(paint_backdrop, &paint, sizeof paint);
}

void *Focal_Effects_backdropBegin(float blur, float saturation, float quality,
                                 float refraction, int thumb_refraction)
{
    if (!Focal_Effects_drawers.backdrop) return 0;
    const struct Focal_EffectsBackdrop payload =
        material(FOCAL_EFFECTS_BACKDROP_GROUP, blur, saturation, quality, refraction, thumb_refraction);
    return Focal_LayerLayout_custom((uint32_t)Focal_Effects_drawers.backdrop, &payload, sizeof payload);
}

void *Focal_Effects_backdropEnd(void)
{
    if (!Focal_Effects_drawers.backdrop) return 0;
    const struct Focal_EffectsBackdrop payload = {.kind = FOCAL_EFFECTS_BACKDROP_END};
    return Focal_LayerLayout_custom((uint32_t)Focal_Effects_drawers.backdrop, &payload, sizeof payload);
}

static int16_t mesh_subpixels(float value)
{
    const float scaled = value * FOCAL_DL_SUBPIXEL;
    return (int16_t)(scaled + (scaled < 0.0f ? -0.5f : 0.5f));
}

void *Focal_Effects_mesh(const struct Focal_EffectsMeshVertex *vertices, uint32_t vertex_count,
                        const uint16_t *indices, uint32_t index_count, uint32_t flags)
{
    if (!vertices || !indices || !vertex_count || !index_count || index_count % 3u ||
        vertex_count > FOCAL_EFFECTS_MESH_VERTICES || index_count > FOCAL_EFFECTS_MESH_INDICES ||
        !Focal_Effects_drawers.mesh) return 0;
    for (unsigned int i = 0; i < index_count; ++i)
        if (indices[i] >= vertex_count) return 0;
    for (unsigned int i = 0; i < vertex_count; ++i) {
        const float x = vertices[i].x * FOCAL_DL_SUBPIXEL, y = vertices[i].y * FOCAL_DL_SUBPIXEL;
        if (!(x >= INT16_MIN && x <= INT16_MAX && y >= INT16_MIN && y <= INT16_MAX)) return 0;
    }
    const struct Focal_EffectsMesh header = {(uint16_t)vertex_count, (uint16_t)index_count, flags};
    const uint32_t vertex_bytes = vertex_count * sizeof(struct Focal_EffectsPackedMeshVertex);
    const uint32_t index_bytes = index_count * sizeof *indices;
    void *memory;
    void *custom = Focal_LayerLayout_customAllocate((uint32_t)Focal_Effects_drawers.mesh,
        sizeof header + vertex_bytes + index_bytes, &memory);
    if (!custom) return 0;
    unsigned char *payload = memory;
    memcpy(payload, &header, sizeof header);
    for (unsigned int i = 0; i < vertex_count; ++i) {
        const struct Focal_EffectsMeshVertex *src = &vertices[i];
        const struct Focal_EffectsPackedMeshVertex packed = {
            mesh_subpixels(src->x), mesh_subpixels(src->y), src->r, src->g, src->b, src->a,
        };
        memcpy(payload + sizeof header + i * sizeof packed, &packed, sizeof packed);
    }
    memcpy(payload + sizeof header + vertex_bytes, indices, index_bytes);
    return custom;
}
