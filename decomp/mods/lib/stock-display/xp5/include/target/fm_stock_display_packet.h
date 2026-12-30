/* X-Processor 5 stock widget record: the 0x68-byte record the UILIB widget
 * draw takes in x0. The draw reads +0x00..+0x66 and nothing past +0x68; the
 * type word sits at +0x18 and is not first, so this is the untyped shape in
 * the sense of FM_STOCK_DISPLAY_PACKET_TYPE_WORD, with its own offsets:
 *
 *   +0x08 u64 resource handle or text pointer, by kind
 *   +0x18 u32 kind (0x0b, 0x0d, 0x11 ASCII text, 0x12 text, 0x15..0x26 ...)
 *   +0x1c s16 x, +0x1e s16 y
 *   +0x24 u16 width, +0x26 u16 height (one word, width low)
 *
 * No style word is located, so FM_STOCK_DISPLAY_PACKET_STYLE is not defined:
 * a feature that needs it does not build for this body. */
#ifndef FM_STOCK_DISPLAY_PACKET_XP5_H
#define FM_STOCK_DISPLAY_PACKET_XP5_H
#define FM_STOCK_DISPLAY_PACKET_BYTES 0x68
#define FM_STOCK_DISPLAY_PACKET_TYPE_WORD 0
#define FM_STOCK_DISPLAY_PACKET_ID 0x08
#define FM_STOCK_DISPLAY_PACKET_KIND 0x18
#define FM_STOCK_DISPLAY_PACKET_SIZE 0x24
#endif
