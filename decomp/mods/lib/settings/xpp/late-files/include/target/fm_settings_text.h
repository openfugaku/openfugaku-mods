/* The text of SETTINGS.JSN and the documents' write source link with the other JSON files' buffers. Nothing touches
 * them before the settings start: lib/bulk-zero clears the bulk region earlier in the same hook call. */
#ifndef FM_SETTINGS_TEXT_TARGET_H
#define FM_SETTINGS_TEXT_TARGET_H
#include "fm_json_files.h"
#define FM_SETTINGS_TEXT_BUFFER X70_JSON_FILE_BUFFER(settings_text)
#define FM_SETTINGS_OUTPUT_BUFFER X70_JSON_FILE_BUFFER(settings_output)
#endif
