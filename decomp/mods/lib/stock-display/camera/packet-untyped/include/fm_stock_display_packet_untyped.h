/* X30 1.03 stock canvas packet (overlay47 0x019eba50): 0x70 bytes with no
 * leading type word — resource id +0, kind +4, value +8; every later field
 * sits 4 bytes below its X70 offset (wrap +0x18, clip +0x24..+0x2a, cells
 * +0x2c/+0x2e, advance +0x30, attribute +0x38, colors +0x3c/+0x40/+0x44).
 * Field reads verified at 0x019ebad0..0x019ebfac. */
#ifndef FM_STOCK_DISPLAY_PACKET_UNTYPED_H
#define FM_STOCK_DISPLAY_PACKET_UNTYPED_H
#define FM_STOCK_DISPLAY_PACKET_BYTES 0x70
#define FM_STOCK_DISPLAY_PACKET_TYPE_WORD 0
#define FM_STOCK_DISPLAY_PACKET_ID 0
#define FM_STOCK_DISPLAY_PACKET_STYLE 4
/* Box left and top halfwords (signed). */
#define FM_STOCK_DISPLAY_PACKET_POSITION 0x0c
/* Box width and height halfwords. */
#define FM_STOCK_DISPLAY_PACKET_SIZE 0x14
#endif
