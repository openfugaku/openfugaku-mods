#include "fm_instax_share.h"

enum { SIDE = FM_InstaxShareSquare_SIDE };

static unsigned int half(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] << 8 | bytes[1];
}

static void put_half(unsigned char *bytes, unsigned int value)
{
    bytes[0] = (unsigned char)(value >> 8);
    bytes[1] = (unsigned char)value;
}

static void put_word(unsigned char *bytes, unsigned int value)
{
    put_half(bytes, value >> 16);
    put_half(bytes + 2, value);
}

int FM_InstaxShare_isSp3(const unsigned char *reply, int size)
{
    return size >= 20 && reply[16] == 'S' && reply[17] == 'P' && reply[18] == '-' && reply[19] == '3';
}

int FM_InstaxShare_squareChunk(const unsigned char *reply, int size)
{
    if (size < 32 || half(reply + 0x10) != SIDE || half(reply + 0x12) != SIDE) return 0;
    /* One byte of format bits: an SP-3 answers 0x12 0x00 here (JPEG and RGB). */
    if (!(reply[0x1e] & FM_InstaxShareFormat_RGB)) return 0;
    const int chunk = (int)half(reply + 0x1c);
    return chunk + 4 + FM_InstaxShareMessage_OVERHEAD <= FM_InstaxShareMessage_MAXIMUM ? chunk : 0;
}

int FM_InstaxShare_finishRequest(unsigned char *message, int command, unsigned int session,
                                 int password, int payload_size)
{
    const int total = payload_size + FM_InstaxShareMessage_OVERHEAD;
    message[0] = '$';
    message[1] = (unsigned char)command;
    put_half(message + 2, (unsigned int)total);
    put_word(message + 4, session);
    put_half(message + 8, (unsigned int)password);
    put_half(message + 10, 0);
    unsigned int sum = 0;
    for (int index = 0; index < total - 4; ++index) sum += message[index];
    put_half(message + total - 4, ~sum);
    message[total - 2] = '\r';
    message[total - 1] = '\n';
    return total;
}

void FM_InstaxShare_formatPayload(unsigned char *payload, int format, unsigned int size)
{
    for (int index = 0; index < 12; ++index) payload[index] = 0;
    payload[0] = (unsigned char)format;
    put_word(payload + 2, size);
}

struct FM_InstaxShareCrop FM_InstaxShare_squareCrop(int width, int height)
{
    const int side = (width < height ? width : height) & ~3;
    return (struct FM_InstaxShareCrop){(width - side) / 2 & ~1, (height - side) / 2, side};
}

/* Stock's YCbCr conversion in 16-bit fixed point. */
static unsigned char channel_value(unsigned int pair, int second, int channel)
{
    const int y = (int)(second ? pair >> 8 & 255 : pair & 255);
    const int cb = (int)(pair >> 16 & 255) - 128;
    const int cr = (int)(pair >> 24) - 128;
    int value = y * 65536 + 32768;
    if (channel == 0) value += 91881 * cr;
    else if (channel == 1) value -= 22554 * cb + 46802 * cr;
    else value += 116130 * cb;
    value >>= 16;
    return (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value);
}

void FM_InstaxShare_squareRgb(unsigned char *destination, const unsigned int *pixels, int turns,
                              int offset, int size)
{
    while (size > 0 && offset < FM_InstaxShareSquare_RGB_BYTES) {
        const int row = SIDE - 1 - offset / (SIDE * 3);
        const int in_row = offset % (SIDE * 3);
        const int channel = in_row / SIDE;
        const int column = in_row % SIDE;
        int run = SIDE - column;
        if (run > size) run = size;
        /* Where the output pixel is in the stored picture, and the step to the
         * next one in its row. */
        int x = column, y = row, dx = 1, dy = 0;
        if (turns == 1) {
            x = row; y = SIDE - 1 - column; dx = 0; dy = -1;
        } else if (turns == 2) {
            x = SIDE - 1 - column; y = SIDE - 1 - row; dx = -1;
        } else if (turns == 3) {
            x = SIDE - 1 - row; y = column; dx = 0; dy = 1;
        }
        for (int index = 0; index < run; ++index) {
            *destination++ = channel_value(pixels[y * (SIDE / 2) + (x >> 1)], x & 1, channel);
            x += dx;
            y += dy;
        }
        offset += run;
        size -= run;
    }
    while (size-- > 0) *destination++ = 0;
}
