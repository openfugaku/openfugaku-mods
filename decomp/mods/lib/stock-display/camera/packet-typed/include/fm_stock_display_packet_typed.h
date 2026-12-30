/* X70 1.10 family stock canvas packet: 92 bytes, type word first,
 * resource id +4 (ui_presets.h verified view). */
#ifndef FM_STOCK_DISPLAY_PACKET_TYPED_H
#define FM_STOCK_DISPLAY_PACKET_TYPED_H
#define FM_STOCK_DISPLAY_PACKET_BYTES 0x5c
#define FM_STOCK_DISPLAY_PACKET_TYPE_WORD 1
#define FM_STOCK_DISPLAY_PACKET_ID 4
#define FM_STOCK_DISPLAY_PACKET_STYLE 12
/* Box left and top halfwords (signed). */
#define FM_STOCK_DISPLAY_PACKET_POSITION 0x10
/* Box width and height halfwords. */
#define FM_STOCK_DISPLAY_PACKET_SIZE 0x18
#endif
