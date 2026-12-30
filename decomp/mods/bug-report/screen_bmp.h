#ifndef FM_REPORT_SCREEN_BMP_H
#define FM_REPORT_SCREEN_BMP_H

#include <string.h>

enum {
    SCREEN_WIDTH = 720,
    SCREEN_HEIGHT = 480,
    SCREEN_PIXELS = SCREEN_WIDTH * SCREEN_HEIGHT,
    SCREEN_BUFFER_BYTES = SCREEN_PIXELS * 2,
    SCREEN_HEADER_BYTES = 66,
    SCREEN_FILE_BYTES = SCREEN_HEADER_BYTES + SCREEN_BUFFER_BYTES,
};

static inline void report_bmp_word(unsigned char *p, unsigned int n)
{
    p[0] = n;
    p[1] = n >> 8;
    p[2] = n >> 16;
    p[3] = n >> 24;
}

static inline void report_bmp_header(unsigned char *header)
{
    memset(header, 0, SCREEN_HEADER_BYTES);
    header[0] = 'B';
    header[1] = 'M';
    report_bmp_word(header + 2, SCREEN_FILE_BYTES);
    report_bmp_word(header + 10, SCREEN_HEADER_BYTES);
    report_bmp_word(header + 14, 40);
    report_bmp_word(header + 18, SCREEN_WIDTH);
    report_bmp_word(header + 22, (unsigned int)-SCREEN_HEIGHT);
    header[26] = 1;
    header[28] = 16;
    report_bmp_word(header + 30, 3);
    report_bmp_word(header + 34, SCREEN_BUFFER_BYTES);
    report_bmp_word(header + 54, 0xf800);
    report_bmp_word(header + 58, 0x07e0);
    report_bmp_word(header + 62, 0x001f);
}

#endif
