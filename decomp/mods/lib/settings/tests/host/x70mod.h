/* Host build of the settings persistence fixture. */
#include "../../../../include/fm_mod_declarations.h"
#ifndef X70_DATA_REGION_PERSIST
#define X70_DATA_REGION_PERSIST(name)
#endif
#ifndef X70_DATA_REGION_LATE
#define X70_DATA_REGION_LATE(name) __attribute__((section(".x70mod.data_region_late." #name)))
#endif
