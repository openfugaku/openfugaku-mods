/* The X-Processor 4 report's text files and picture (system_text.c), from facts a test chooses. The test reads what
 * this prints (test_system_text.py). usage: system-text manifest|state|tasks|small|picture [recorded|none] */
#include "system_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct FM_ReportIdentity identity = {
    .firmware = "xs10-311",
    .camera = "X-S10",
    .firmware_version = "3.11",
    .mod_version = "1.2.3",
    .build = "1.2.3-0123456",
    .commit = "0123456789abcdef0123456789abcdef01234567",
    .dirty = 1,
};

/* Camera memory: threads of 0x90 bytes from THREADS, then the names. */
enum { THREADS = 0x1000, THREAD_BYTES = 0x90, THREAD_COUNT = 145, NAMES = 0x8000, MEMORY_WORDS = 0x4000 };
static unsigned int memory[MEMORY_WORDS];

static int read_word(unsigned int address, unsigned int *value)
{
    if (address & 3 || address / 4 >= MEMORY_WORDS) return -14;
    *value = memory[address / 4];
    return 0;
}

static unsigned int thread_at(unsigned int i) { return THREADS + i * THREAD_BYTES; }

static void make_threads(void)
{
    for (unsigned int i = 0; i < THREAD_COUNT; i++) {
        unsigned int *thread = memory + thread_at(i) / 4;
        char name[17];
        thread[0] = 0x54485244;
        thread[2] = 0x1a00000 + i;
        thread[3] = 0x1b00000 + i;
        thread[4] = 0x1c00000 + i;
        thread[0x28 / 4] = i == 1 ? 0xfffffff0u : NAMES + i * 16 + (i == 2);   /* unreadable; unaligned */
        thread[0x2c / 4] = i % 32;
        thread[0x30 / 4] = i % 15;
        thread[0x8c / 4] = thread_at((i + 1) % THREAD_COUNT);
        memset(name, 0, sizeof name);
        snprintf(name, sizeof name, "task%u", i);
        memcpy(memory + (NAMES + i * 16) / 4, name, 16);
    }
}

int main(int argc, char **argv)
{
    static char out[16384];
    const char *what = argc > 1 ? argv[1] : "";
    unsigned int length = 0;
    if (argc > 2 && !strcmp(argv[2], "none")) identity.commit = "0000000000000000000000000000000000000000";
    if (!strcmp(what, "manifest")) {
        const struct FM_ReportFile files[] = {
            {"screen.bmp", 0, 691266, 0},
            {"tasks-threadx.txt", 0, 0, "not available on this camera"},
            {"state.json", 0, 12, 0},
        };
        length = FM_ReportManifest_write(out, sizeof out, &identity, 3, 7, FM_REPORT_PICTURE_COMPLETE, files, 3);
        /* The size is exact: one byte less refuses instead of cutting the file. */
        if (FM_ReportManifest_write(out, length + 1, &identity, 3, 7, FM_REPORT_PICTURE_COMPLETE, files, 3) != length ||
            FM_ReportManifest_write(out + 8192, length, &identity, 3, 7, FM_REPORT_PICTURE_COMPLETE, files, 3)) return 3;
    } else if (!strcmp(what, "state")) {
        struct FM_ReportState state = {.ui_mode = 3, .shortcut_enabled = 1};
        if (argc > 3) {
            state.has_uptime = state.has_screen_age = state.has_menu_table = 1;
            state.has_ui_requests = state.has_heap_room = 1;
            state.uptime_ms = 4000000000u;
            state.screen_age_ms = 16;
            state.menu_open = 1;
            state.menu_table = 0x1500770;
            state.menu_row = 2;
            state.ui_requests[1] = 0x80000001u;
            state.heap_room = 1973996;
        }
        length = FM_ReportState_write(out, sizeof out, &identity, &state);
    } else if (!strcmp(what, "tasks") || !strcmp(what, "small")) {
        struct FM_ReportTasks tasks = {
            .first = THREADS, .count = THREAD_COUNT, .has_running = 1, .read_word = read_word,
            .running = {thread_at(3), thread_at(5), thread_at(144), 0},
        };
        make_threads();
        length = FM_ReportTasks_write(out, what[0] == 's' ? 1024 : 15 * 1024, &identity, &tasks);
    } else if (!strcmp(what, "picture")) {
        /* A frame's words are A,B,G,R bytes; rows are farther apart than the frame is wide. */
        static unsigned int same[2 * 4], large[4 * 6];
        unsigned short copy[2 * 2];
        for (int i = 0; i < 8; i++) same[i] = 0xdeadbeef;
        same[0] = 0xff0000ff;                       /* red */
        same[1] = 0x00ff00ff;                       /* green */
        same[4] = 0x0000ffff;                       /* blue */
        same[5] = 0xffffffff;
        FM_ReportPicture_copy(copy, 2, 2, same, 2, 2, 4);
        printf("%04x %04x %04x %04x\n", copy[0], copy[1], copy[2], copy[3]);
        for (int i = 0; i < 24; i++) large[i] = (unsigned int)i << 27;
        FM_ReportPicture_copy(copy, 2, 2, large, 4, 4, 6);
        printf("%u %u %u %u\n", copy[0] >> 11, copy[1] >> 11, copy[2] >> 11, copy[3] >> 11);
        return 0;
    } else {
        return 2;
    }
    if (length != strlen(out)) return 4;
    fwrite(out, 1, length, stdout);
    return length ? 0 : 1;
}
