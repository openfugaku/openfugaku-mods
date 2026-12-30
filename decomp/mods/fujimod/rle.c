/* Immutable five-byte runs, decoded only inside stock's synchronous upload.
 * See DESIGN.md for ownership and the raster workspace lifetime. */
void fujimod_decode_rle(unsigned int *pixels, unsigned int width,
                        unsigned int height, const void *data)
{
    const unsigned char *run = data;
    unsigned int remaining = width * height;
    while (remaining) {
        unsigned int count = *run++;
        unsigned int pixel = (unsigned int)run[0] | (unsigned int)run[1] << 8 |
                             (unsigned int)run[2] << 16 | (unsigned int)run[3] << 24;
        run += 4;
        /* Generator guarantees positive runs totaling exactly width*height. */
        if (!count || count > remaining) return;
        remaining -= count;
        while (count--) *pixels++ = pixel;
    }
}
