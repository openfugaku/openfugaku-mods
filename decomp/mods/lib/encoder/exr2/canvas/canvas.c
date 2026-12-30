#include "x70mod.h"
#include "../../include/fm_jpeg_canvas.h"

X70_SHARED static unsigned int composed_width, composed_height;

void FM_StillJpeg_noteCanvas(unsigned int width, unsigned int height)
{
    composed_width = width;
    composed_height = height;
}

int FM_StillJpeg_matchesCanvas(unsigned int width, unsigned int height)
{
    return width == composed_width && height == composed_height;
}
