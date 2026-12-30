#ifndef FM_PREVIEW_RETRY_H
#define FM_PREVIEW_RETRY_H

/* The 16-entry history starts at one. Keep the extended stock sequence
 * when there is no table override. With the override, jump past the
 * normal tenth scale (~647) on the last two attempts. Zero means leave
 * stock's scale and history alone. */
enum { FM_PREVIEW_EXTENDED_ATTEMPTS = 15 };

static inline int FM_PreviewRetryScale(int *attempts, unsigned int index, int scale)
{
    if (*attempts != FM_PREVIEW_EXTENDED_ATTEMPTS)
        return 0;
    if (index == 9)
        return scale < 1536 ? 1536 : scale;
    if (index == 10) {
        *attempts = 10;
        return scale < 4096 ? 4096 : scale;
    }
    return 0;
}

#endif
