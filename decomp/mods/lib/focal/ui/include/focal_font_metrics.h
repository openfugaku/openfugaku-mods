#ifndef FOCAL_FONT_METRICS_H
#define FOCAL_FONT_METRICS_H

/* The stock font's vertical proportions, as fractions of its size, from the
 * top of a text element's box: the baseline, cap height and x-height. Measured
 * from the stock rasterizer (font class 5, regular; bold draws offset copies
 * and shares them) at sizes 16 to 40, within a pixel at every size. Lay
 * artwork that sits in a line of text against these, as type. */
#define FOCAL_FONT_BASELINE 0.86f
#define FOCAL_FONT_CAP_HEIGHT 0.68f
#define FOCAL_FONT_X_HEIGHT 0.48f
/* The blank space a letter carries before its ink (n, H, o, t and 3 at 22
 * and 32). Artwork set in a line of text takes it on both sides so word
 * spaces beside it look like the ones between words. */
#define FOCAL_FONT_SIDE_BEARING 0.05f

#endif
