#ifndef FM_DECIMAL_H
#define FM_DECIMAL_H

/* Write the decimal digits of value at out, terminate it, and return the
 * position after the digits. */
char *FM_putDecimal(char *out, unsigned int value);

/* UTF-8 dimensions and rounded megapixels for 16-bit image dimensions. */
enum { FM_IMAGE_SIZE_TEXT_BYTES = sizeof("65535×65535 (4295M)") };
void FM_formatImageSize(char *out, unsigned int width, unsigned int height);

#endif
