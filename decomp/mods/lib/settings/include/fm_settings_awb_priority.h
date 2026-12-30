#ifndef FM_SETTINGS_AWB_PRIORITY_H
#define FM_SETTINGS_AWB_PRIORITY_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;
bool FM_AwbPriorityDecode(const char *text, size_t length, int *mode);
int FM_AwbPriorityEncode(int mode, struct x70_json_writer *writer);

#endif
