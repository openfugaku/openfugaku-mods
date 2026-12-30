#include "fm_warp_window.h"

#include <math.h>
#include <stdio.h>

static unsigned int failures;

static void expect(int condition, const char *what)
{
    if (!condition) {
        printf("FAIL: %s\n", what);
        ++failures;
    }
}

/* The decimated limit must reach the last decimated sample of the span. */
static void linear_span_fits(unsigned int length, unsigned int destination, unsigned int scale,
                             unsigned int shift, unsigned int source, const char *what)
{
    struct FM_warp_axis axis = {(destination - length) / 2, length, destination, scale, shift, 1,
                                source, ((source >> shift) - 1) << shift};
    unsigned int extent = FM_warp_window_extent(&axis, 0);
    unsigned int limit = ((extent >> shift) - 1) << shift;
    unsigned int start = FM_warp_window_start(&axis, extent);
    expect((unsigned long long)(limit >> shift) * 4096 >= (unsigned long long)(length - 1) * axis.scale, what);
    expect(start + extent <= source, what);
}

/* A barrel lens corrected with its corners kept in the frame: the sample for
 * output radius r lies at r * (1 + k r^2) / (1 + k rc^2), k < 0, in source
 * pixels from the optical axis, so mid-edges sample outside the linear span. */
static double corrected_row(double x, double y, double center_x, double center_y, double corner)
{
    const double k = -0.02 / (corner * corner);
    double dx = x - center_x, dy = y - center_y, r2 = dx * dx + dy * dy;
    return center_y + dy * (1 + k * r2) / (1 + k * corner * corner);
}

/* Largest overrun, in rows, of the 1.85:1 crop's top and bottom edges. */
static double overrun(int corrected)
{
    const unsigned int width = 4896, height = 3264, crop = 2648, top = (height - crop) / 2;
    struct FM_warp_axis axis = {top, crop, height, 4096, 0, 1, height, height - 1};
    unsigned int extent = FM_warp_window_extent(&axis, corrected);
    unsigned int first = FM_warp_window_start(&axis, extent);
    unsigned int limit = extent - 1;
    double center_x = (width - 1) / 2.0, center_y = (height - 1) / 2.0;
    double corner = sqrt(center_x * center_x + (crop - 1) / 2.0 * (crop - 1) / 2.0);
    double worst = 0;
    unsigned int x;
    for (x = 0; x < width; x += 16) {
        /* Linear rows first + limit/2 -+ (crop - 1)/2, then the correction. */
        double up = corrected_row(x, center_y - (crop - 1) / 2.0, center_x, center_y, corner) - first;
        double down = corrected_row(x, center_y + (crop - 1) / 2.0, center_x, center_y, corner) - first;
        if (-up > worst) worst = -up;
        if (down - limit > worst) worst = down - limit;
    }
    return worst;
}

static void saved_span(unsigned int source, unsigned int full, unsigned int saved, unsigned int first,
                       unsigned int length, const char *what)
{
    unsigned int start, span = FM_warp_saved_span(source, full, saved, &start);
    expect(start == first && span == length, what);
}

int main(void)
{
    saved_span(3264, 3264, 2760, 252, 2760, "L 16:9 rows");
    saved_span(3264, 2304, 1944, 255, 2754, "M 16:9 rows");
    saved_span(4896, 4896, 3264, 816, 3264, "L 1:1 columns");
    saved_span(4896, 3456, 2304, 816, 3264, "M 1:1 columns");
    saved_span(3264, 3264, 3264, 0, 3264, "3:2 rows");
    /* Observed M and S captures and the RAF's 1920-wide preview. */
    linear_span_fits(1280, 2304, 5803, 0, 3264, "M 65:24 span");
    linear_span_fits(920, 1664, 8034, 0, 3264, "S 65:24 span");
    linear_span_fits(712, 1280, 5223, 1, 3264, "RAF preview 65:24 span");
    {
        /* M 65:24 programmed limit 1812 for a 1812.02-row span. */
        struct FM_warp_axis axis = {512, 1280, 2304, 5803, 0, 1, 3264, 3263};
        expect(FM_warp_window_extent(&axis, 0) == 1814, "M 65:24 extent");
    }
    {
        /* A full-width axis cannot grow: the step shortens instead. */
        struct FM_warp_axis axis = {0, 3456, 3456, 5803, 0, 2, 4896, 4895};
        unsigned int extent = FM_warp_window_extent(&axis, 0);
        expect(extent == 4896, "full-width extent");
        expect((unsigned long long)4895 * 4096 >= (unsigned long long)3455 * axis.scale, "full-width step");
    }
    {
        /* With correction, a centered crop keeps stock's whole source. */
        struct FM_warp_axis axis = {308, 2648, 3264, 4096, 0, 1, 3264, 3263};
        unsigned int extent = FM_warp_window_extent(&axis, 1);
        expect(extent == 3264 && FM_warp_window_start(&axis, extent) == 0, "corrected centered window");
        expect(axis.scale == 4096, "corrected scale unchanged");
    }
    {
        /* The RAF preview's decimated source keeps its stock limit too. */
        struct FM_warp_axis axis = {284, 712, 1280, 5223, 1, 1, 3264, 3262};
        unsigned int extent = FM_warp_window_extent(&axis, 1);
        expect(extent == 3264 && FM_warp_window_start(&axis, extent) == 0, "corrected decimated window");
    }
    {
        /* An off-center crop (digital teleconversion) keeps the widest
         * window centered on it, and still covers its linear span. */
        struct FM_warp_axis axis = {600, 1200, 3264, 3277, 0, 1, 3264, 3263};
        unsigned int extent = FM_warp_window_extent(&axis, 1);
        unsigned int first = FM_warp_window_start(&axis, extent);
        unsigned int covering = FM_warp_window_extent(&(struct FM_warp_axis){600, 1200, 3264, 3277, 0, 1, 3264, 3263}, 0);
        int center = (int)(2 * first + extent - 1) - (int)(3263 + (2 * 600 + 1200 - 3264) * 3277 / 4096);
        expect(extent >= covering && first + extent <= 3264, "off-center window inside source");
        expect(center >= -1 && center <= 1, "off-center window centered on the crop");
    }
    /* The tight window lets the corrected mid-edges overrun. */
    expect(overrun(0) > 1, "uncorrected window shows the overrun");
    expect(overrun(1) <= 0, "corrected window holds every corrected sample");
    if (failures) return 1;
    puts("window: ok");
    return 0;
}
