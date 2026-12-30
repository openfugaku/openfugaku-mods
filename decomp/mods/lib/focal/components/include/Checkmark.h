#ifndef FOCAL_CHECKMARK_H
#define FOCAL_CHECKMARK_H

#include "clay.h"

struct Focal_Theme;

enum Focal_CheckmarkTone {
    FOCAL_CHECKMARK_ACCENT,
    FOCAL_CHECKMARK_CONTRAST,
};

struct Focal_CheckmarkStyle {
    unsigned int size;
    Clay_Color color;
};

struct Focal_CheckmarkProps {
    unsigned int text_size;
    unsigned char accent;
    enum Focal_CheckmarkTone tone;
};

struct Focal_CheckmarkStyle Focal_Checkmark_style(
    const struct Focal_Theme *theme, unsigned int text_size,
    unsigned char accent, enum Focal_CheckmarkTone tone);
void Focal_Checkmark(struct Focal_CheckmarkProps props);
#define FOCAL_CHECKMARK(...) Focal_Checkmark((struct Focal_CheckmarkProps){__VA_ARGS__})

#endif
