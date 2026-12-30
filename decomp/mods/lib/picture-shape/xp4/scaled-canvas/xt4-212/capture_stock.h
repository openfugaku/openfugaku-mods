#ifndef FM_SCALED_CANVAS_CAPTURE_STOCK_H
#define FM_SCALED_CANVAS_CAPTURE_STOCK_H

/* capture.c's look at the drive mode on the X-T4 2.12: included by it alone. */
#define DRIVE (*(const volatile unsigned char *)0x01AF280Cu)    /* 0 single; 1 and 2 are CL and CH */
#endif
