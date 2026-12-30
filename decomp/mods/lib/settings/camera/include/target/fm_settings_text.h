/* Where the text of SETTINGS.JSN (an SD card read's destination) and the documents' write source live. A body whose
 * data region is short selects a part with its own copy of this header (settings/xpp/late-files). */
#ifndef FM_SETTINGS_TEXT_TARGET_H
#define FM_SETTINGS_TEXT_TARGET_H
#define FM_SETTINGS_TEXT_BUFFER X70_SHARED_READ
#define FM_SETTINGS_OUTPUT_BUFFER X70_SHARED
#endif
