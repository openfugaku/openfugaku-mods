#include "x70_af_inputs.h"

extern int descriptor(int) __asm__("profile_get_descriptor_word0");
extern unsigned int remap(int, unsigned int) __asm__("operation_remap_mode_index");

unsigned int x70_af_meter_bucket(int item, unsigned int bucket)
{
    return remap(descriptor(item), bucket);
}
