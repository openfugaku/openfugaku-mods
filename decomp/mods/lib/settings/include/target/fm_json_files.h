/* Where the buffers of the SD card's JSON files live. A body whose data region is short selects a part with its own copy of this
 * header (settings/xpp/late-files). */
#ifndef FM_JSON_FILES_TARGET_H
#define FM_JSON_FILES_TARGET_H
#define X70_JSON_FILE_BUFFER(name)
#define X70_JSON_SCRATCH(name)
/* A document's text: the destination of an SD card read, so it is shared storage. */
#define FM_JSON_FILE_TEXT(name) __attribute__((section(".x70mod.shared.json_text_" #name)))
#endif
