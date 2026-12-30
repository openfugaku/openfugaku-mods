/* The buffers that hold one JSON file or parse one document of the SD card: first used after late start, so a body whose data
 * region is short keeps them in its retained bulk region (x70mod.h X70_DATA_REGION_LATE). */
#ifndef FM_JSON_FILES_TARGET_H
#define FM_JSON_FILES_TARGET_H
#define X70_JSON_FILE_BUFFER(name) __attribute__((section(".x70mod.data_region_late.json_file_" #name)))
#define FM_JSON_FILE_TEXT(name) X70_JSON_FILE_BUFFER(name)
#define X70_JSON_SCRATCH(name) X70_JSON_FILE_BUFFER(name)
#endif
