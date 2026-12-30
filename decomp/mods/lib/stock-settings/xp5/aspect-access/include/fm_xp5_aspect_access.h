#ifndef FM_XP5_ASPECT_ACCESS_H
#define FM_XP5_ASPECT_ACCESS_H

#include <stdbool.h>
#include <stdint.h>

void FM_Xp5Aspect_applyStock(uint32_t code);
uint32_t FM_Xp5Aspect_activeCode(void);
/* Store the code in use in the aspect setting of the current mode. */
void FM_Xp5Aspect_storeStock(void);
bool FM_Xp5Aspect_isListCaller(uintptr_t caller);
/* In movie mode an applied code reaches the movie aspect, not the still one. */
bool FM_Xp5Aspect_isMovie(void);

/* The stock CONTRAST setting, and whether the picture is the large Classic one. */
uint64_t FM_Xp5Aspect_contrast(void);
bool FM_Xp5Aspect_largeClassicPicture(void);

bool FM_Xp5Aspect_highlightedKey(uint32_t *key);
/* Stock visible rows are one-based, relative to the scroll window. */
bool FM_Xp5Aspect_visibleKey(uint32_t visible_row, uint32_t *key);

struct FM_Xp5AspectUi {
    uint32_t size, quality, aspect, flag, bank, display, dtc;
};

bool FM_Xp5Aspect_readUi(struct FM_Xp5AspectUi *ui);
uint32_t FM_Xp5Aspect_frameCount(const struct FM_Xp5AspectUi *ui, uint32_t size, uint32_t aspect);

#endif
