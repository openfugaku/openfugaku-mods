#include "x70_text.h"

__attribute__((section(".text.x70mod_runtime")))
int text_probe_width(const char *ascii)
{
    return x70_text_width(ascii);
}

__attribute__((section(".text.x70mod_runtime")))
int text_probe_draw(int x, int y, const char *ascii, int fg, int bg,
                    int bg_alpha, enum x70_text_align align)
{
    return x70_text_draw(x, y, ascii, fg, bg, bg_alpha, align);
}
