#ifndef FM_XPP_FOCAL_TEXT_FIELDS_H
#define FM_XPP_FOCAL_TEXT_FIELDS_H

struct menu_table;

/* 1 when `table` is one of the stock keyboard tables Focal edits itself. */
int FM_XppFocal_textField(const struct menu_table *table);

/* Opens the keyboard over the page on `table`'s string property, pre-filled
 * with the stored text; 1 when it opened, 0 when the field is not one Focal
 * edits or the keyboard could not open (the row then stays stock's). */
int FM_XppFocal_textFieldOpen(const struct menu_table *table);

#endif
