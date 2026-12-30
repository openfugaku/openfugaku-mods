/* Host stand-in for the body's located values: the check's own texts. */
#include <stdint.h>
extern unsigned char check_ready;
const uint16_t *check_utf16(uint64_t id, uint32_t line);
int check_lines(uint64_t id);
#define STOCK_RESOURCES_XP5_UILIB_TEXT_READY ((uintptr_t)&check_ready)
#define STOCK_RESOURCES_XP5_UILIB_TEXT_UTF16 ((uintptr_t)check_utf16)
#define STOCK_RESOURCES_XP5_UILIB_TEXT_LINES ((uintptr_t)check_lines)
#define STOCK_RESOURCES_XP5_UILIB_TEXT_LAST 9
