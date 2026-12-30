#ifndef FM_STOCK_PICTURE_ASPECT_FACTS_H
#define FM_STOCK_PICTURE_ASPECT_FACTS_H

/* 1 where a body's part takes a proportion while the camera runs (fm_stock_picture_aspect.h). */
#define FM_STOCK_ASPECT_SET 0
/* The most proportions stock's menus have room to list. */
#define FM_STOCK_ASPECT_CHOICES 0
/* 1 where a value has room for a format's name beside its proportion. */
#define FM_STOCK_ASPECT_NAMED 0
/* 1 where a row for the proportion goes under IMAGE SIZE in stock's own list. */
#define FM_STOCK_ASPECT_ROW_AFTER_SIZE 0
/* 1 where a saved 16:9 or 1:1 is moved into stock's setting when it is read. */
#define FM_STOCK_ASPECT_MOVES_SAVED 0
/* 1 where the selection is a place in the build's preset table, bound to stock through
 * FM_AspectChoice_join: stock may list proportions itself, and a choice there is the selection too. */
#define FM_STOCK_ASPECT_LISTED 0
/* 1 where a still is cropped to the selection, 0 where stock takes the proportion itself. */
#define FM_STOCK_ASPECT_CROPPED 1

#endif
