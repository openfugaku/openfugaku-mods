/* Host-check stand-in for the generated target header: the xe5-112 exposure
 * needle, with the check's own position reader and deviation block in place
 * of stock's. Numbers are written as the generator writes them (unsigned
 * hexadecimal), so a signed comparison that the generated header would turn
 * unsigned fails here too. */
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_KIND 0x0000000du
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDTH 0x0000003cu
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_HEIGHT 0x000000dcu
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_CENTER 0xff000697u
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_REACH 0x00000009u
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDE_CENTER 0xff00067eu
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDE_REACH 0x0000000fu
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_OFF_SCALE 0xff00066eu
#include <stdint.h>
uint32_t check_needle_position(void);
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_POSITION ((uintptr_t)check_needle_position)
extern int8_t *check_deviation_block;
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_DEVIATION_BASE ((uintptr_t)&check_deviation_block)
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_DEVIATION_OFFSET 0x00001676u
#define STOCK_DISPLAY_XP5_REPLACE_STOCK_CLASSIC_DISPLAY_COLOR 0x00ff1400u
