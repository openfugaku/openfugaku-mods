#ifndef FOCALIZED_MENU_LABELS_H
#define FOCALIZED_MENU_LABELS_H

#include <stdint.h>

/* Written per body: the horizontal scale, in percent, at which stock draws
 * the label of text resource `resource` so that it fits its row; 0 for the
 * full width, and for a body that scales none. */
unsigned char Focalized_menuLabelWidth(uint32_t resource);

#endif
