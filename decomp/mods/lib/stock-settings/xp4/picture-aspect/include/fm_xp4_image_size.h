#ifndef FM_XP4_IMAGE_SIZE_H
#define FM_XP4_IMAGE_SIZE_H

/* Stock numbers that differ between bodies. The defaults are the X-T3 5.11's; a body whose
 * numbers differ sets them in its target header (decomp/mods/targets/TARGET.h, force-included).
 * IMAGE SIZE (UI_SETP_PIXEL): its property, and the key of the stock pixel table row of a size
 * (0 L, 1 M, 2 S, 3 the 1.25x size) at a native aspect (1 3:2, 2 16:9, 3 1:1): L, M and S at
 * size * XP4_IMAGE_SIZE_KEY_STEP + aspect, the 1.25x size at XP4_IMAGE_SIZE_KEY_LARGE + aspect (the
 * X-T3's table 0x13c7950: 4, aspect 0 unused, and 11). INPUT eAspect's offset from INPUT
 * eRecordMode. image-size-xt3/tests/test_stock_choice_filters.py reads these numbers. */
#ifndef XP4_IMAGE_SIZE_PROPERTY
#define XP4_IMAGE_SIZE_PROPERTY 0x2d5u
#endif
#ifndef XP4_IMAGE_SIZE_KEY_STEP
#define XP4_IMAGE_SIZE_KEY_STEP 4u
#define XP4_IMAGE_SIZE_KEY_LARGE 11u
#endif
#define XP4_IMAGE_SIZE_KEY(size, aspect) \
    ((size) < 3u ? (size) * XP4_IMAGE_SIZE_KEY_STEP + (aspect) : XP4_IMAGE_SIZE_KEY_LARGE + (aspect))
#ifndef XP4_INPUT_ASPECT_OFFSET
#define XP4_INPUT_ASPECT_OFFSET 0x6au
#endif

#endif
