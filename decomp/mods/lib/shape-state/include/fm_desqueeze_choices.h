#ifndef FM_DESQUEEZE_CHOICES_H
#define FM_DESQUEEZE_CHOICES_H

/* Caption, X-T20 caption, setting value, saved option name. */
#define FM_DESQUEEZE_CHOICES(X) \
    X("OFF",   "OFF",   0,   "off") \
    X("1.25X", "1.25x", 125, "1.25x") \
    X("1.33X", "1.33x", 133, "1.33x") \
    X("1.50X", "1.50x", 150, "1.5x") \
    X("1.60X", "1.60x", 160, "1.6x") \
    X("1.80X", "1.80x", 180, "1.8x") \
    X("2.00X", "2.00x", 200, "2x")

/* Anamorphic factor in hundredths, with zero for OFF. */
#define FM_DESQUEEZE_RATIO(caption, native_caption, value, name) value,

#define FM_DESQUEEZE_COUNT_ONE(caption, native_caption, value, name) + 1
enum { FM_DESQUEEZE_COUNT = 0 FM_DESQUEEZE_CHOICES(FM_DESQUEEZE_COUNT_ONE) };
#undef FM_DESQUEEZE_COUNT_ONE

#endif
