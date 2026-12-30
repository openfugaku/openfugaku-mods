#ifndef FOCAL_BACK_BUTTON_H
#define FOCAL_BACK_BUTTON_H

#include "clay.h"

struct Focal_Theme;

struct Focal_BackButtonProps {
    void (*on_back)(void *context);
    void *context;
    int16_t z_index;
};
void Focal_BackButton(struct Focal_BackButtonProps props);
#define FOCAL_BACK_BUTTON(...) Focal_BackButton((struct Focal_BackButtonProps){__VA_ARGS__})
void Focal_BackButton_chevron(void);

#endif
