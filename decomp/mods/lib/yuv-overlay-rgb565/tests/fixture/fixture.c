#include "x70_yuv_overlay_rgb565.h"

#define WIDTH 64u
#define HEIGHT 48u

__attribute__((section(".text.x70mod_runtime")))
void yuv_overlay_fixture(unsigned short *destination, const unsigned char *video)
{
    x70_yuv_overlay_rgb565(destination, video, WIDTH * 2, 0, 0, WIDTH, HEIGHT, 0);
}
