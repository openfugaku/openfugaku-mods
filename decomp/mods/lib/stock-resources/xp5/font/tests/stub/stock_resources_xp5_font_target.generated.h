/* Host stand-in for the body's located values: the check's own engine. The
 * routines have the exact types the part calls them by. */
#include <stdint.h>
struct configuration;
struct text_size;
struct raster_request;
extern volatile uint8_t check_ready;
extern void *volatile check_handle;
extern volatile int32_t check_class;
extern volatile uint8_t check_colors[12];
int check_option(void *handle, uint32_t key);
int check_configure(const struct configuration *configuration);
int check_size(const uint16_t *text, struct text_size *size);
int check_raster(const uint16_t *text, struct raster_request *request, uint64_t unused);
#define STOCK_RESOURCES_XP5_FONT_UILIB_TEXT_READY ((uintptr_t)&check_ready)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_HANDLE ((uintptr_t)&check_handle)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_CLASS ((uintptr_t)&check_class)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_COLORS ((uintptr_t)check_colors)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_OPTION_GET ((uintptr_t)check_option)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_CONFIGURE ((uintptr_t)check_configure)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_TEXT_SIZE ((uintptr_t)check_size)
#define STOCK_RESOURCES_XP5_FONT_STOCK_FONT_RASTER ((uintptr_t)check_raster)
