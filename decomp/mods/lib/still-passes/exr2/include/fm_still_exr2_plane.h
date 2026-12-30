#ifndef FM_STILL_EXR2_PLANE_H
#define FM_STILL_EXR2_PLANE_H

struct FM_PictureValues;

struct x70_still_plane {
    struct metadata_request *request;
    unsigned int address;            /* as the encoder reads it (may be the uncached alias) */
    unsigned int width, height, pitch;
    unsigned int repeat;             /* 1: the passes already changed this plane (same capture) */
    /* The part of the plane the encoder keeps, in plane pixels: the Resize packet's centered span
     * (window_x and window_width even). The digital teleconverter (35 and 50 mm) and native 16:9
     * and 1:1 encode a centered window of the plane and scale it to the output; L, M, S and the
     * added aspect ratios keep the whole plane. Anything drawn relative to the picture's edges
     * (frames, stamps, leaks) is laid out in this window, or the crop cuts it off. */
    unsigned int window_x, window_y, window_width, window_height;
    /* Window pixels per saved pixel, Q12, the larger axis: 4096 when the encoder saves the window at its own size
     * or smaller (28 mm; L, M, S; every aspect; 35 and 50 mm with DIGITAL TELE-CONV. upscaling off), about 3277
     * at 35 mm and 2295 at 50 mm when it scales the window up to the full size. */
    unsigned int saved_scale_q12;
    /* Every plane pixel read after the passes (FM_StillDescription.kept), contains the window:
     * kept_x a multiple of 32. */
    unsigned int kept_x, kept_y, kept_width, kept_height;
    unsigned int *capture_flags;      /* optional receipt for the encoder */
    struct FM_PictureValues *metadata; /* optional snapshot for the saved output */
    const void *stage;                /* the capture stage, or 0 for the one whose MakerNote was just written */
};

#endif
