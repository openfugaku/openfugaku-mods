#ifndef FOCALIZED_MENU_ROWS_H
#define FOCALIZED_MENU_ROWS_H

/* Menu rows prepared for drawing (struct Focal_Row) from menu items read on
 * demand.
 * Preparing runs stock's setting lookups, so it happens while a row's cell
 * lays out, not ahead of time. */

#include "focal_list_page.h"
#include "menu_model.h"
#include <stdint.h>

struct fujimod_action;
struct Focal_Grid;
struct Focalized_LiveSlider;
struct Focal_SliderContent;

/* Copy `text` (or "" for null), truncated to fit. */
void Focalized_menuTextSet(struct Focal_Text *out, const char *text);
void Focalized_menuTextAppend(struct Focal_Text *out, const char *text);
void Focalized_menuTextInteger(struct Focal_Text *out, int value);
/* Icon `icon` (in Focalized_MenuItem.icon_resource's form) as the row's
 * leading icon; 0 clears it. */
void Focalized_menuRowIcon(struct Focal_Row *row, unsigned int icon);
/* Whether `code` is a native icon glyph the menu font draws, rather than a
 * caption or artwork id. */
int Focalized_menuIconGlyph(unsigned int code);
/* An option's caption and its `icon` (0 for none): a caption whose leading
 * stock icon the row also draws in its icon column keeps it once. */
void Focalized_menuOptionLabel(struct Focal_Row *row, const char *caption,
                               unsigned int icon);
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* Defined by a body whose glyph atlas draws stock's own icons: the text that draws `artwork` as a
 * row's value, 1 when written (MenuRows.c holds the default, which writes none). */
int Focalized_menuArtworkText(unsigned int artwork, char *out, unsigned int capacity);
#endif
/* The row's label and its stock caption's leading icon or declared icon. */
void Focalized_menuRowLabel(struct Focal_Row *row, const struct Focalized_MenuItem *item);
/* An option's artwork as the row's value icon or vector, when it has one. */
void Focalized_menuOptionArtwork(struct Focal_Row *row, const struct fujimod_action *action,
                               unsigned int key);
/* Option `key` of `item`'s choice as its popup row draws it: the caption,
 * or the artwork alone, and `icon`, the menu source's icon beside it. */
void Focalized_menuOptionRow(struct Focal_Row *row, const struct Focalized_MenuItem *item,
                           unsigned int key, unsigned int icon);

/* What a declared slider shows at `level`: its title and icon, the level
 * as a signed offset from its center, and its legend. */
void Focalized_menuSliderContent(struct Focal_SliderContent *out,
                               const struct Focalized_LiveSlider *slider, int level);
#endif

