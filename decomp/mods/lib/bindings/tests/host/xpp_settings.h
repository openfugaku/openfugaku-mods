/* Host stand-in for lib/xpp-settings: the section descriptor and the two registration macros, no linker sections. */
#ifndef TEST_XP4_XPP_SETTINGS_H
#define TEST_XP4_XPP_SETTINGS_H

struct x70_json_writer;
struct x70_settings_file {
    const char *section;
    int (*decode)(const char *, int);
    int (*encode)(struct x70_json_writer *);
};

struct FM_NativeSettingsTicket;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket);

#define X70_SETTINGS_SECTION(path, read, write, bytes, capacity, notify) \
    {.section = (path), .decode = (read), .encode = (write)}
#define XPP_SETTINGS_FILE(file) \
    static struct x70_settings_file *const test_settings_entry_##file \
        __attribute__((used)) = &(file)

#endif
