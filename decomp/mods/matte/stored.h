/* The `matte` section of FUJIMOD/SETTINGS.JSN on the cameras with a color, a size and a ratio (README.md "The
 * settings file"): one reader and one writer that know every value, whatever the camera at hand offers. */
#ifndef MATTE_STORED_H
#define MATTE_STORED_H

struct x70_json_writer;

enum MatteColor {
    MATTE_COLOR_WHITE,
    MATTE_COLOR_BLACK,
    MATTE_COLOR_GRAY_50
};

/* Pixels as such, percents of the longer side from MATTE_BORDER_PERCENT + 1 to + MATTE_BORDER_PERCENTS. */
enum MatteBorder {
    MATTE_BORDER_8_PX = 8,
    MATTE_BORDER_64_PX = 64,
    MATTE_BORDER_128_PX = 128,
    MATTE_BORDER_PERCENT = 1000,
    MATTE_BORDER_5_PERCENT = 1005,
    MATTE_BORDER_10_PERCENT = 1010,
    MATTE_BORDER_25_PERCENT = 1025,
    MATTE_BORDER_PERCENTS = 25
};

enum MatteStoredRatio {
    MATTE_RATIO_EQUAL,          /* the same border on all four sides */
    MATTE_RATIO_AS_PHOTO,       /* the photo's own proportions */
    MATTE_RATIO_FIXED           /* width : height, each 1 to 65535 */
};

enum MatteStoredShrink {
    MATTE_SHRINK_UNSAID,        /* OFF where the canvas grows, ON where the photograph is scaled */
    MATTE_SHRINK_ON,
    MATTE_SHRINK_OFF
};

struct matte_stored {
    int enabled, color, border, shrink;         /* 0 or 1, MATTE_COLOR_, MATTE_BORDER_, MATTE_SHRINK_ */
    int ratio;                                  /* MATTE_RATIO_ */
    int width, height;                          /* 0 unless MATTE_RATIO_FIXED */
};

/* What a section without any key holds. */
#define MATTE_STORED_DEFAULT {0, MATTE_COLOR_WHITE, MATTE_BORDER_5_PERCENT, MATTE_SHRINK_UNSAID, MATTE_RATIO_EQUAL, 0, 0}

/* 1, 0 for a section without any key (a missing one reads as that too), or -22 with `out` as it was. */
int matte_stored_read(const char *text, int length, struct matte_stored *out);
/* 0, -1 for a value out of range, -28 for a full buffer. */
int matte_stored_write(struct x70_json_writer *writer, const struct matte_stored *stored);
/* The offered size nearest to `border` on a longer side of 6000 pixels, the smaller of two equally near. */
int matte_stored_nearest(int border, const int *offered, int count);

#endif
