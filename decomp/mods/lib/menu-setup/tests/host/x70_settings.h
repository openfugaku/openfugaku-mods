#include "x70_json.h"
struct x70_settings_file {
    int (*decode)(const char *, int);
    int (*encode)(struct x70_json_writer *);
};
#define X70_SETTINGS_SECTION(path, read, write, bytes, capacity, notify) {read, write}
int x70_settings_register(struct x70_settings_file *, int);
void FM_NativeSettingsRequestSave(struct x70_settings_file *, void *);
