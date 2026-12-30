/* Host stand-in for the body's located values: the check's own routines. */
#include <stdint.h>
int check_lock(void);
int check_unlock(void);
int check_layer_add(uint32_t layer, void *node);
int check_layer_remove(void *node);
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LOCK ((uintptr_t)check_lock)
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_UNLOCK ((uintptr_t)check_unlock)
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LAYER_ADD ((uintptr_t)check_layer_add)
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_LAYER_REMOVE ((uintptr_t)check_layer_remove)
int check_property_get(uint32_t property, void *value);
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_PROPERTY_GET ((uintptr_t)check_property_get)
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_OUTPUT_PROPERTY 6
void check_mode_size(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height);
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_DISPLAY_MODE_SIZE ((uintptr_t)check_mode_size)
/* Offsets in the check's node (struct node's fields), not stock's. */
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_POSITION 0x40
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_PIXELS 0x48
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_SCALE 0x54
#define STOCK_DISPLAY_XP5_IMAGE_ORDER_STOCK_IMAGE_NODE_CLIP 0x5c
