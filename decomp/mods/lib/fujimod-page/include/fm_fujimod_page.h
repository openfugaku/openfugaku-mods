#ifndef FM_FUJIMOD_PAGE_H
#define FM_FUJIMOD_PAGE_H

#include <stdint.h>

/* The two permanent UTF-16 captions are the title and the read-only row. Where the body's
 * dynamic text range holds one ID, the title is published alone and is also the row. */
int FM_FujimodPage_attachPublished(uint32_t title, uint32_t caption);
int FM_FujimodPage_attach(const uint16_t *const *captions);

#endif
