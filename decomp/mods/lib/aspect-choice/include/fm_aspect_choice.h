#ifndef FM_ASPECT_CHOICE_H
#define FM_ASPECT_CHOICE_H

/* The proportion ASPECT RATIO selects. The selection is saved with the shape features' values
 * (shape_aspect.h); a body whose stock setting has the proportion too keeps the two together.
 * These run on the UI task. */
#include "shape_aspect.h"
#include "fm_stock_picture_aspect.h"
#include <target/fm_stock_picture_aspect_facts.h>

#include <stdbool.h>

/* 1 where the proportion is chosen in the menus, 0 where the build chooses it. */
#define FM_ASPECT_CHOICE_MENU FM_STOCK_ASPECT_SET
/* 1 where the list is the editable catalog, 0 where stock's menus have room for presets only. */
#define FM_ASPECT_CHOICE_EDITABLE (FM_STOCK_ASPECT_CHOICES >= 19)

/* The proportions offered now, in the order the menu lists them. */
unsigned int FM_AspectChoice_count(void);
image_aspect_ratio_t FM_AspectChoice_at(unsigned int index);
/* A preset's place in the build's preset table, or -1 for a custom proportion. */
int FM_AspectChoice_preset(unsigned int index);
void FM_AspectChoice_label(unsigned int index, char text[SHAPE_ASPECT_RATIO_LABEL_SIZE]);

/* What a still is taken at now, and its place in the list, or -1 while it is not offered. */
image_aspect_ratio_t FM_AspectChoice_current(void);
int FM_AspectChoice_currentIndex(void);

/* Whether the camera can take a proportion now, and whether there is any to choose. */
bool FM_AspectChoice_available(image_aspect_ratio_t ratio);
bool FM_AspectChoice_offered(void);
/* Selects it: the camera is set for it and the selection is saved. */
bool FM_AspectChoice_select(image_aspect_ratio_t ratio);
/* The catalog changed (shape_aspect_ratio_enable, _edit, _delete). `previous` is what a still
 * was taken at before; the selection moves off it when it is no longer offered. */
void FM_AspectChoice_catalogEdited(image_aspect_ratio_t previous);

#if FM_STOCK_ASPECT_LISTED
/* `saved` holds the selection's place in the build's preset table, and `hidden` says whether the
 * feature is hidden, when stock keeps to itself. */
void FM_AspectChoice_join(volatile int *saved, bool (*hidden)(void));
/* The custom proportion as two sides in hundredths: whether they can be taken, and taking them
 * as the selection. */
bool FM_AspectChoice_canEditCustom(const uint16_t sides[2]);
bool FM_AspectChoice_editCustom(const uint16_t sides[2]);
#endif

#endif
