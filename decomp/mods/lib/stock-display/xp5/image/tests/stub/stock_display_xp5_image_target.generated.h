/* Host stand-in for the body's located values: the check's own routines. */
#include <stdint.h>
struct attributes;
void *check_create(const struct attributes *attributes, const uint32_t *pixels, const uint16_t *size,
                   uint32_t format, uint32_t flag);
void check_show(void *node, uint32_t visible);
void check_destroy(void *node);
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CREATE ((uintptr_t)check_create)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_SHOW ((uintptr_t)check_show)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_DESTROY ((uintptr_t)check_destroy)
int check_delay(uint32_t ticks);
extern volatile uint32_t check_busy;
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_BUSY_WORD ((uintptr_t)&check_busy)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_TASK_DELAY ((uintptr_t)check_delay)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CANVAS_WIDTH 640
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_CANVAS_HEIGHT 400
int check_lock(void);
int check_unlock(void);
void check_sub_data(uint32_t handle, const void *pixels, int32_t row_bytes, uint32_t format,
                    int32_t x, int32_t y, int32_t width, int32_t height);
int check_flush(void (*callback)(void));
extern volatile uint32_t check_redraw, check_update_active;
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_LOCK ((uintptr_t)check_lock)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_UNLOCK ((uintptr_t)check_unlock)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_IMAGE_HANDLE_OFFSET 0x18
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_VG_IMAGE_SUB_DATA ((uintptr_t)check_sub_data)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_REDRAW_WORD ((uintptr_t)&check_redraw)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_ACTIVE_WORD ((uintptr_t)&check_update_active)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_COMPOSE_FLUSH ((uintptr_t)check_flush)
int check_property_get(uint32_t property, void *value);
void check_mode_size(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height);
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_PROPERTY_GET ((uintptr_t)check_property_get)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OUTPUT_PROPERTY 6
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_MODE_SIZE ((uintptr_t)check_mode_size)
int check_semaphore_take(uint32_t id, int32_t ticks);
int check_semaphore_give(uint32_t id);
extern volatile uint32_t check_open_count;
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_SEMAPHORE_TAKE ((uintptr_t)check_semaphore_take)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_SEMAPHORE_GIVE ((uintptr_t)check_semaphore_give)
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE 0x33
#define STOCK_DISPLAY_XP5_IMAGE_STOCK_DISPLAY_OPEN_COUNT ((uintptr_t)&check_open_count)
