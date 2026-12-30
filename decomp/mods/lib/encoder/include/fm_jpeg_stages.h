#ifndef FM_JPEG_STAGES_H
#define FM_JPEG_STAGES_H

/* Ordered changes to the window a still JPEG is encoded from and to the size its header states,
 * where stock fills the header apart from the encoder's descriptor (X-Processor 4). A provider owns
 * both stock seams; a part that changes the window registers a stage instead of hooking them.
 * Lower priorities run first and equal priorities keep registration order. */
struct FM_StillJpegStage {
    /* `descriptor` is the encoder's live descriptor words ([0] pitch, [1] x, [2] y, [3] width,
     * [4] height, ...): a stage may narrow the window. Stock programs each image of a shot from them,
     * and programs the same words again, as the stages left them, when it repeats an encode that came
     * out too large. A stage whose change must not be made twice asks FM_StillJpeg_firstAttempt. */
    void (*encode)(unsigned int *descriptor);
    /* The Exif record's PixelXDimension and PixelYDimension, after the stock fill and the stages
     * before this one. */
    void (*dimensions)(unsigned int *width, unsigned int *height);
};

/* Whether this is the first encode of the image. The descriptor words are the channel of stock's
 * encode request (request + 0xa0), and the word at request + 0x08 counts its encodes: 1 at the first
 * one, one more at each repeat, in both routines that start the encoder
 * (../xp4/tests/test_encode_attempts.py, on the X-Processor 4 bodies it lists). */
static inline int FM_StillJpeg_firstAttempt(const unsigned int *descriptor)
{
    return descriptor[(0x08 - 0xa0) / 4] == 1u;
}

/* Register from FM_BootSettings. The stage must stay valid, and either function may be null.
 * Registering the same stage again is harmless. 0 when the fixed table is full. */
int FM_StillJpeg_registerStage(const struct FM_StillJpegStage *stage, int priority);

#endif
