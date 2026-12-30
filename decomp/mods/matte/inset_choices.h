/* The matte's choices where the still keeps its size or shrinks: OFF, then WHITE and BLACK in THIN, MEDIUM and THICK. The stored names are the ones in
 * SETTINGS.JSN and the widths are thousandths of the picture width. */
#ifndef MATTE_INSET_CHOICES_H
#define MATTE_INSET_CHOICES_H

/* X(value, label, stored name) in menu order. */
#define MATTE_INSET_CHOICES(X)             \
    X(0, "OFF", "off")                   \
    X(1, "WHITE THIN", "white-thin")     \
    X(2, "WHITE MEDIUM", "white-medium") \
    X(3, "WHITE THICK", "white-thick")   \
    X(4, "BLACK THIN", "black-thin")     \
    X(5, "BLACK MEDIUM", "black-medium") \
    X(6, "BLACK THICK", "black-thick")
#define MATTE_INSET_COUNT 7u

/* The border's width and luma for a choice of 1 .. 6. */
static inline unsigned int matte_inset_border(unsigned int choice)
{
    static const unsigned char widths[] = {30, 60, 100};
    return widths[(choice - 1u) % 3u];
}

static inline unsigned int matte_inset_luma(unsigned int choice)
{
    return choice <= 3u ? 255u : 0u;
}

#endif
