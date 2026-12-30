#ifndef FM_LUT_CONVERT_TABLES_H
#define FM_LUT_CONVERT_TABLES_H

#include <stdint.h>

/* The camera model's large sample tables. Only a running conversion reads
 * them, so they are the library's extension (extension/tables.c) and not
 * resident. A base without channel interaction tables has null pointers. */
struct FM_LutConvertTables {
    const int16_t (*scene_to_address[2])[3];    /* by base */
    const int16_t (*address_to_scene[2])[3];
    const uint32_t (*train_tint)[3];
    const uint16_t (*score_tint)[3];
};

#endif
