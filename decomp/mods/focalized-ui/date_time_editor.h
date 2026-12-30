/* The DATE/TIME value editor, shared by every body: its fields, their ranges and text. The body's
 * clock and date-format setting are the one Focalized_DateTimeClock it links. */
#ifndef FOCALIZED_DATE_TIME_EDITOR_H
#define FOCALIZED_DATE_TIME_EDITOR_H

#include "focal_editor.h"

struct Focalized_DateTime {
    unsigned short year;
    unsigned char month, day, hour, minute; /* hour 0..23 */
};

struct Focalized_DateTimeClock {
    unsigned int format_count;
    /* The stock date format held now and its setting; keys are 0..format_count - 1. */
    int (*format_get)(void);
    void (*format_set)(int key);
    /* The stock caption of a format ("YY.MM.DD"): its first letter says which date part comes
     * first and its first other character separates the parts. 0 when the key has none. */
    int (*format_label)(int key, char *out, unsigned int capacity);
    void (*read)(struct Focalized_DateTime *now);
    void (*write)(const struct Focalized_DateTime *then);
    /* A body whose DATE/TIME chooses between 24 hours and AM/PM; null on one that has AM/PM alone. */
    int (*hours_24_get)(void);
    void (*hours_24_set)(int on);
    /* 1: the date format is the first field, as on a body whose stock page starts with it. */
    unsigned char format_first;
};

/* The body's clock, defined next to its other stock maps. */
extern const struct Focalized_DateTimeClock Focalized_dateTimeClock;
/* The fields of the editor, in the order the date format shows them. */
extern const struct Focal_Editor Focalized_Editor_dateTime;

#endif
