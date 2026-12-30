/* A three-level position block and one saved copy for the host check. */
#include <stdint.h>
enum { COPIES = 2, BLOCK_BYTES = 0x130 };
extern unsigned char position_blocks[COPIES][BLOCK_BYTES];
#define MENU_XP5_REGISTRY_MENU_POSITION_BLOCKS_COUNT 2u
__attribute__((unused)) static const uintptr_t MENU_XP5_REGISTRY_MENU_POSITION_BLOCKS[] = {
    (uintptr_t)position_blocks[0], (uintptr_t)position_blocks[1]};
/* The X-H2S keeps the depth at an address that is not a pointer's, so a gap follows. */
#ifdef POSITION_DEPTH_UNALIGNED
#define MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET 0xfc
#else
#define MENU_XP5_REGISTRY_MENU_POSITION_DEPTH_OFFSET 0x100
#endif
#define POSITION_PAGES 0x108
#define MENU_XP5_REGISTRY_MENU_POSITION_OPEN_OFFSET 0x120
