#ifndef FM_VECTOR_ATLAS_COPY_H
#define FM_VECTOR_ATLAS_COPY_H

/* EXR II's gles_copy_framebuffer_to_texture can send whole 8x8 tiles to
 * the GPU. A single partial tile sends the entire rectangle to the CPU.
 * Split only large cells, keeping each edge inside its own padded cell
 * so a shared atlas never overwrites an earlier icon. */
static inline void copy_atlas_cell(unsigned int x, unsigned int y,
    unsigned int width, unsigned int height,
    void (*copy)(unsigned int, unsigned int, unsigned int, unsigned int))
{
    if (width < 128 || height < 128) {
        copy(x, y, width, height);
        return;
    }
    unsigned int left = (x + 7u) & ~7u, right = (x + width) & ~7u;
    unsigned int bottom = (y + 7u) & ~7u, top = (y + height) & ~7u;
    copy(left, bottom, right - left, top - bottom);
    if (bottom > y) copy(x, y, width, bottom - y);
    if (top < y + height) copy(x, top, width, y + height - top);
    if (left > x) copy(x, bottom, left - x, top - bottom);
    if (right < x + width) copy(right, bottom, x + width - right, top - bottom);
}

#endif
