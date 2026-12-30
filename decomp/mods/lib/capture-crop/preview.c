#include "fm_crop_preview.h"

unsigned int FM_crop_margin_bytes(struct FM_crop_preview_plane p)
{
    struct FM_crop_rect r = p.active;
    if (!p.pixels || p.width > 16384 || p.height > 16384 ||
        ((p.width | r.left | r.width) & 1u) || !r.width || !r.height ||
        r.width > p.width || r.height > p.height ||
        r.left > p.width - r.width || r.top > p.height - r.height)
        return 0;
    return (p.width * p.height - r.width * r.height) * 2;
}

/* Walk only the margins. The inner loop skips the visible span in one step. */
static void transfer(struct FM_crop_preview_plane p, uint32_t *save, const uint32_t *restore)
{
    const struct FM_crop_rect r = p.active;
    unsigned int x, y;
    for (y = 0; y < p.height; ++y) {
        volatile uint32_t *row = p.pixels + y * (p.width / 2);
        unsigned int skip = y - r.top < r.height ? r.left : p.width;
        for (x = 0; x < p.width;) {
            if (x == skip) {
                x += r.width;
                continue;
            }
            if (restore) {
                row[x / 2] = *restore++;
            } else {
                if (save)
                    *save++ = row[x / 2];
                row[x / 2] = 0x80800000u;
            }
            x += 2;
        }
    }
}

void FM_crop_clear_margins(struct FM_crop_preview_plane p)
{
    if (FM_crop_margin_bytes(p))
        transfer(p, 0, 0);
}

int FM_crop_mask_margins(struct FM_crop_preview_plane p, uint32_t *saved, unsigned int bytes)
{
    unsigned int needed = FM_crop_margin_bytes(p);
    if (!saved || !needed || needed > bytes)
        return 0;
    transfer(p, saved, 0);
    return 1;
}

void FM_crop_restore_margins(struct FM_crop_preview_plane p, const uint32_t *saved)
{
    if (saved && FM_crop_margin_bytes(p))
        transfer(p, 0, saved);
}
