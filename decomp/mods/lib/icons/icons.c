#include "x70mod.h"
#include "api.h"
#include "include/x70_icons.h"
#include "graphics/openvg/core/vgc_state.h"

unsigned int vgc_create_paint(void);
void vgc_destroy_paint(int paint);
int vgc_create_path(int format, int datatype, float scale, float bias,
                    int segment_capacity, int coordinate_capacity,
                    int capabilities);
void vgc_destroy_path(int path);
void vgc_append_path_data(unsigned int path, int segment_count,
                          const unsigned char *segments,
                          const void *coordinates);
void vgc_set_paint(unsigned int paint, unsigned int paint_modes);
void vgc_set_paint_rgba(struct vgc_context *context, unsigned int paint,
                        unsigned int rgba);
void vgc_set_integer(int parameter, int value);
void vgc_set_float(unsigned int parameter, float value);
int vgc_get_error(void);
void vgc_client_load_matrix(const float *matrix);
void vgc_client_draw_path(unsigned int path, unsigned int paint_modes);
void *gles_device_get_backend_object(void);

static const struct x70_icon_definition *find_icon(unsigned int id)
{
    unsigned int i;
    id = x70_icons_turn_source(id);
    for (i = 0; i < x70_icon_definition_count; ++i)
        if (x70_icon_definitions[i].id == id) return &x70_icon_definitions[i];
    return 0;
}

static int icon_measure(unsigned int id, unsigned int height,
                        unsigned int *width_out)
{
    unsigned int source = x70_icons_outline_source(id);
    if (!width_out || !find_icon(source ? source : id) || !height || height > 254u) return -1;
    *width_out = height;
    return 0;
}

static int draw_icons(const struct x70_vector *entries, unsigned int count,
                      unsigned int page)
{
    struct vgc_context *backend = gles_device_get_backend_object();
    unsigned int paint, i, path_index;

    if (!backend || !entries || !count) return -1;
    paint = vgc_create_paint();
    if (!paint) return -1;
    vgc_set_paint_rgba(backend, paint, 0xffffffffu);
    vgc_set_paint(paint, 1);
    vgc_set_paint(paint, 2);
    vgc_set_integer(0x1100, 0x1400);
    vgc_set_integer(0x1170, 0);

    for (i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        const struct x70_icon_definition *icon;
        float matrix[9];

        if (entry->page != page) continue;
        unsigned int source = x70_icons_outline_source(entry->id);
        unsigned int outline = x70_icons_outline_width(entry->id);
        unsigned int turns = x70_icons_turns(entry->id);
        float scale_x = (float)entry->w / 24.0f;
        float scale_y = (float)entry->h / 24.0f;
        icon = find_icon(source ? source : entry->id);
        if (!icon) goto failed;
        /* SVG viewBox coordinates point down; the cell stores rows upward.
         * A turned icon rotates about the 24-unit viewBox center. */
        matrix[0] = turns == 0u || turns == 2u ? (turns ? -scale_x : scale_x) : 0.0f;
        matrix[1] = turns == 1u ? -scale_x : turns == 3u ? scale_x : 0.0f;
        matrix[2] = 0.0f;
        matrix[3] = turns == 1u ? -scale_x : turns == 3u ? scale_x : 0.0f;
        matrix[4] = turns == 0u ? -scale_y : turns == 2u ? scale_y : 0.0f;
        matrix[5] = 0.0f;
        matrix[6] = (float)entry->x + (turns == 1u || turns == 2u ? 24.0f * scale_x : 0.0f);
        matrix[7] = (float)entry->y + (turns == 0u || turns == 1u ? 24.0f * scale_y : 0.0f);
        matrix[8] = 1.0f;
        vgc_client_load_matrix(matrix);
        for (path_index = 0; path_index < icon->path_count; ++path_index) {
            const struct x70_icon_path_definition *part = &icon->paths[path_index];
            int path = vgc_create_path(0, 1, 1.0f / 16.0f, 0.0f,
                part->segment_count, part->coordinate_count, 0x0fffu);
            if (!path) goto failed;
            vgc_append_path_data((unsigned int)path, part->segment_count,
                                 part->segments, part->coordinates);
            vgc_set_integer(0x1101, part->fill_rule);
            vgc_set_float(0x1110, (float)(part->stroke_width + 2u * outline) / 16.0f);
            vgc_set_float(0x1113, (float)part->stroke_miter_limit / 16.0f);
            vgc_set_integer(0x1111, part->stroke_cap);
            vgc_set_integer(0x1112, part->stroke_join);
            vgc_client_draw_path((unsigned int)path, part->paint_modes | (outline ? 1u : 0u));
            vgc_destroy_path(path);
            if (vgc_get_error()) goto failed;
        }
    }
    vgc_destroy_paint((int)paint);
    return vgc_get_error() ? -1 : 0;

failed:
    vgc_destroy_paint((int)paint);
    (void)vgc_get_error();
    return -1;
}

int x70_icons_ensure(struct x70_vectors *vectors, const unsigned int *ids,
                     unsigned int count, unsigned int height)
{
    unsigned int i, shadows = 0;
    if (!vectors || (count && !ids)) return -1;
    for (i = 0; i < count; ++i) {
        unsigned int source = x70_vectors_shadow_source(ids[i]);
        unsigned int id = source ? source : ids[i];
        unsigned int stroke_source = x70_icons_outline_source(id);
        if (!find_icon(stroke_source ? stroke_source : id)) return -1;
        shadows += source != 0;
    }
    if (!shadows) return x70_vectors_ensure_with(vectors, ids, count, height, icon_measure, draw_icons);
    for (i = 0; i < count; ++i) {
        int result = x70_vectors_shadow_source(ids[i]) ?
            x70_vectors_ensure_shadow_with(vectors, &ids[i], 1, height, icon_measure, draw_icons) :
            x70_vectors_ensure_with(vectors, &ids[i], 1, height, icon_measure, draw_icons);
        if (result) return -1;
    }
    return 0;
}
