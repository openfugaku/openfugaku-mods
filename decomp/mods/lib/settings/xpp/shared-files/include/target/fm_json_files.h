/* The buffers that hold one JSON file of the SD card: each is filled and read within one parse, so a body whose data
 * region is short keeps them in its bulk region, which stock may reuse in between (x70mod.h X70_DATA_REGION_BULK). */
#ifndef FM_JSON_FILES_TARGET_H
#define FM_JSON_FILES_TARGET_H
#define X70_JSON_FILE_BUFFER(name) __attribute__((section(".x70mod.data_region_bulk.json_file_" #name)))
#define X70_JSON_SCRATCH(name)
#endif
