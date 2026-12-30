/* The CPU rasterizer's stroke runs (raster.c stroke_run) against a test of every sample: each icon the
 * image can draw, at the sizes menus use, plain and with an outline, gives the same samples. */
#include "../raster.c"

#include <stdio.h>

static struct x70_icon_raster raster;

/* Every sample of the scanline tested against every segment of the path. */
static void every_sample(const struct x70_icon_path_definition *definition, const struct x70_icon_raster_path *path,
                         unsigned int width, double y, double radius, unsigned char *mask)
{
    for (unsigned int p = 0; p < path->subpath_count; ++p) {
        const struct x70_icon_raster_subpath *sub = &path->subpaths[p];
        const unsigned int segments = sub->closed ? sub->count : sub->count - 1u, cap = definition->stroke_cap;
        for (unsigned int i = 0; sub->count >= 2 && i < segments; ++i) {
            const int start = !sub->closed && i == 0, end = !sub->closed && i + 1u == segments;
            const struct stroke_segment segment = {
                path->points[sub->first + i], path->points[sub->first + (i + 1u) % sub->count], y, radius, width,
                start && cap == 0x1701, end && cap == 0x1701, start && cap == 0x1702, end && cap == 0x1702};
            for (unsigned int n = 0; n < width * ICON_SUPERSAMPLE; ++n)
                if (stroke_contains(&segment, n))
                    mask[n / ICON_SUPERSAMPLE + 1u] |= (unsigned char)(1u << n % ICON_SUPERSAMPLE);
        }
    }
}

int main(void)
{
    static const unsigned int sizes[] = {15, 20, 25, 37, 40}, outlines[] = {0, 24};
    unsigned int scanlines = 0, wrong = 0;
    for (unsigned int i = 0; i < x70_icon_definition_count; ++i)
        for (unsigned int p = 0; p < x70_icon_definitions[i].path_count; ++p) {
            const struct x70_icon_path_definition *definition = &x70_icon_definitions[i].paths[p];
            struct x70_icon_raster_path *path = &raster.paths[0];
            path->point_count = path->subpath_count = 0;
            if (flatten_path(definition, path)) return 1;
            if (!(definition->paint_modes & 1u)) continue;
            for (unsigned int s = 0; s < sizeof sizes / sizeof sizes[0]; ++s)
                for (unsigned int o = 0; o < sizeof outlines / sizeof outlines[0]; ++o)
                    for (unsigned int line = 0; line < sizes[s] * ICON_SUPERSAMPLE; ++line, ++scanlines) {
                        const double y = ((double)line + 0.5) / ICON_SUPERSAMPLE * 24.0 / sizes[s];
                        const double radius = ((double)definition->stroke_width + 2.0 * outlines[o]) / 16.0 * 0.5;
                        unsigned char expected[X70_ICON_RASTER_MAX_SIZE + 2u] = {0};
                        memset(raster.mask, 0, sizeof raster.mask);
                        every_sample(definition, path, sizes[s], y, radius, expected);
                        scanline_stroke(&raster, definition, path, sizes[s], y, outlines[o]);
                        if (memcmp(expected, raster.mask, sizeof expected) && ++wrong < 9u)
                            printf("%s: %u pixels, outline %u, scanline %u differs\n", x70_icon_definitions[i].name,
                                   sizes[s], outlines[o], line);
                    }
        }
    printf("%u scanlines, %u wrong\n", scanlines, wrong);
    return !scanlines || wrong;
}
