/* SETTINGS_BORROWED_MEMORY: a save takes its memory when its change is made and keeps it until the
 * result is known, so power off finds it there. The real settings, JSON and power off code on the
 * SD card of persistence.c; each case is a process of its own. */
#undef NDEBUG
#include <sys/wait.h>
#include <unistd.h>
#define main persistence
#define FM_Cardio_transferPending no_transfer
#include "persistence.c"
#undef FM_Cardio_transferPending
#undef main

static int blocks, asked, refuse, transfer_pending;
enum { MISALIGNED = 16 };       /* stock's malloc promises no more */

int FM_Cardio_transferPending(void) { return transfer_pending; }

void *x70_malloc(unsigned int bytes)
{
    void *block;
    ++asked;
    if (refuse) return 0;
    if (posix_memalign(&block, 64, bytes + MISALIGNED)) abort();
    memset(block, 0xa5, bytes + MISALIGNED);
    ++blocks;
    return (char *)block + MISALIGNED;
}

void x70_free(void *block)
{
    if (!block) abort();
    free((char *)block - MISALIGNED);
    --blocks;
}

enum { IDLE = 3, NOT_IDLE = 5, SAVE_BLOCKS = 2 };

/* Loaded, then a change while the camera is not idle, where no save starts. */
static int change(void)
{
    x70_settings_runtime.booted = 1;
    exists[0] = 1;
    strcpy(disk[0], "{\"menu\":{\"style\":\"cupertino\"}}");
    REQUIRE(!boot());
    REQUIRE(!blocks);
    frame_policy.field_ce08 = NOT_IDLE;
    style = 3;
    (void)test_request_save(&menu);
    return 0;
}

static int saved(void)
{
    REQUIRE(!FM_NativeSettingsSavePending() && strstr(disk[0], "teenage"));
    REQUIRE(test_save_status(&menu, save_requests) == 1);
    REQUIRE(!blocks);
    return 0;
}

/* The heap refuses everything from the power off event on. */
static int held_at_power_off(void)
{
    REQUIRE(!change());
    pump(1);
    REQUIRE(blocks == SAVE_BLOCKS && !writes);
    pump(100);                          /* still not idle */
    REQUIRE(blocks == SAVE_BLOCKS && !writes);
    refuse = 1;
    asked = 0;
    FM_PowerOffStarting_emit();
    REQUIRE(sleeps > 0 && sleeps < POWER_OFF_POLLS && !asked);
    return saved();
}

/* Power off before the first settings run after the change. */
static int power_off_before_a_run(void)
{
    REQUIRE(!change());
    REQUIRE(!blocks);
    FM_PowerOffStarting_emit();
    REQUIRE(sleeps > 0 && sleeps < POWER_OFF_POLLS);
    return saved();
}

/* The limit (README.md): the same with a heap that has nothing either. Power off is not held up for
 * longer than for any save that cannot progress, and the file keeps its old bytes. */
static int power_off_before_a_run_without_memory(void)
{
    REQUIRE(!change());
    refuse = 1;
    FM_PowerOffStarting_emit();
    REQUIRE(sleeps == POWER_OFF_POLLS && FM_NativeSettingsSavePending() && !writes && !blocks);
    REQUIRE(strstr(disk[0], "cupertino"));
    return 0;
}

/* The same while stock waits to close the SD card: the save fails, and the camera is not held on. */
static int closing_without_memory(void)
{
    int runs = 0;
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    refuse = 1;
    sd_card_closing = 1;
    while (FM_NativeSettingsSavePending() && runs < 2000) { pump(1); ++runs; }
    REQUIRE(runs < 100 && !writes && !blocks && strstr(disk[0], "cupertino"));
    REQUIRE(test_save_status(&menu, save_requests) == -5);
    return 0;
}

/* Another task has the heap, or the JSON workspace, for the first 0.3 s of the same wait: the save is made. */
enum { OTHER_TASK_RUNS = 30 };
static int closing_after_the_heap_is_free(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    refuse = 1;
    sd_card_closing = 1;
    pump(OTHER_TASK_RUNS);
    REQUIRE(FM_NativeSettingsSavePending() && !writes);
    refuse = 0;
    pump(8);
    return saved();
}
static int others_document(const char *text, int length)
{
    (void)text;
    (void)length;
    sd_card_closing = 1;
    pump(OTHER_TASK_RUNS);
    return FM_NativeSettingsSavePending() && !writes;
}
static int closing_after_the_workspace_is_free(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    REQUIRE(x70_json_file_check("{}", 2, others_document) >= 0);
    pump(8);
    return saved();
}

/* Refused for long, the save waits and is asked for on every run; it is never dropped. */
static int refused_then_given(void)
{
    REQUIRE(!change());
    refuse = 1;
    frame_policy.field_ce08 = IDLE;
    pump(200);
    REQUIRE(asked >= 200 && !writes && !blocks);
    REQUIRE(!test_save_status(&menu, save_requests));
    refuse = 0;
    pump(4);
    return saved();
}

/* A change made while another is written keeps the memory for its own save. */
static int change_during_a_write(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    pump(1);
    REQUIRE(FM_cardioActive && blocks == SAVE_BLOCKS);
    refuse = 1;
    style = 4;
    (void)test_request_save(&menu);
    pump(1);
    REQUIRE(writes == 1 && blocks == SAVE_BLOCKS);
    pump(4);
    REQUIRE(writes == 2 && !FM_NativeSettingsSavePending() && !blocks);
    REQUIRE(test_save_status(&menu, save_requests) == 1);
    return 0;
}

/* Every other end of a save gives the memory back: a failed write, the same bytes, no SD card. */
static int other_ends(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    write_failure = 1;
    pump(4);
    REQUIRE(test_save_status(&menu, save_requests) == -5 && !blocks);
    write_failure = 0;
    (void)test_request_save(&menu);
    pump(4);
    REQUIRE(!saved());
    writes = 0;
    (void)test_request_save(&menu);
    pump(4);
    REQUIRE(!writes && !saved());
    frame_policy.field_ce08 = NOT_IDLE;
    style = 4;
    (void)test_request_save(&menu);
    pump(1);
    REQUIRE(blocks == SAVE_BLOCKS);
    card = 0;
    pump(8);
    REQUIRE(!FM_NativeSettingsSavePending() && !blocks);
    return 0;
}

/* A write that failed by its time limit may still be read from by stock: the buffer stays until it is not.
 * That can be never: no run is scheduled for it, and the first one after the return gives it back. */
static int write_timed_out(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    write_failure = 1;
    transfer_pending = 1;
    pump(4);
    REQUIRE(test_save_status(&menu, save_requests) == -5 && !FM_NativeSettingsSavePending());
    REQUIRE(blocks == 1 && !x70_settings_pending() && !x70_settings_host_pending());
    x70_settings_host_reset_schedules();
    pump(100);
    REQUIRE(blocks == 1 && !x70_settings_host_schedules());
    sleeps = 0;
    FM_PowerOffStarting_emit();
    REQUIRE(!sleeps);
    /* A later write that ends well does not end the lost one. */
    write_failure = 0;
    style = 4;
    (void)test_request_save(&menu);
    pump(4);
    REQUIRE(test_save_status(&menu, save_requests) == 1 && blocks == 1);
    transfer_pending = 0;
    x70_settings_run();
    REQUIRE(!blocks && !x70_settings_pending());
    style = 3;
    write_failure = 0;
    (void)test_request_save(&menu);
    pump(4);
    return saved();
}

/* Another job's transfer says nothing about a write that ended well. */
static int another_transfer(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    transfer_pending = 1;
    pump(4);
    return saved();
}

/* cardio's rule for a write source, with blocks that start 16 bytes past a line. */
static int write_source_aligned(void)
{
    REQUIRE(!change());
    frame_policy.field_ce08 = IDLE;
    pump(1);
    REQUIRE(FM_cardioActive && FM_cardioActive->buffer);
    REQUIRE((uintptr_t)FM_cardioActive->buffer % 64 == 0);
    pump(4);
    return saved();
}

static int run(const char *name, int (*check)(void), int scenario)
{
    char number[8];
    char *arguments[] = {(char *)(uintptr_t)name, number, 0};
    int status;
    pid_t child;
    snprintf(number, sizeof number, "%d", scenario);
    fflush(0);
    child = fork();
    if (!child) {
        if (!check && !freopen("/dev/null", "w", stdout)) _exit(3);
        status = check ? check() : persistence(2, arguments);
        fflush(0);
        /* Nothing pending: nothing borrowed. */
        if (!status && !FM_NativeSettingsSavePending() && !stopped && blocks) status = 4;
        _exit(status);
    }
    if (child < 0 || waitpid(child, &status, 0) != child) return 1;
    if (!status) return 0;
    fprintf(stderr, "%s %d: status %#x\n", name, scenario, (unsigned int)status);
    return 1;
}

int main(void)
{
    /* The scenarios of test_persistence.py that need no file or argument. */
    static const int scenarios[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
        23, 24, 25, 26, 27, 28, 29, 30, 33, 34, 35, 36, 37, 39, 40, 41, 48, 49, 50, 51, 53, 54, 55, 58, 59, 60, 61,
        62, 63, 64, 76, 77, 78, 82, 83, 84, 91, 92, 93, 94, 95};
    int failed = 0;
    failed += run("held at power off", held_at_power_off, 0);
    failed += run("power off before a run", power_off_before_a_run, 0);
    failed += run("power off before a run, no memory", power_off_before_a_run_without_memory, 0);
    failed += run("closing, no memory", closing_without_memory, 0);
    failed += run("closing, the heap is free later", closing_after_the_heap_is_free, 0);
    failed += run("closing, the workspace is free later", closing_after_the_workspace_is_free, 0);
    failed += run("refused, then given", refused_then_given, 0);
    failed += run("a change during a write", change_during_a_write, 0);
    failed += run("other ends", other_ends, 0);
    failed += run("a write that timed out", write_timed_out, 0);
    failed += run("another job's transfer", another_transfer, 0);
    failed += run("write source aligned", write_source_aligned, 0);
    for (unsigned int i = 0; i < sizeof scenarios / sizeof scenarios[0]; ++i)
        failed += run("scenario", 0, scenarios[i]);
    return failed != 0;
}
