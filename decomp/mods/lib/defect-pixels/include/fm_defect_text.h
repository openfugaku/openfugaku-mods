#ifndef FM_DEFECT_TEXT_H
#define FM_DEFECT_TEXT_H

#include "fm_development_defects.h"

/* A list of defect pixels as text: one "x y" pair of decimal RAF sample
 * coordinates per line; blank lines and lines starting with '#' are ignored;
 * CR LF, tabs and a UTF-8 byte order mark are allowed. Any other text rejects
 * the whole list. Coordinates outside the area are skipped and counted. */
enum FM_DefectTextStatus {
    FM_DEFECT_TEXT_OK = 0,
    FM_DEFECT_TEXT_EMPTY = 1,       /* no usable entry: nothing to do */
    FM_DEFECT_TEXT_SYNTAX = -1,     /* a line is not "x y" */
    FM_DEFECT_TEXT_TOO_MANY = -2,   /* over area.most lines, or a strip over its limit */
};

struct FM_DefectReport {
    int status;                     /* enum FM_DefectTextStatus or FM_DefectStatus */
    int lines;                      /* lines read, comments included */
    int error_line;                 /* first rejected line (1-based), 0 if none */
    int entries;                    /* coordinate lines accepted (before dedupe) */
    int out_of_range;               /* coordinate lines skipped as outside the area */
    int duplicates;
    int unique;                     /* distinct pixels */
    struct FM_DefectCounts counts;
};

/* Parse into keys (area.most entries); returns the status, also in report.
 * keys may be the text itself (4-byte aligned): a coordinate line takes at
 * least 4 bytes, so key n is written below the start of the next line. */
int FM_DefectText_parse(const char *text, int length, struct FM_DefectArea area, unsigned int *keys,
                        struct FM_DefectReport *report);
/* Sort ascending (in place, no recursion) and drop repeats; returns the count. */
int FM_DefectText_sortUnique(unsigned int *keys, int count);

/* Repair stills at the list's pixels, or not; the list stays. Any task. */
void FM_DefectText_repair(bool on);
/* Repair at none of them until the next list. False while a still uses the
 * list; ask again before the next one. */
bool FM_DefectText_withdraw(void);
/* The whole way for text already read (4-byte aligned), which is consumed:
 * stills are repaired at its pixels from here on. Call it after
 * FM_DefectText_withdraw answered true. */
int FM_DefectText_use(char *text, int length, struct FM_DefectReport *report);

#endif
