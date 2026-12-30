#ifndef FM_LUT_JOURNAL_H
#define FM_LUT_JOURNAL_H

#define FM_LUT_CONVERT_JOURNAL_V1 "FUJIMOD LUT PREPARE 1\n"
#define FM_LUT_CONVERT_JOURNAL "FUJIMOD LUT PREPARE 2\n"
/* Keep room for twelve PC-prepared stems with all six output files. */
#define FM_LUT_CATALOG_FILE_LIMIT 72
#define FM_LUT_JOURNAL_V1_FILES 4
#define FM_LUT_JOURNAL_FILES 6
/* One active journal can add a marker, all temporary files, and all finals. */
#define FM_LUT_JOURNAL_SLOTS (2 * FM_LUT_JOURNAL_FILES + 1)
#define FM_LUT_JOURNAL_EXT "LCJ"
#define FM_LUT_JOURNAL_FINAL_SUFFIXES {"LUT", "LU4", "JS4", "JSN", "LVN", "LV4"}
#define FM_LUT_JOURNAL_TEMP_SUFFIXES {"LT0", "LT1", "LT2", "LT3", "LT4", "LT5"}

/* Pause the scanner while a converter owns the directory. Resume with a
 * menu-open refresh after both bases have committed. */
void FM_LutScan_conversionBegin(void);
void FM_LutScan_conversionEnd(int committed);

#endif
