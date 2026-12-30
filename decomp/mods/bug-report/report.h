#ifndef FUJIMOD_BUG_REPORT_H
#define FUJIMOD_BUG_REPORT_H
#include "x70mod.h"
#define REPORT_FILES 16
#define REPORT_JSON 49152
enum { REPORT_IDLE,REPORT_REQUESTED,REPORT_CAPTURE,REPORT_WRITE,REPORT_DONE,REPORT_FAILED };
struct report_blob {const char *name;const void *data;unsigned int size;int status;unsigned int (*read)(unsigned int,const void **);};
extern volatile unsigned int report_visible;
extern volatile unsigned int report_loading,report_loading_presented,report_loading_frames;
extern volatile unsigned int report_loading_frame_fill,report_progress_fill;
extern volatile unsigned int report_phase,report_enabled,report_serial,report_bytes,report_total_bytes,report_cutoff;
extern volatile unsigned int report_open_probes,report_write_count;
extern volatile int report_error,report_worker;
extern char report_path[64];
#define REPORT_INLINE_BYTES 1536
#define REPORT_URL_BYTES 4096
/* The finished report's https link; 0 while no link storage is held. */
extern char *report_url;
#ifndef XPP_TARGET
/* The link, the archive head it may inline and its QR code (link_memory.h),
 * leased from the report's request until its panel is dismissed. */
extern struct report_link_memory *report_link_memory;
/* 0, or -12 if no spare memory fits; holding already is success. */
int report_link_reserve(void);
/* Idempotent; only after the panel no longer draws the code. */
void report_link_release(void);
/* Batch SD card writes while leaving room in spare memory for the collected
 * state and log, which stay live until the archive has been written. */
struct report_archive { char buffer[32*1024],manifest_text[REPORT_JSON]; };
#endif
/* Wake the report worker task (lib/tasks). */
void report_wake(void);
void report_usb_enable(void);
void report_usb_service(void);
int report_usb_disables_on_exit(void);
extern struct report_blob report_files[REPORT_FILES];
extern unsigned int report_file_count,report_ticks,report_fine;
extern const char report_commit[41];
extern const char report_firmware[];
extern const char report_build[];
extern const int report_build_dirty;
int report_ram(const void *,unsigned int);
void report_hex(char *,unsigned int);
void report_add(const char *,const void *,unsigned int);
void report_add_reader(const char *,unsigned int,
                       unsigned int (*)(unsigned int,const void **));
/* Stock X70 1.10 opens a held function button's role options after about
 * 1.5 s (NOTES.md); the shortcut takes that hold on the delete/Fn8 button. */
#define REPORT_HOLD_MS 1500u
enum { REPORT_HOLD_UP,REPORT_HOLD_OWNED,REPORT_HOLD_FIRE,REPORT_HOLD_TAP };
int report_hold(unsigned int held,unsigned int now_ms);
void report_request(void);
void report_run(void);
extern char report_captured_at[20];
void report_capture_time(char *);
void report_screen_latch(void);
void report_screen_prepare(void);
void report_screen_add(void);
void report_screen_release(void);
int report_storage_open(void);
int report_storage_write(const void *,unsigned int);
int report_storage_close(int);
/* Storage for one report's collected blobs, in spare memory. Reserve returns
 * 0, -16 if already held or -12 if no memory fits; release is idempotent. */
int report_collect_reserve(void);
void report_collect_release(void);
struct FM_LogRecord;
void report_collect_recent(struct FM_LogRecord *, unsigned int capacity);
void report_collect(char *json_scratch,unsigned int json_scratch_size);
void report_ui_ready(void);
int report_ui_loading(void);
void report_ui_progress(void);
void report_ui_close(void);
void report_init_platform(void);
void report_settings_boot(void);
#endif
