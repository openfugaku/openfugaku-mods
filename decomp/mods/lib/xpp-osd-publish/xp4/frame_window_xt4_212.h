#ifndef FRAME_WINDOW_XT4_212_H
#define FRAME_WINDOW_XT4_212_H

/* The memory of Focal's two 900x600 frame buffers on the X-T4 2.12 (frame_window_xt4_212.c;
 * evidence in). Bank 0, mapped cached and execute-never. */
#define XT4_FRAME_WINDOW 0x3763a000u
#define XT4_FRAME_WINDOW_BYTES 0x42d000u

/* Nonzero while the window is Focal's: in the stock memory layouts whose picture pools keep out of
 * it. Checked before every paint and scanout; 0 gives the display and the menu to stock. */
int xpp_osd_publish_xt4_window_ours(void);
/* How often stock was given the window: its writes may still be in the cache. */
unsigned int xpp_osd_publish_xt4_window_given(void);

#endif
