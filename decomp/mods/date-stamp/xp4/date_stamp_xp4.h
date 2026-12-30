/* DATE STAMP's state on the X-Processor 4, shared by date_stamp.c (the pass, settings, custom setting) and menu.c (rows). */
#ifndef DATE_STAMP_XP4_H
#define DATE_STAMP_XP4_H

enum { DATE_STAMP_ON, DATE_STAMP_STYLE, DATE_STAMP_FORMAT, DATE_STAMP_CORNER, DATE_STAMP_FIELDS };

/* Field's menu index (a DATE_STAMP_* field). */
unsigned int date_stamp_get(unsigned int field);
/* Sets the field and requests its save; refused before the card's section is read or out of range. */
void date_stamp_set(unsigned int field, unsigned int index);
/* Number of values of the field. */
unsigned int date_stamp_count(unsigned int field);

#endif
