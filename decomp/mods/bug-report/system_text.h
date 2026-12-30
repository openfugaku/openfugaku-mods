/* The text files of an X-Processor 4 report (ui.c): manifest.json, state.json and tasks-threadx.txt.
 *
 * Everything here comes in as plain facts, so a host test checks the files without a camera
 * (tests/system_text_check.c). A fact the build or the body does not have stays unset, and the file says so
 * instead of showing an empty section or another body's value. */
#ifndef FUJIMOD_REPORT_SYSTEM_TEXT_H
#define FUJIMOD_REPORT_SYSTEM_TEXT_H

struct FM_ReportIdentity {
    const char *firmware;           /* registry id */
    const char *camera;             /* model name */
    const char *firmware_version;
    const char *mod_version;
    const char *build;              /* version and short commit, as on the report screen */
    const char *commit;             /* 40 hexadecimal digits; all zeros: the build recorded none */
    int dirty;                      /* the build's tree had uncommitted changes */
};

struct FM_ReportFile {
    const char *path;
    const void *data;
    unsigned int bytes;
    const char *unavailable;        /* why the file is not in the archive; 0: it is */
};

enum FM_ReportPicture {
    FM_REPORT_PICTURE_COMPLETE,     /* one finished frame */
    FM_REPORT_PICTURE_CHANGED,      /* the screen kept changing while it was copied: may mix two frames */
    FM_REPORT_PICTURE_NO_FRAME,     /* the rear screen has drawn nothing since the start */
    FM_REPORT_PICTURE_NO_MEMORY,
};
const char *FM_ReportPicture_text(enum FM_ReportPicture picture);

/* Values with a `has_` flag are written as null without it. */
struct FM_ReportState {
    unsigned int ui_mode;
    int shortcut_enabled;
    int has_uptime, has_screen_age, has_menu_table, has_ui_requests, has_heap_room;
    unsigned int uptime_ms;
    unsigned int screen_age_ms;     /* since stock last drew the rear screen, before the report's page */
    unsigned int menu_open, menu_table, menu_row, mod_menu_status;
    unsigned int ui_requests[2];
    unsigned int heap_room;         /* bytes between the end of stock's C heap and its limit */
};

/* ThreadX's created-thread list. read_word reads one aligned word of camera memory, 0 on success. */
struct FM_ReportTasks {
    unsigned int first, count;
    int has_running;
    unsigned int running[4];        /* the thread each core runs */
    int (*read_word)(unsigned int address, unsigned int *value);
};

/* Each writes a NUL-terminated file and returns its length, 0 when it does not fit. */
unsigned int FM_ReportManifest_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                     unsigned int ui_mode, unsigned int number, enum FM_ReportPicture picture,
                                     const struct FM_ReportFile *files, unsigned int file_count);
unsigned int FM_ReportState_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                  const struct FM_ReportState *state);
/* A table that does not fit ends with a line saying how many tasks are missing. */
unsigned int FM_ReportTasks_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                  const struct FM_ReportTasks *tasks);

/* Copies a rear screen frame of premultiplied A,B,G,R words into a width x height RGB565 picture, nearest pixel. */
void FM_ReportPicture_copy(unsigned short *out, unsigned int width, unsigned int height, const unsigned int *pixels,
                           unsigned int frame_width, unsigned int frame_height, unsigned int frame_stride);

#endif
