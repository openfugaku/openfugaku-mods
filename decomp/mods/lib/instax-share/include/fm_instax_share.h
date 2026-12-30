#ifndef FM_INSTAX_SHARE_H
#define FM_INSTAX_SHARE_H

/* Commands the stock client does not send. */
enum {
    FM_InstaxShareCommand_BEGIN = 0x50,
    FM_InstaxShareCommand_FORMAT = 0x51,
    FM_InstaxShareCommand_DATA = 0x52,
    FM_InstaxShareCommand_END = 0x53,
    FM_InstaxShareCommand_CAPABILITY = 0x4f,
    FM_InstaxShareCommand_PRINT = 0xb0,
    FM_InstaxShareCommand_MODEL = 0xc2,
};

enum {
    FM_InstaxShareSquare_SIDE = 800,
    FM_InstaxShareSquare_RGB_BYTES = 800 * 800 * 3,
    FM_InstaxShareSquare_YCC_BYTES = 800 * 800 * 2,
    FM_InstaxShareFormat_RGB = 0x10,
    /* A request is this much longer than its payload. */
    FM_InstaxShareMessage_PAYLOAD = 12,
    FM_InstaxShareMessage_OVERHEAD = 16,
    /* The X-T4's limit for one data request, sequence number included. */
    FM_InstaxShareMessage_MAXIMUM = 0x10040,
};

/* True when a model reply names an SP-3. */
int FM_InstaxShare_isSp3(const unsigned char *reply, int size);

/* The largest data chunk of an SP-3 that takes the 800 x 800 RGB picture,
 * or 0 when the capability reply rules it out. */
int FM_InstaxShare_squareChunk(const unsigned char *reply, int size);

/* Completes the request around a payload already at message + PAYLOAD and
 * returns its length. */
int FM_InstaxShare_finishRequest(unsigned char *message, int command, unsigned int session,
                                 int password, int payload_size);

/* The twelve FORMAT payload bytes. */
void FM_InstaxShare_formatPayload(unsigned char *payload, int format, unsigned int size);

struct FM_InstaxShareCrop {
    int x, y, side;
};
/* The centered square of a picture, aligned for YCbCr 4:2:2. */
struct FM_InstaxShareCrop FM_InstaxShare_squareCrop(int width, int height);

/* Writes `size` bytes at `offset` of the picture an SP-3 receives: bottom row
 * first, each row its red, then green, then blue bytes. `pixels` is the
 * 800 x 800 picture as Y0 Y1 Cb Cr words; `turns` is the clockwise quarter
 * turns that make it upright. Bytes past the picture are zero. */
void FM_InstaxShare_squareRgb(unsigned char *destination, const unsigned int *pixels, int turns,
                              int offset, int size);

#endif
