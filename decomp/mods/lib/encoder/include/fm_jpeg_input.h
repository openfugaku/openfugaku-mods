#ifndef FM_JPEG_INPUT_H
#define FM_JPEG_INPUT_H

/* The stock JPEG header has been built when jpeg_encoder_program is entered.
 * `input` preserves that call's descriptor even when an earlier callback
 * changes the live descriptor for the encoder. */
struct FM_StillJpegDescriptor {
    unsigned int pitch, x, y, width, height, source, destination;
};

struct FM_StillJpegCall {
    struct FM_StillJpegDescriptor *descriptor;
    struct FM_StillJpegDescriptor input;
};

typedef void (*FM_StillJpegCallback)(struct FM_StillJpegCall *call);

/* Register at boot before REC can encode a still. Re-registering the same
 * callback is harmless; lower priorities run first, and equal priorities keep
 * registration order. Zero means the fixed callback table is full. */
int FM_StillJpeg_registerInput(FM_StillJpegCallback callback, unsigned int priority);

#endif
