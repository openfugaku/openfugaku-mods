#include "fm_base64url.h"
#include "fm_qr_grid.h"
#include "x70mod.h"
#if defined(XPP_TARGET) || defined(XP4_TARGET)

#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include <string.h>
#include <stdint.h>
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "xpp_settings.h"
#include "x70_osd_frame.h"
#include "x70_screen_overlay.h"
#include "x70_qrcode.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_bitmap_font.h"
#include "generated/brand.h"
#include "fm_camera_model.h"
#include "fm_screen_frames.h"
#include "report_keys.h"
#include "system_text.h"
#include "../lib/settings/generated/bug_report.h"
#if !defined(FM_REPORT_SCREEN_BULK)
#include "x70_lifetime.h"
#endif

extern int dispatch_get_milliseconds(int *milliseconds);
extern const struct x70_menu_item dev_tools_item;
extern const char report_firmware[], report_version[], report_build[], report_commit[41];
extern const int report_build_dirty;
X70_SHARED volatile unsigned int report_enabled = 1;
X70_SHARED volatile unsigned int report_visible = 0;

#define READ_ONCE(value) (*(volatile __typeof__(value) *)&(value))

static int milliseconds(unsigned int *now)
{
    int value = 0;
    if (dispatch_get_milliseconds(&value) < 0) return 0;
    *now = (unsigned int)value;
    return 1;
}

static int report_page_filter(unsigned int code, unsigned int operation, unsigned int phase);

/* The rear screen's last finished frame, with every overlay and Focal page in it: what the LCD shows until stock
 * presents another. Stock alternates two pixmaps, so the frame stays whole until the next one is presented. The
 * graphics task writes it at the end of each frame; `finished` counts frames, so a reader that sees the same count
 * after copying has one whole frame. */
static struct {
    const unsigned int *pixels;
    unsigned int width, height, stride, at_ms;
    int timed;
} shown;
static volatile unsigned int frames_started, frames_finished;
static unsigned int frame_has_report;

static void capture_continue(void);

static void observe_frame(int finished)
{
    /* The rear screen; a pass that draws one window of it (X-T4) is no whole frame. */
    if (x70_osd_frame_display() != 0 || x70_osd_frame_stride_pixels() < x70_osd_frame_width()) return;
    if (!finished) {
        frame_has_report = report_visible;
        ++frames_started;
        return;
    }
    if (!frame_has_report && !report_visible) {
        shown.pixels = x70_osd_frame_pixels();
        shown.width = x70_osd_frame_width();
        shown.height = x70_osd_frame_height();
        shown.stride = x70_osd_frame_stride_pixels();
        shown.timed = milliseconds(&shown.at_ms);
    }
    __sync_synchronize();
    ++frames_finished;
    capture_continue();
}

extern volatile unsigned char ui_mode;
extern volatile unsigned char menu_open;
extern volatile unsigned int xpp_menu_status;
extern void disp_osd_present_request(void);
extern void xpp_osd_publish_drawn_over(void) __attribute__((weak));     /* a build without Focal has no publisher */
extern int software_timer_start(int ms, int periodic, void (*callback)(void), unsigned int *handle);
extern int software_timer_cancel(unsigned int handle);

/* Capture & TAR stream state */
enum {
    REPORT_STATE_IDLE = 0,
    REPORT_STATE_WRITING,
    REPORT_STATE_DONE,
    REPORT_STATE_FAILED,
    REPORT_STATE_NO_CARD
};

static volatile int report_state = REPORT_STATE_IDLE;
static X70_SHARED struct FM_CardioJob card_job;
static FM_CardioMedium report_medium;   /* the SD card the report began on */
#if defined(A7_CARD_TARGET)
#define WRITE_CHUNK_PLACEMENT(name) X70_DATA_REGION_BULK(name)   /* write buffers: bulk DRAM, not SD card data */
#define REPORT_PLACEMENT(name) X70_DATA_REGION_LATE(name)         /* must keep their contents while the report is written */
#else
#define WRITE_CHUNK_PLACEMENT(name)
#define REPORT_PLACEMENT(name)
#endif
static char write_chunk[32768] WRITE_CHUNK_PLACEMENT(bug_report_write_chunk) __attribute__((aligned(32)));
static unsigned int file_offset = 0;
static unsigned int total_tar_size = 0;
static unsigned int current_chunk_len = 0;
static char report_filename[16];
static char manifest_json[1536] REPORT_PLACEMENT(bug_report_manifest);
static char state_json_buf[1024] REPORT_PLACEMENT(bug_report_state);
static char threadx_tasks_buf[15 * 1024] REPORT_PLACEMENT(bug_report_tasks);   /* 200 tasks; the X-S10 has 145 */
static unsigned int step_timer_handle = 0;

/* Internal event ring */
struct fujimod_log_entry {
    unsigned int seq;
    unsigned int code;
    unsigned int operation;
    unsigned int phase;
};
#define FUJIMOD_LOG_COUNT 32
static struct fujimod_log_entry fujimod_log[FUJIMOD_LOG_COUNT];
static unsigned int fujimod_log_head = 0;
static unsigned int fujimod_log_seq = 0;

static void fujimod_log_record(unsigned int code, unsigned int operation, unsigned int phase)
{
    /* Codes from 0x8000 on are the UI task's own messages, not keys. One of them comes several times a second and
     * pushed every key out of the ring. */
    if (code >= 0x8000) return;
    unsigned int idx = fujimod_log_head % FUJIMOD_LOG_COUNT;
    fujimod_log[idx].seq = ++fujimod_log_seq;
    fujimod_log[idx].code = code;
    fujimod_log[idx].operation = operation;
    fujimod_log[idx].phase = phase;
    fujimod_log_head++;
}

/* Stock state the report copies where the target names it (targets/<firmware>.json "symbols"). Weak: zero on a
 * body that names none, and the report then says that the entry is unavailable. */
extern const char stock_debug_text_ring[] __attribute__((weak));
extern unsigned int threadx_created_thread_list __attribute__((weak));
extern unsigned int threadx_created_thread_count __attribute__((weak));
extern unsigned int threadx_current_threads[] __attribute__((weak));     /* by core */
extern volatile unsigned int ui_outstanding_requests[] __attribute__((weak));   /* two words */
extern volatile unsigned int menu_node[] __attribute__((weak));          /* the open table, .., the row in word 2 */
extern volatile unsigned int stock_heap_break_word __attribute__((weak));
extern char stock_heap_limit[] __attribute__((weak));                    /* an address */
#define TEXT_RING_SIZE 1024u

struct tar_file_entry {
    const unsigned char *data;
    unsigned int size, start;       /* start: the header's offset in the archive */
    unsigned char header[512];
};

enum { FILE_SCREEN, FILE_STATE, FILE_LOG, FILE_TASKS, FILE_TEXT_RING, REPORT_FILES, TAR_ENTRIES = REPORT_FILES + 1 };
static struct tar_file_entry tar_entries[TAR_ENTRIES] REPORT_PLACEMENT(bug_report_entries);
static unsigned int tar_entry_count, tar_data_end;

/* screen.bmp: the header and the picture, RGB565. The picture is a copy taken before the report's page opens. */
enum { SCREEN_WIDTH = 720, SCREEN_HEIGHT = 480, BMP_HEADER = 66,
       SCREEN_BYTES = BMP_HEADER + SCREEN_WIDTH * SCREEN_HEIGHT * 2 };
#if defined(FM_REPORT_SCREEN_BULK)
static unsigned short screen_storage[SCREEN_BYTES / 2] X70_DATA_REGION_BULK(bug_report_screen);
static unsigned short *screen_file;
static void screen_reserve(void) { screen_file = screen_storage; }
static void screen_release(void) { screen_file = 0; }
#else
/* A body without a bulk region has no room for it at rest: held while a report is saved. */
static unsigned short *screen_file;
static void screen_reserve(void) { if (!screen_file) screen_file = x70_malloc(SCREEN_BYTES); }
static void screen_release(void)
{
    if (screen_file) x70_free(screen_file);
    screen_file = 0;
}
#endif
static enum FM_ReportPicture picture;

static void format_filename(char *out, unsigned int serial)
{
    out[0] = 'R';
    for (int i = 0; i < 7; i++) {
        out[1 + i] = "0123456789ABCDEF"[(serial >> (24 - i * 4)) & 15];
    }
    out[8] = '.'; out[9] = 'T'; out[10] = 'A'; out[11] = 'R'; out[12] = 0;
}

static int format_uint(char *out, unsigned int value)
{
    char temp[12];
    int idx = 0;
    if (value == 0) {
        temp[idx++] = '0';
    } else {
        while (value > 0) {
            temp[idx++] = '0' + (value % 10);
            value /= 10;
        }
    }
    for (int i = 0; i < idx; i++) {
        out[i] = temp[idx - 1 - i];
    }
    out[idx] = 0;
    return idx;
}

static void format_progress(char *out, unsigned int written, unsigned int total)
{
    int pos = 0;
    pos += format_uint(out + pos, written / 1024);
    out[pos++] = ' '; out[pos++] = '/'; out[pos++] = ' ';
    pos += format_uint(out + pos, total / 1024);
    out[pos++] = ' '; out[pos++] = 'K'; out[pos++] = 'B';
    out[pos] = 0;
}

static void make_bmp_header(unsigned char *h)
{
    memset(h, 0, BMP_HEADER);
    h[0] = 'B'; h[1] = 'M';
    unsigned int file_size = 66 + 720 * 480 * 2;
    h[2] = file_size & 0xff;
    h[3] = (file_size >> 8) & 0xff;
    h[4] = (file_size >> 16) & 0xff;
    h[5] = (file_size >> 24) & 0xff;
    h[10] = 66;
    h[14] = 40;
    h[18] = 720 & 0xff;
    h[19] = (720 >> 8) & 0xff;
    int h_val = -480; /* top-down */
    h[22] = h_val & 0xff;
    h[23] = (h_val >> 8) & 0xff;
    h[24] = (h_val >> 16) & 0xff;
    h[25] = (h_val >> 24) & 0xff;
    h[26] = 1;  /* planes */
    h[28] = 16; /* bpp */
    h[30] = 3;  /* BI_BITFIELDS */
    unsigned int img_size = 720 * 480 * 2;
    h[34] = img_size & 0xff;
    h[35] = (img_size >> 8) & 0xff;
    h[36] = (img_size >> 16) & 0xff;
    h[37] = (img_size >> 24) & 0xff;
    /* RGB565 masks: red 0xf800, green 0x07e0, blue 0x001f */
    h[54] = 0x00; h[55] = 0xf8;
    h[58] = 0xe0; h[59] = 0x07;
    h[62] = 0x1f; h[63] = 0x00;
}

static void make_tar_header(unsigned char *header, const char *filename, unsigned int size)
{
    memset(header, 0, 512);
    size_t name_len = strlen(filename);
    if (name_len > 99) name_len = 99;
    memcpy(header, filename, name_len);
    memcpy(header + 100, "0000644\0", 8);
    memcpy(header + 108, "0000000\0", 8);
    memcpy(header + 116, "0000000\0", 8);
    char size_oct[12];
    unsigned int temp = size;
    size_oct[11] = ' ';
    for (int i = 10; i >= 0; i--) {
        size_oct[i] = '0' + (temp & 7);
        temp >>= 3;
    }
    memcpy(header + 124, size_oct, 12);
    memcpy(header + 136, "00000000000 ", 12);
    header[156] = '0';
    memcpy(header + 257, "ustar", 6);
    memcpy(header + 263, "00", 2);
    memset(header + 148, ' ', 8);
    unsigned int chksum = 0;
    for (int i = 0; i < 512; i++) {
        chksum += header[i];
    }
    char chk_oct[8];
    chk_oct[7] = ' ';
    chk_oct[6] = 0;
    for (int i = 5; i >= 0; i--) {
        chk_oct[i] = '0' + (chksum & 7);
        chksum >>= 3;
    }
    memcpy(header + 148, chk_oct, 8);
}

static const struct FM_ReportIdentity identity = {
    .firmware = report_firmware,
    .camera = FM_CameraModel_name,
    .firmware_version = FM_CameraModel_firmwareVersion,
    .mod_version = report_version,
    .build = report_build,
    .commit = report_commit,
};

static int read_word(unsigned int address, unsigned int *value)
{
    *value = *(const volatile unsigned int *)(uintptr_t)address;
    return 0;
}

/* Everything that tells about the moment of the shortcut, read before the report's page opens. */
static struct FM_ReportState moment;

static void observe_moment(void)
{
    memset(&moment, 0, sizeof moment);
    moment.ui_mode = ui_mode;
    moment.shortcut_enabled = report_enabled != 0;
    moment.has_uptime = milliseconds(&moment.uptime_ms);
    moment.has_screen_age = moment.has_uptime && READ_ONCE(shown.pixels) && shown.timed;
    if (moment.has_screen_age) moment.screen_age_ms = moment.uptime_ms - shown.at_ms;
    moment.menu_open = menu_open;
    moment.mod_menu_status = xpp_menu_status;
    if (menu_node) {
        moment.has_menu_table = 1;
        moment.menu_table = menu_node[0];
        moment.menu_row = menu_node[2];
    }
    {
#if defined(FOCAL_XP4_STOCK_UI_REQUESTS)
        const volatile unsigned int *requests = (const volatile unsigned int *)FOCAL_XP4_STOCK_UI_REQUESTS;
#else
        const volatile unsigned int *requests = ui_outstanding_requests;
#endif
        if (requests) {
            moment.has_ui_requests = 1;
            moment.ui_requests[0] = requests[0];
            moment.ui_requests[1] = requests[1];
        }
    }
    if (&stock_heap_break_word && stock_heap_limit) {
        moment.has_heap_room = 1;
        moment.heap_room = (unsigned int)(uintptr_t)stock_heap_limit - stock_heap_break_word;
    }
}

static unsigned int prepare_threadx_tasks(void)
{
    struct FM_ReportTasks tasks = {.read_word = read_word};
    if (!&threadx_created_thread_list) return 0;
    tasks.first = READ_ONCE(threadx_created_thread_list);
    if (&threadx_created_thread_count) tasks.count = READ_ONCE(threadx_created_thread_count);
    if (threadx_current_threads) {
        tasks.has_running = 1;
        for (int core = 0; core < 4; core++) tasks.running[core] = READ_ONCE(threadx_current_threads[core]);
    }
    return FM_ReportTasks_write(threadx_tasks_buf, sizeof threadx_tasks_buf, &identity, &tasks);
}

static void tar_add(const char *name, const void *data, unsigned int size)
{
    struct tar_file_entry *entry = &tar_entries[tar_entry_count++];
    make_tar_header(entry->header, name, size);
    entry->data = data;
    entry->size = size;
    entry->start = tar_data_end;
    tar_data_end += 512 + ((size + 511) & ~511u);
}

static void prepare_archive(void)
{
    static const char NOT_HERE[] = "not available on this camera";
    static unsigned int report_number;
    struct FM_ReportIdentity build = identity;
    unsigned int tasks_size, state_size, manifest_size;
    struct FM_ReportFile files[REPORT_FILES];

    build.dirty = report_build_dirty;
    tasks_size = prepare_threadx_tasks();
    state_size = FM_ReportState_write(state_json_buf, sizeof state_json_buf, &build, &moment);
    files[FILE_SCREEN] = (struct FM_ReportFile){"screen.bmp", screen_file, SCREEN_BYTES,
        picture > FM_REPORT_PICTURE_CHANGED ? FM_ReportPicture_text(picture) : 0};
    files[FILE_STATE] = (struct FM_ReportFile){"state.json", state_json_buf, state_size, 0};
    files[FILE_LOG] = (struct FM_ReportFile){"fujimod-log.bin", fujimod_log, sizeof fujimod_log, 0};
    files[FILE_TASKS] = (struct FM_ReportFile){"tasks-threadx.txt", threadx_tasks_buf, tasks_size,
        tasks_size ? 0 : NOT_HERE};
    files[FILE_TEXT_RING] = (struct FM_ReportFile){"logs/text-ring.bin", stock_debug_text_ring, TEXT_RING_SIZE,
        stock_debug_text_ring ? 0 : NOT_HERE};
    manifest_size = FM_ReportManifest_write(manifest_json, sizeof manifest_json, &build, moment.ui_mode,
                                            ++report_number, picture, files, REPORT_FILES);
    tar_entry_count = tar_data_end = 0;
    tar_add("manifest.json", manifest_json, manifest_size);
    for (int i = 0; i < REPORT_FILES; i++)
        if (!files[i].unavailable) tar_add(files[i].path, files[i].data, files[i].bytes);
    total_tar_size = tar_data_end + 1024; /* 2 zero EOF blocks */
}

/* The part of [from, from + length) that lies in the window [at, at + count) of the archive, copied to its place. */
static void copy_overlap(unsigned char *window, unsigned int at, unsigned int count, const unsigned char *source,
                         unsigned int from, unsigned int length)
{
    unsigned int start = from > at ? from : at;
    unsigned int end = from + length < at + count ? from + length : at + count;
    if (start < end) memcpy(window + (start - at), source + (start - from), end - start);
}

static void tar_stream_read(unsigned int offset, void *dest, unsigned int count)
{
    memset(dest, 0, count);         /* padding and the end marker */
    for (unsigned int i = 0; i < tar_entry_count; i++) {
        const struct tar_file_entry *entry = &tar_entries[i];
        copy_overlap(dest, offset, count, entry->header, entry->start, 512);
        copy_overlap(dest, offset, count, entry->data, entry->start + 512, entry->size);
    }
}

static void report_step_write(void);
static void generate_report_qr(void);

static void report_timer_step(void)
{
    step_timer_handle = 0;
    report_step_write();
}

/* A finished or failed report: its picture is no longer needed, and the page shows the result. */
static void report_end(int state)
{
    report_state = state;
    screen_release();
    disp_osd_present_request();
}

static void report_start_capture_job(void)
{
    report_medium = FM_CardioCurrentMedium();
    if (!report_medium) {
        report_end(REPORT_STATE_NO_CARD);
        return;
    }

    prepare_archive();

    /* The time since the start keeps the names of two starts apart: a count alone began again at each power-on
     * and wrote over the reports of the last one. */
    static unsigned int report_serial;
    format_filename(report_filename, (moment.uptime_ms ^ ++report_serial) & 0x0fffffff);

    file_offset = 0;
    report_state = REPORT_STATE_WRITING;
    report_step_write();
}

static void report_step_write(void)
{
    if (report_state != REPORT_STATE_WRITING) return;

    if (file_offset >= total_tar_size) {
        report_end(REPORT_STATE_DONE);
        return;
    }

    unsigned int remaining = total_tar_size - file_offset;
    current_chunk_len = (remaining < sizeof(write_chunk)) ? remaining : sizeof(write_chunk);
    tar_stream_read(file_offset, write_chunk, current_chunk_len);

    int err = FM_Cardio_writeAt(&card_job, report_medium, "FUJIMOD\\REPORTS", report_filename,
                                  write_chunk, (int)current_chunk_len, file_offset);
    if (err != 0) report_end(REPORT_STATE_FAILED);
}

static void on_card_job_completed(const struct FM_CardJobCompleted *event)
{
    if (event->job == &card_job) {
        if (card_job.state == FM_CARDIO_DONE) {
            file_offset += current_chunk_len;
            if (file_offset < total_tar_size) {
                if (step_timer_handle) {
                    software_timer_cancel(step_timer_handle);
                    step_timer_handle = 0;
                }
                software_timer_start(1, 0, report_timer_step, &step_timer_handle);
            } else {
                generate_report_qr();
                report_end(REPORT_STATE_DONE);
            }
        } else {
            report_end(REPORT_STATE_FAILED);
        }
    }
}
FM_ON(FM_CardJobCompleted, on_card_job_completed);

static char settings_buffer[128];
static int decode(const char *text, int length)
{
    settings_bug_report_t value;
    if (json_parse_settings_bug_report_with_len(text, length, &value)) return -22;
    report_enabled = value.shortcut;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_bug_report_t value;
    json_defaults_settings_bug_report(&value);
    value.shortcut = report_enabled != 0;
    return json_emit_settings_bug_report(&value, 0, writer);
}

X70_SHARED static struct x70_settings_file preferences =
    X70_SETTINGS_SECTION("bug_report", decode, encode, settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(preferences);

static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index) {
    (void)item; return index ? "ON" : "OFF";
}
static int current(const struct x70_menu_item *item) {
    (void)item; return report_enabled != 0;
}
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    if (index < 2) {
        report_enabled = index;
        FM_NativeSettingsRequestSave(&preferences, 0);
        x70_menu_redraw();
    }
}
static const struct x70_menu_choices choices = {
    .count = count, .label = label, .current = current, .apply = apply,
};
X70_MENU_ITEM(bug_report_shortcut, VALUE) = {
    .parent_item = &dev_tools_item,
    .key = 3,
    .label = "BUG REPORT SHORTCUT",
    .dynamic_choices = &choices,
    .choice_capacity = 2,
};

/* QR Code buffers: Version 10 max is 57x57 modules, fits in ~408 bytes */
#define QR_MAX_VERSION 10
static uint8_t qr_buffer[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)];
static uint8_t qr_scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)];
static unsigned int qr_size = 0;

static void draw_char(int x, int y, char ch, unsigned int scale, unsigned int argb)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    const unsigned char *glyph = FM_bitmapFontRows(ch);
    if (!glyph) return;
    for (int r = 0; r < FM_BITMAP_FONT_ROWS; r++) {
        unsigned char row = glyph[r];
        for (int c = 0; c < 5; c++) {
            if (row & (1u << (4 - c))) {
                x70_osd_fill_rect(x + c * scale, y + r * scale, scale, scale, argb);
            }
        }
    }
}

static void draw_string(int x, int y, const char *s, unsigned int scale, unsigned int argb)
{
    if (!s) return;
    int cur_x = x;
    while (*s) {
        draw_char(cur_x, y, *s++, scale, argb);
        cur_x += 6 * scale;
    }
}

static void generate_report_qr(void)
{
    char url[256];
    char json_wire[128];
    char b64_wire[192];
    char serial_hex[8], commit_hex[9];

    memcpy(serial_hex, report_filename + 1, 7);
    serial_hex[7] = 0;
    memcpy(commit_hex, report_commit, 8);
    commit_hex[8] = 0;

    json_wire[0] = 0;
    strcat(json_wire, "{\"v\":1,\"b\":\"");
    strcat(json_wire, commit_hex);
    strcat(json_wire, "\",\"r\":\"");
    strcat(json_wire, serial_hex);
    strcat(json_wire, "\",\"n\":");
    char size_str[16];
    format_uint(size_str, total_tar_size);
    strcat(json_wire, size_str);
    strcat(json_wire, ",\"f\":\"00000000\"}");

    FM_Base64Url_encode(b64_wire, json_wire, (unsigned int)strlen(json_wire));

    url[0] = 0;
    strcat(url, "https://fujimod.com/bug#?report=");
    strcat(url, b64_wire);

    if (qrcodegen_encodeText(url, qr_scratch, qr_buffer, qrcodegen_Ecc_MEDIUM,
                             1, QR_MAX_VERSION, qrcodegen_Mask_AUTO, 1)) {
        qr_size = qrcodegen_getSize(qr_buffer);
    } else {
        qr_size = 0;
    }
}

static void generate_qr(void)
{
    static const char *url = "https://fujimod.com/bug";
    if (qrcodegen_encodeText(url, qr_scratch, qr_buffer, qrcodegen_Ecc_MEDIUM,
                             1, QR_MAX_VERSION, qrcodegen_Mask_AUTO, 1)) {
        qr_size = qrcodegen_getSize(qr_buffer);
    } else {
        qr_size = 0;
    }
}

#define ARGB(a, r, g, b) (((unsigned int)(a) << 24) | ((unsigned int)(r) << 16) | ((unsigned int)(g) << 8) | (unsigned int)(b))
#define COLOR_BLACK      ARGB(0xff, 0, 0, 0)
#define COLOR_WHITE      ARGB(0xff, 0xff, 0xff, 0xff)
#define COLOR_YELLOW     ARGB(0xff, 0xff, 0xc0, 0)
#define COLOR_GRAY       ARGB(0xff, 0xa0, 0xa0, 0xa0)
#define COLOR_GREEN      ARGB(0xff, 0x40, 0xff, 0x40)
#define COLOR_BLUE       ARGB(0xff, 0x40, 0xb0, 0xff)
#define COLOR_RED        ARGB(0xff, 0xff, 0x40, 0x40)
#define COLOR_DARKGRAY   ARGB(0xff, 0x80, 0x80, 0x80)

static void report_xp4_draw(void)
{
    if (!report_visible) return;
    if (xpp_osd_publish_drawn_over) xpp_osd_publish_drawn_over();

    /* 1. Full-screen opaque black background (720x480) */
    x70_osd_fill_rect(0, 0, 720, 480, COLOR_BLACK);

    /* 2. Top-left FujiMod Wordmark (brand.h) at scale 3 */
    int brand_x = 20, brand_y = 30;
    for (int r = 0; r < 14; r++) {
        for (int c = 0; c < 56; c++) {
            if (report_brand[r][c] == '#') {
                x70_osd_fill_rect(brand_x + c * 3, brand_y + r * 3, 3, 3, COLOR_WHITE);
            }
        }
    }

    /* 3. Left Panel Text Captions */
    draw_string(20, 95, "BUG REPORT", 2, COLOR_WHITE);

    if (report_state == REPORT_STATE_WRITING) {
        draw_string(20, 130, "SAVING...", 2, COLOR_YELLOW);
        char prog_str[32];
        format_progress(prog_str, file_offset, total_tar_size);
        draw_string(20, 160, prog_str, 2, COLOR_GRAY);
    } else if (report_state == REPORT_STATE_DONE) {
        draw_string(20, 130, "SAVED TO SD", 2, COLOR_GREEN);
        draw_string(20, 155, report_filename, 2, COLOR_WHITE);
        draw_string(20, 200, "fujimod.com/bug", 2, COLOR_BLUE);
    } else if (report_state == REPORT_STATE_NO_CARD) {
        draw_string(20, 130, "NO SD CARD", 2, COLOR_RED);
        draw_string(20, 160, "INSERT CARD", 2, COLOR_GRAY);
    } else if (report_state == REPORT_STATE_FAILED) {
        draw_string(20, 130, "SAVE FAILED", 2, COLOR_RED);
    }

    draw_string(20, 430, "DISP/BACK: EXIT", 2, COLOR_DARKGRAY);

    /* 4. Right Panel: White Square for QR code or status */
    int card_size = 420;
    int card_x = 240 + (480 - card_size) / 2;
    int card_y = (480 - card_size) / 2;
    x70_osd_fill_rect(card_x, card_y, card_size, card_size, COLOR_WHITE);

    /* 5. Draw QR Code Modules */
    if (qr_size > 0) {
        int qr_margin = 20;
        int max_qr_area = card_size - 2 * qr_margin;
        struct FM_QrGrid grid = FM_QrGrid_fit(qr_size, max_qr_area, max_qr_area, 0);
        int start_x = card_x + qr_margin + grid.x;
        int start_y = card_y + qr_margin + grid.y;

        for (int y = 0; y < (int)qr_size; y++) {
            for (int x = 0; x < (int)qr_size;) {
                int end = FM_QrGrid_runEnd(qr_buffer, x, y);
                if (FM_QrGrid_dark(qr_buffer, x, y))
                    x70_osd_fill_rect(start_x + x * grid.scale, start_y + y * grid.scale,
                                      (end - x) * grid.scale, grid.scale, COLOR_BLACK);
                x = end;
            }
        }
    }
}

static int report_xp4_visible(void)
{
    return report_visible != 0;
}

void report_ui_ready(void)
{
    generate_qr();
    FM_Input_keyFilterRegister(report_page_filter);
    report_visible = 1;
    disp_osd_present_request();
}

void report_ui_close(void)
{
    report_visible = 0;
    /* Stock presents nothing on a still screen, and the page would stay on the LCD. */
    disp_osd_present_request();
}

/* Taking the picture. The hold has lasted long enough: copy the frame the LCD shows, then open the page and save.
 * While a frame is being drawn, or when one replaced the copied frame, the end of the next frame continues the
 * capture through a 1 ms timer; no stock task waits. CAPTURE_LIMIT_MS ends that wait: a screen that never finishes
 * its frame still gives the last whole one, and one that never stops changing gives the last copy, named so in the
 * manifest. */
#define CAPTURE_LIMIT_MS 400
#define CAPTURE_TRIES 3
static volatile unsigned int capture_waiting, capturing;
static unsigned int capture_timer_handle, capture_limit_handle;

static int copy_shown_frame(void)
{
    unsigned int finished = frames_finished;
    __sync_synchronize();
    FM_ReportPicture_copy(screen_file + BMP_HEADER / 2, SCREEN_WIDTH, SCREEN_HEIGHT, shown.pixels, shown.width,
                          shown.height, shown.stride);
    __sync_synchronize();
    return finished == frames_finished;
}

static void capture_end(enum FM_ReportPicture result)
{
    capturing = capture_waiting = 0;
    if (capture_limit_handle) {
        software_timer_cancel(capture_limit_handle);
        capture_limit_handle = 0;
    }
    picture = result;
    if (result <= FM_REPORT_PICTURE_CHANGED) make_bmp_header((unsigned char *)screen_file);
    report_ui_ready();
    report_start_capture_job();
}

static void capture_step(void)
{
    if (!capturing) return;
    capture_waiting = 1;            /* before the look at the counters: a frame that ends after it calls again */
    __sync_synchronize();
    for (int tries = 0; tries < CAPTURE_TRIES && frames_started == frames_finished; tries++) {
        if (copy_shown_frame()) {
            capture_end(FM_REPORT_PICTURE_COMPLETE);
            return;
        }
    }
}

static void capture_timer(void)
{
    capture_timer_handle = 0;
    capture_step();
}

static void capture_limit(void)
{
    capture_limit_handle = 0;
    if (capturing) capture_end(copy_shown_frame() ? FM_REPORT_PICTURE_COMPLETE : FM_REPORT_PICTURE_CHANGED);
}

/* The graphics task, at the end of a rear screen frame. */
static void capture_continue(void)
{
    if (!capture_waiting) return;
    capture_waiting = 0;
    software_timer_start(1, 0, capture_timer, &capture_timer_handle);
}

static void capture_begin(void)
{
    observe_moment();
    screen_reserve();
    if (!screen_file || !shown.pixels) {
        capture_end(screen_file ? FM_REPORT_PICTURE_NO_FRAME : FM_REPORT_PICTURE_NO_MEMORY);
        return;
    }
    capturing = 1;
    software_timer_start(CAPTURE_LIMIT_MS, 0, capture_limit, &capture_limit_handle);
    capture_step();
}

/* Delete and DISP/BACK are the selected body's generated scanner keys
 * (report_keys.h), so the X-T30 delete (8250) triggers and its Back
 * dismisses just as the X-T3's 8251 delete does. */
static unsigned int hold_timer_handle = 0;
static volatile unsigned int delete_held = 0;
static volatile unsigned int delete_fired = 0;

/* A tap the filter kept is given back to stock: a release before the hold
 * fired posts the whole key (FM_Input_sendToStock), and its press and release
 * pass this filter. On the X-S10 the report key is DRIVE, whose tap opens the
 * drive menu in shooting. */
static volatile unsigned int tap_replaying = 0;

static void give_tap_to_stock(unsigned int code)
{
    struct FM_InputEvent tap = {0};
    tap.control = code;
    tap.phase = FM_INPUT_PRESS;
    tap_replaying = 1;
    FM_Input_sendToStock(&tap);
}

static void report_hold_timer_callback(void)
{
    hold_timer_handle = 0;
    if (delete_held && !delete_fired && !report_visible && !capturing && report_state != REPORT_STATE_WRITING) {
        delete_fired = 1;
        capture_begin();
    }
}

/* The page's keys, ahead of Focal's: lib/input runs its newest filter first, and this one joins when the first page
 * opens, long after Focal's runtime joined at the start. Without it BACK closed the Focal page under the report and
 * the report stayed. */
static int report_page_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    static unsigned int dismissing;
    (void)operation;
    if (dismissing && code == FUJIMOD_REPORT_BACK_KEY) {
        if (phase == FM_REPORT_KEY_PHASE_RELEASE) dismissing = 0;
        if (phase != FM_REPORT_KEY_PHASE_PRESS) return 1;
    }
    if (!report_visible) return 0;
    switch (fm_report_key_action(code, phase, 1, report_enabled != 0, ui_mode == 4)) {
    case FM_REPORT_KEY_DISMISS:
        dismissing = 1;
        report_ui_close();
        return 1;
    case FM_REPORT_KEY_ABSORB:
        return 1;
    default:
        return 0;
    }
}

static int report_key_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    fujimod_log_record(code, operation, phase);
    (void)operation;

    if (tap_replaying && code == FUJIMOD_REPORT_PRIMARY_KEY && !report_visible) {
        if (phase == FM_REPORT_KEY_PHASE_RELEASE) tap_replaying = 0;
        return 0;
    }

    /* Keys come from the selected body's generated scanner contract
     * (report_keys.h): a visible report absorbs its delete (its page
     * filter has DISP/BACK); otherwise the delete press starts the 1.5 s hold. */
    switch (fm_report_key_action(code, phase, report_visible != 0,
                                 report_enabled != 0, ui_mode == 4)) {
    case FM_REPORT_KEY_ABSORB:
        return 1;
    case FM_REPORT_KEY_START_HOLD:
        delete_held = 1;
        delete_fired = 0;
        if (hold_timer_handle) {
            software_timer_cancel(hold_timer_handle);
            hold_timer_handle = 0;
        }
        software_timer_start(1500, 0, report_hold_timer_callback, &hold_timer_handle);
        return 1;
    case FM_REPORT_KEY_CANCEL_HOLD:
        delete_held = 0;
        if (hold_timer_handle) {
            software_timer_cancel(hold_timer_handle);
            hold_timer_handle = 0;
        }
        if (delete_fired) delete_fired = 0;
        else give_tap_to_stock(code);
        return 1;
    default:
        return 0; /* Let power switch, dials and system shutdown pass through */
    }
}

static void report_xp4_init(void)
{
    generate_qr();
    FM_ScreenFrames_observe(observe_frame);
    x70_screen_overlay_register_foreground(report_xp4_draw, report_xp4_visible);
    FM_Input_keyFilterRegister(report_key_filter);
}
FM_ON(FM_BootScreenOn, report_xp4_init);

#else

#include "fm_event.h"
#include <string.h>
#include "api.h"
#include "report.h"
#include "x70_session_files.h"
#include "x70_menu.h"
#include "x70_canvas.h"
#include "fm_log.h"
#include "x70_settings.h"
#include "x70_screen_overlay.h"
#include "x70_screen_cache.h"
#include "x70_compositor.h"
#include "x70_osd_image.h"
#include "x70_qrcode.h"
#include "../lib/settings/generated/bug_report.h"
#include "paint.h"
#include "link_url.h"
#include "link_memory.h"
#include "x70_json.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"

extern const struct x70_menu_item dev_tools_item;
extern int kernel_sleep_task(void);

X70_SHARED volatile unsigned int report_visible;
X70_SHARED volatile unsigned int report_loading,report_loading_presented,report_loading_frames;
X70_SHARED volatile unsigned int report_loading_frame_fill,report_progress_fill;
X70_SHARED static unsigned int report_revision,report_progress_revision;
X70_SHARED static volatile unsigned int report_retiring;
X70_SHARED static unsigned int qr_pixels;
static char settings_buffer[128];
static int decode(const char *text,int length)
{
    settings_bug_report_t value;
    if(json_parse_settings_bug_report_with_len(text,length,&value))return -22;
    report_enabled=value.shortcut;return 1;
}
static int encode(struct x70_json_writer *writer)
{
    settings_bug_report_t value;json_defaults_settings_bug_report(&value);value.shortcut=report_enabled!=0;
    return json_emit_settings_bug_report(&value,0,writer);
}
X70_SHARED static struct x70_settings_file preferences=X70_SETTINGS_SECTION("bug_report",decode,encode,settings_buffer,sizeof settings_buffer,0);
void report_settings_boot(void){x70_settings_start(&preferences,300);}

static const struct FM_ActionChoiceDeclaration shortcut_choices[]={{"OFF",0},{"ON",1}};
static int shortcut_read(uint32_t item){(void)item;return report_enabled!=0;}
static enum FM_Result shortcut_write(uint32_t item,int value)
{
    (void)item;report_enabled=value!=0;return FM_Result_DONE;
}
FM_ACTION(bug_report_shortcut,.label="BUG REPORT SHORTCUT",.read=shortcut_read,.write=shortcut_write,
          FM_CHOICES(shortcut_choices),.settings=&preferences);
FM_MENU(bug_report_shortcut,VALUE(bug_report_shortcut));
/* ORDER 3 is the row's old key on the DEVTOOLS page. */
FM_MENU_ATTACH(bug_report_shortcut,IN(dev_tools),ORDER(3));
X70_SHARED static char error_text[9];
/* The screen holds no pixels: the painter writes each finished frame from
 * this picture, which the UILIB draw pass leaves with its revisions. */
X70_SHARED static struct report_picture report_frame_picture;
X70_SHARED static volatile unsigned int picture_revision,picture_progress_revision;
static unsigned int painted_revision,painted_progress_revision,painted_fill;
X70_SHARED volatile unsigned int report_painted_frames,report_paint_refused,report_paint_size;
static void report_paint_frame(const struct FM_OsdSurface *frame)
{
    struct FM_OsdSurface window,*surface=&window;
    struct report_picture now;
    unsigned int revision=picture_revision,progress=picture_progress_revision;
    now=report_frame_picture;
    if(!report_paint_window(frame,&window)){
        /* A frame smaller than the screen: nothing is written, and the
         * report says so. */
        ++report_paint_refused;if(!report_error)report_error=-95;
        return;
    }
    report_paint_size=frame->width<<16|frame->height;
    report_paint_panel(surface,&now);
    if(now.loading)report_paint_progress(surface,now.progress_fill);
    else report_paint_qr(surface,now.qr);
    /* A pass that changed the picture while it was copied is painted again
     * by its own frame; only a whole one counts as presented. */
    if(revision==picture_revision&&progress==picture_progress_revision){
        painted_revision=revision;painted_progress_revision=progress;painted_fill=now.progress_fill;
        ++report_painted_frames;
    }
}
static int encode_link(int inlined)
{
    struct report_link_memory *memory=report_link_memory;
    if (!report_link_url(&memory->link, memory->json, sizeof memory->json, (unsigned int)&x70_file_api,
                         inlined?memory->inline_bytes:0, memory->url, sizeof memory->url))
        return 0;
    return qrcodegen_encodeText(memory->url,memory->scratch,memory->qr,qrcodegen_Ecc_MEDIUM,1,qrcodegen_VERSION_MAX,qrcodegen_Mask_0,1);
}
void report_ui_ready(void)
{
    qr_pixels=0;++report_revision;
    if(report_phase==REPORT_DONE){
        FM_LOG(BugReport_QR_Encode_Begin,0,report_bytes,0);
        if(!(report_bytes<=REPORT_INLINE_BYTES&&encode_link(1))&&!encode_link(0))return;
        FM_LOG(BugReport_QR_Encoded,0,qrcodegen_getSize(report_link_memory->qr),0);
        qr_pixels=FM_QrGrid_size(report_link_memory->qr)+2*FM_QR_QUIET_MODULES;
        report_usb_enable();
    }else report_hex(error_text,(unsigned int)report_error);
    report_loading=0;FM_Critical_publish();report_visible=1;FM_Critical_publish();
    if(report_phase==REPORT_DONE)FM_LOG(BugReport_Panel_Visible,0,report_bytes,qr_pixels);
    x70_menu_redraw();
}
static void frame_complete(void)
{
    int shown=x70_screen_cache_painter_shown(report_paint_frame);
    if(report_loading&&report_visible&&!report_loading_presented&&shown&&
       painted_revision==report_revision*2+(report_usb_disables_on_exit()!=0)&&
       painted_progress_revision==report_progress_revision){
        if(!report_loading_frames)report_loading_frame_fill=painted_fill;
        if(report_loading_frames<2)++report_loading_frames;
        if(report_loading_frames==2){report_loading_presented=1;FM_Critical_publish();
            report_wake();}
    }
    /* The frame just completed was painted without the report: nothing
     * reads the link lease any more. */
    if(report_retiring==1&&!report_visible){
        if(!shown){
            report_retiring=0;FM_Critical_publish();report_wake();
        }else x70_compositor_request_render();
    }
}
void report_ui_hide(void)
{
    while(!__sync_bool_compare_and_swap(&report_retiring,0,1))kernel_sleep_task();
    report_loading=0;report_loading_presented=0;report_loading_frames=0;report_visible=0;FM_Critical_publish();x70_menu_redraw();
    /* Only the worker can publish the next report. Its painter stays absent
     * until a completed display withdrawal has retired the old storage. */
    while(report_retiring)kernel_sleep_task();
    qr_pixels=0;FM_Critical_publish();report_link_release();
}
int report_ui_loading(void)
{
    if(!__sync_bool_compare_and_swap(&report_retiring,0,2))return 0;
    report_loading=1;report_loading_presented=0;report_loading_frames=0;report_loading_frame_fill=0;
    report_visible=1;qr_pixels=0;report_bytes=0;report_total_bytes=0;report_progress_fill=0;
    ++report_revision;++report_progress_revision;FM_Critical_publish();
    report_retiring=0;x70_menu_redraw();FM_LOG(BugReport_Loading_Visible,0,0,0);return 1;
}
void report_ui_progress(void)
{
    unsigned int fill=0;
    if(report_total_bytes){
        fill=report_bytes>=report_total_bytes?REPORT_PROGRESS_WIDTH:
            report_bytes*REPORT_PROGRESS_WIDTH/report_total_bytes;
    }
    if(fill!=report_progress_fill){
        report_progress_fill=fill;++report_progress_revision;FM_Critical_publish();
        if(report_loading&&report_visible)x70_menu_redraw();
    }
}
static void draw(void)
{
    if(report_visible){
        static const unsigned int black[]={0x000000ffu,0x000000ffu,0x000000ffu,0x000000ffu};
        static const unsigned int white[]={0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu};
        unsigned int usb=report_usb_disables_on_exit()!=0;
        x70_osd_image_in_group(X70_SCREEN_FOREGROUND_GROUP,0,0,black,2,2,2,720,480);
#if !defined(XPP_TARGET) && !defined(XP4_TARGET)
        static const struct x70_canvas_hint exit_hint[]={{X70_CANVAS_HINT_BACK,"EXIT"}};
        x70_canvas_help_bar(exit_hint,1);
#endif
        /* The ground beside the panel covers the bar there: white under a
         * QR code, black under the progress bar and a failure. */
        x70_osd_image_in_group(X70_SCREEN_FOREGROUND_GROUP,REPORT_QR_X,0,
            qr_pixels&&!report_loading?white:black,2,2,2,REPORT_QR_SIDE,REPORT_QR_SIDE);
        report_frame_picture.build=report_build;
        report_frame_picture.failure=report_error==-19?"no memory card":error_text;
        report_frame_picture.qr=qr_pixels&&!report_loading?report_link_memory->qr:0;
        report_frame_picture.loading=report_loading;report_frame_picture.usb_hint=usb;report_frame_picture.progress_fill=report_progress_fill;
        picture_progress_revision=report_progress_revision;picture_revision=report_revision*2+usb;
        FM_Critical_publish();
        x70_screen_cache_paint(report_paint_frame);
    }
}
static int visible(void)
{
    /* Complete a native frame without the panel before yielding scanout back
     * to Focal. The frame-complete observer sees the painter withdrawn. */
    return report_visible || report_retiring == 1;
}
static void init(void)
{
    x70_screen_overlay_register_foreground(draw,visible);
    x70_compositor_observe_frame_complete(frame_complete);
}
FM_ON(FM_BootScreenOn, init);
#endif
