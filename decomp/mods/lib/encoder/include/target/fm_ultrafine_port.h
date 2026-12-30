/* A provider of ULTRAFINE and the rows that show it in stock's own IMAGE
 * QUALITY lists (lib/menu-shooting/quality). */
#ifndef FM_ULTRAFINE_PORT_H
#define FM_ULTRAFINE_PORT_H

/* Menu keys of the added qualities, past the key stock keeps for the
 * aggregate availability query (5; the X-S10's keys start at 1, and it is 7).
 * A body with other keys names the first in its target facts. */
#ifdef XPP_QUALITY_EXTRA_KEY
#define FM_ULTRAFINE_KEY ((unsigned int)XPP_QUALITY_EXTRA_KEY)
#else
#define FM_ULTRAFINE_KEY 6u
#endif
#define FM_ULTRAFINE_RAW_KEY (FM_ULTRAFINE_KEY + 1u)

/* Whole-file ceiling and per-frame reservation: the supplied X70 RAF size. */
#define JPEG_ULTRA_FINE_FILE_BYTES 33786368u

/* The rows follow the offer (EXR II). */
void FM_UltrafineRows_show(int offered);
/* The key last chosen, for the walkthroughs' picker record. */
extern volatile unsigned int jpeg_max_value;

#endif
