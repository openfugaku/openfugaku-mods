#ifndef X70_STOCK_CAPTIONS_H
#define X70_STOCK_CAPTIONS_H
/* What a choice's stock record names. */

/* Some stock tables hold the address of a C string where others hold a
 * caption id: an address between the last caption id and `limit`. A mod's text
 * resource has an address too, but its bytes are a record, not a string. */
static inline int x70_stock_caption_is_string(unsigned int resource, unsigned int last_caption,
                                              unsigned int limit, int text_resource)
{
    return resource > last_caption && resource < limit && !text_resource;
}

/* The caption stock draws for a DIGITAL TELE-CONV. choice. The choice's own
 * record holds only a placeholder: stock replaces it by the focal length for
 * the lens in use, `wide` with WIDE CONVERSION LENS on. */
static inline unsigned int x70_teleconverter_caption(unsigned int key, int wide)
{
    if (key == 1) return wide ? 0xdd3u : 0xdd5u; /* 26mm, 35mm */
    if (key == 2) return wide ? 0xdd4u : 0xdd6u; /* 38mm, 50mm */
    return 0xdd7u;                               /* OFF */
}
#endif
