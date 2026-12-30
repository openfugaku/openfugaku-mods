/* The text files and the picture of an X-Processor 4 report (system_text.h). */
#include "system_text.h"

#include "fm_json.h"

#include <string.h>

static const char NO_COMMIT[] = "not recorded in this build";

static void member(struct x70_json_writer *json, const char *key)
{
    x70_json_text(json, ",\n  \"");
    x70_json_text(json, key);
    x70_json_text(json, "\": ");
}

static void text_member(struct x70_json_writer *json, const char *key, const char *value)
{
    member(json, key);
    x70_json_quote(json, value, 128);
}

static void number_member(struct x70_json_writer *json, const char *key, int known, unsigned int value)
{
    member(json, key);
    if (known) x70_json_uint64(json, value);
    else x70_json_text(json, "null");
}

static void hex_digits(char *out, unsigned int value)
{
    for (int digit = 0; digit < 8; digit++) out[digit] = "0123456789abcdef"[value >> (28 - 4 * digit) & 15];
}

static void hex_text(struct x70_json_writer *json, unsigned int value)
{
    char digits[11] = "0x";
    hex_digits(digits + 2, value);
    x70_json_quote(json, digits, sizeof digits);
}

static void identity_members(struct x70_json_writer *json, const struct FM_ReportIdentity *identity)
{
    int recorded = 0;
    for (const char *digit = identity->commit; *digit; digit++) recorded |= *digit != '0';
    text_member(json, "firmware", identity->firmware);
    text_member(json, "camera", identity->camera);
    text_member(json, "firmware_version", identity->firmware_version);
    text_member(json, "mod_version", identity->mod_version);
    text_member(json, "build", identity->build);
    text_member(json, "commit", recorded ? identity->commit : NO_COMMIT);
    member(json, "dirty");
    x70_json_text(json, identity->dirty ? "true" : "false");
    text_member(json, "os", "ThreadX SMP");
    text_member(json, "arch", "Cortex-A7 (Quad-Core)");
}

const char *FM_ReportPicture_text(enum FM_ReportPicture picture)
{
    switch (picture) {
    case FM_REPORT_PICTURE_COMPLETE: return "complete";
    case FM_REPORT_PICTURE_CHANGED: return "the screen changed while it was copied";
    case FM_REPORT_PICTURE_NO_FRAME: return "the rear screen has drawn nothing yet";
    default: return "not enough memory for a copy of the screen";
    }
}

static unsigned int finish(struct x70_json_writer *json)
{
    int length;
    x70_json_text(json, "\n}\n");
    length = x70_json_finish(json);
    return length < 0 ? 0 : (unsigned int)length;
}

unsigned int FM_ReportManifest_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                     unsigned int ui_mode, unsigned int number, enum FM_ReportPicture picture,
                                     const struct FM_ReportFile *files, unsigned int file_count)
{
    struct x70_json_writer json = X70_JSON_WRITER(out, (int)capacity);
    x70_json_text(&json, "{\n  \"format_version\": 1");
    identity_members(&json, identity);
    number_member(&json, "ui_mode", 1, ui_mode);
    number_member(&json, "report_number", 1, number);
    text_member(&json, "picture", FM_ReportPicture_text(picture));
    /* The page that reads reports checks every listed file against the archive, so the manifest does not list
     * itself, and what is missing has its own list. */
    for (int missing = 0; missing < 2; missing++) {
        const char *separator = "\n    ";
        member(&json, missing ? "unavailable" : "files");
        x70_json_text(&json, "[");
        for (unsigned int i = 0; i < file_count; i++) {
            if ((files[i].unavailable != 0) != missing) continue;
            x70_json_text(&json, separator);
            x70_json_text(&json, "{\"path\": ");
            x70_json_quote(&json, files[i].path, 100);
            if (missing) {
                x70_json_text(&json, ", \"reason\": ");
                x70_json_quote(&json, files[i].unavailable, 100);
            } else {
                x70_json_text(&json, ", \"bytes\": ");
                x70_json_uint64(&json, files[i].bytes);
                x70_json_text(&json, ", \"status\": 0");
            }
            x70_json_text(&json, "}");
            separator = ",\n    ";
        }
        x70_json_text(&json, "\n  ]");
    }
    return finish(&json);
}

unsigned int FM_ReportState_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                  const struct FM_ReportState *state)
{
    struct x70_json_writer json = X70_JSON_WRITER(out, (int)capacity);
    x70_json_text(&json, "{\n  \"format_version\": 2");
    identity_members(&json, identity);
    number_member(&json, "ui_mode", 1, state->ui_mode);
    number_member(&json, "shortcut_enabled", 1, state->shortcut_enabled != 0);
    number_member(&json, "uptime_ms", state->has_uptime, state->uptime_ms);
    number_member(&json, "screen_age_ms", state->has_screen_age, state->screen_age_ms);
    member(&json, "menu");
    x70_json_text(&json, "{\"open\": ");
    x70_json_uint64(&json, state->menu_open);
    x70_json_text(&json, ", \"table\": ");
    if (state->has_menu_table) hex_text(&json, state->menu_table);
    else x70_json_text(&json, "null");
    x70_json_text(&json, ", \"row\": ");
    if (state->has_menu_table) x70_json_uint64(&json, state->menu_row);
    else x70_json_text(&json, "null");
    x70_json_text(&json, ", \"mod_status\": ");
    x70_json_uint64(&json, state->mod_menu_status);
    x70_json_text(&json, "}");
    member(&json, "ui_requests");
    if (state->has_ui_requests) {
        x70_json_text(&json, "[");
        hex_text(&json, state->ui_requests[0]);
        x70_json_text(&json, ", ");
        hex_text(&json, state->ui_requests[1]);
        x70_json_text(&json, "]");
    } else {
        x70_json_text(&json, "null");
    }
    number_member(&json, "stock_heap_room", state->has_heap_room, state->heap_room);
    return finish(&json);
}

/* ThreadX's TX_THREAD on these kernels, in words from its start ("THRD"); read on the X-T3 5.11 and the
 * X-S10 3.11, whose _tx_thread_create is the same code. */
enum {
    THREAD_ID = 0x00,
    THREAD_STACK_POINTER = 0x08,
    THREAD_STACK_START = 0x0c,
    THREAD_STACK_END = 0x10,
    THREAD_NAME = 0x28,
    THREAD_PRIORITY = 0x2c,
    THREAD_STATE = 0x30,
    THREAD_NEXT = 0x8c,
    THREAD_MAGIC = 0x54485244,      /* the word "THRD" */
    THREAD_LIMIT = 512,
    ROW_BYTES = 80,
};

/* TX_READY .. TX_MUTEX_SUSP */
static const char *const state_names[] = {
    "ready", "completed", "terminated", "suspended", "sleeping", "queue", "semaphore",
    "event", "block", "bytes", "io", "file", "tcp", "mutex",
};

struct lines {
    char *out;
    unsigned int length, capacity;
};

static int line_add(struct lines *lines, const char *text, unsigned int length)
{
    if (lines->length + length >= lines->capacity) return 0;
    memcpy(lines->out + lines->length, text, length);
    lines->length += length;
    lines->out[lines->length] = 0;
    return 1;
}

static unsigned int decimal(char *out, unsigned int value)
{
    char digits[10];
    unsigned int count = 0, length = 0;
    do digits[count++] = (char)('0' + value % 10); while (value /= 10);
    while (count) out[length++] = digits[--count];
    return length;
}

static void column_hex(char *row, unsigned int column, unsigned int value)
{
    row[column] = '0';
    row[column + 1] = 'x';
    hex_digits(row + column + 2, value);
}

/* The name's printable start; a name pointer that leads nowhere readable gives "?". */
static void column_name(char *row, const struct FM_ReportTasks *tasks, unsigned int address)
{
    unsigned int word = 0, length = 0;
    while (length < 16) {
        unsigned int at = address + length, character;
        if ((!length || !(at & 3)) && tasks->read_word(at & ~3u, &word)) break;
        character = word >> 8 * (at & 3) & 255;
        if (character < 32 || character > 126) break;
        row[length++] = (char)character;
    }
    if (!length) row[0] = '?';
}

static const char HEADINGS[] = "NAME             STATE      PRI CORE SP         STACK_START STACK_END\n";
enum { AT_STATE = 17, AT_PRIORITY = 28, AT_CORE = 32, AT_POINTER = 37, AT_START = 48, AT_END = 60, AT_NEWLINE = 70 };

unsigned int FM_ReportTasks_write(char *out, unsigned int capacity, const struct FM_ReportIdentity *identity,
                                  const struct FM_ReportTasks *tasks)
{
    struct lines lines = {out, 0, capacity};
    unsigned int thread = tasks->first, listed = 0;
    char row[ROW_BYTES];
    if (!capacity) return 0;
    out[0] = 0;
    if (!line_add(&lines, "THREADX SMP TASKS, ", 19) ||
        !line_add(&lines, identity->camera, (unsigned int)strlen(identity->camera)) || !line_add(&lines, " ", 1) ||
        !line_add(&lines, identity->firmware_version, (unsigned int)strlen(identity->firmware_version)) ||
        !line_add(&lines, "\n", 1) || !line_add(&lines, HEADINGS, sizeof HEADINGS - 1)) return 0;
    /* The last line always has room. */
    lines.capacity = capacity > ROW_BYTES ? capacity - ROW_BYTES : 0;
    while (thread && !(thread & 3) && listed < THREAD_LIMIT) {
        unsigned int magic, pointer, start, end, name, priority, state, next;
        if (tasks->read_word(thread + THREAD_ID, &magic) || magic != THREAD_MAGIC ||
            tasks->read_word(thread + THREAD_STACK_POINTER, &pointer) ||
            tasks->read_word(thread + THREAD_STACK_START, &start) ||
            tasks->read_word(thread + THREAD_STACK_END, &end) || tasks->read_word(thread + THREAD_NAME, &name) ||
            tasks->read_word(thread + THREAD_PRIORITY, &priority) ||
            tasks->read_word(thread + THREAD_STATE, &state) || tasks->read_word(thread + THREAD_NEXT, &next)) break;
        memset(row, ' ', sizeof row);
        column_name(row, tasks, name);
        if (state < sizeof state_names / sizeof *state_names)
            memcpy(row + AT_STATE, state_names[state], strlen(state_names[state]));
        else decimal(row + AT_STATE, state);
        if (priority < 1000) decimal(row + AT_PRIORITY, priority);
        else row[AT_PRIORITY] = '?';
        row[AT_CORE] = tasks->has_running ? '-' : '?';
        for (unsigned int core = 0; tasks->has_running && core < 4; core++)
            if (tasks->running[core] == thread) row[AT_CORE] = (char)('0' + core);
        column_hex(row, AT_POINTER, pointer);
        column_hex(row, AT_START, start);
        column_hex(row, AT_END, end);
        row[AT_NEWLINE] = '\n';
        if (!line_add(&lines, row, AT_NEWLINE + 1)) break;
        listed++;
        thread = next;
        if (thread == tasks->first) break;
    }
    lines.capacity = capacity;
    {
        unsigned int length = decimal(row, listed);
        memcpy(row + length, " of ", 4);
        length += 4;
        length += decimal(row + length, tasks->count);
        memcpy(row + length, " tasks\n", 7);
        if (!line_add(&lines, row, length + 7)) return 0;
    }
    return lines.length;
}

void FM_ReportPicture_copy(unsigned short *out, unsigned int width, unsigned int height, const unsigned int *pixels,
                           unsigned int frame_width, unsigned int frame_height, unsigned int frame_stride)
{
    /* 16.16 steps: a frame of the picture's own size copies pixel for pixel. */
    unsigned int across = (frame_width << 16) / width, down = (frame_height << 16) / height;
    for (unsigned int y = 0; y < height; y++) {
        const unsigned int *row = pixels + (y * down >> 16) * frame_stride;
        unsigned int at = 0;
        for (unsigned int x = 0; x < width; x++, at += across) {
            unsigned int pixel = row[at >> 16];
            *out++ = (unsigned short)((pixel >> 27) << 11 | (pixel >> 18 & 63) << 5 | (pixel >> 11 & 31));
        }
    }
}
