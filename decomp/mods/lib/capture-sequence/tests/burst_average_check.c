/* A photo still being developed when the button is pressed: burst.c, with stock and the averaging stubbed.
 * Its addresses are 32 bits wide, so the records and requests live in low memory (Linux only). */
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
void record_frame_open_stock(unsigned int, unsigned int, unsigned int, unsigned int);
#include "../xpp/burst-average/arch/arm32/burst.c"

enum { RECORD = 0x3838, SLOTS = 8 };
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s (phase %u started %u merged %u encoded %u)\n", __LINE__, #condition, \
            report.phase, report.started, report.merged, encoded); exit(1); } } while (0)

static unsigned char *low;
static unsigned int clock_ms = 1000, opened_slot, next_slot, frees, dropped, finalized;
static unsigned int entries[BUFFERS][7];        /* a stock buffer's description: its address second */

unsigned int dispatch_elapsed_milliseconds(unsigned int since) { return clock_ms - since; }
unsigned char *record_of_slot(unsigned int slot) { return low + slot * RECORD; }
unsigned int record_slot_opened(unsigned int back) { CHECK(!back); return opened_slot; }
void record_frame_open_stock(unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    (void)a; (void)b; (void)c; (void)d;
    opened_slot = next_slot++ % SLOTS;
    record_of_slot(opened_slot)[XPP_RECORD_CANCEL_OFFSET] = 0;
}
int still_buffer_alloc(unsigned int pool, unsigned int first, unsigned int order, struct still_buffer *b, unsigned int flag)
{
    unsigned int *const entry = entries[b - buffers];
    (void)pool; (void)first; (void)order; (void)flag;
    entry[1] = 0x40000000u + (unsigned int)(b - buffers) * 0x4000000u;  /* never read */
    b->entry = entry;
    return 1;
}
void still_buffer_free(struct still_buffer *b) { (void)b; ++frees; }
volatile unsigned char info_self_timer_count, input_record_mode[4096];
void *volatile osd_record_state;
unsigned int remaining_shots_index(unsigned int a, unsigned int b, unsigned int c, unsigned int d) { (void)a; (void)b; (void)c; (void)d; return 0; }
unsigned int remaining_shots(void *state, unsigned int index) { (void)state; (void)index; return 100; }
void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags) { (void)code; (void)argument; (void)flags; }
int x70_menu_post(void (*work)(void)) { work(); return 0; }
int (FM_Input_keyFilterRegister)(FM_InputKeyFilterFn filter) { (void)filter; return 0; }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms) { (void)work; (void)ms; return 0; }
FM_CameraStateSnapshot FM_CameraState_read(void)
{
    return (FM_CameraStateSnapshot){.values = {.mode = FM_CAMERA_STATE_REC}, .valid = FM_CAMERA_STATE_MODE};
}
void FM_XppStill_dropFrame(void) { ++dropped; }
void FM_XppStill_keepFrame(void) { --dropped; }
int FM_BurstAverage_transfer(void *context, const struct x70_image_plane *a, const struct x70_image_plane *b,
    const struct x70_image_plane *output, unsigned int a_weight, unsigned int b_weight, int copy)
{ (void)context; (void)a; (void)b; (void)output; (void)a_weight; (void)b_weight; (void)copy; return 0; }
int FM_BurstAverage_placeReference(const struct x70_image_plane *first, unsigned char *work) { (void)first; (void)work; return 0; }
int FM_BurstAverage_place(const struct x70_image_plane *frame, const struct x70_image_plane *output) { (void)frame; (void)output; return IN_PLACE; }

static int wanted(void) { return 1; }
static int plan(struct FM_BurstPlan *p) { *p = (struct FM_BurstPlan){1000, 125}; return 0; }
static void refused(void) { CHECK(0); }
static const struct FM_BurstAverage user = {wanted, plan, refused};

static void open_record(void) { hooked_record_frame_open(1, 0, 0, 0); }
static void observe_record(void)
{
    unsigned char *const request = low + SLOTS * RECORD;
    observe(&(struct FM_StillReached){.request = request, .pixels = request, .width = 6000, .stride = 12000, .height = 4000});
}
/* The encoder's turn; whether the record is cancelled. */
static int encode_record(unsigned int number)
{
    unsigned char *const record = record_of_slot(number % SLOTS);
    unsigned char **const job = (unsigned char **)(low + (SLOTS + 1) * RECORD);
    unsigned int args[4] = {(unsigned int)(uintptr_t)job};
    *job = record;
    CHECK(!FM_BurstAverage_encode(args));
    return record[XPP_RECORD_CANCEL_OFFSET];
}
static void press(void)
{
    CHECK(!key_filter(KEY_S2, 0, FM_INPUT_KEY_PRESS) && report.phase == ARMED);
}

/* `early` photos are open at the press; `late` of them come only after the burst's first frame has opened.
 * `lost`: 1 when an earlier record never reached the encoder. */
static void burst_after(unsigned int early, unsigned int late, unsigned int lost)
{
    unsigned int first = next_slot, own, i;
    dropped = finalized = 0;
    for (i = 0; i < early; ++i) open_record();
    press();
    for (i = 0; i < early - late; ++i) {
        observe_record();
        CHECK(!encode_record(first + i));
    }
    CHECK(report.phase == ARMED && !encoded && !report.merged && !dropped);
    own = next_slot;
    open_record();
    CHECK(report.phase == OPEN && report.started == 1);
    for (; i < early; ++i) {
        observe_record();
        CHECK(!encode_record(first + i));
    }
    CHECK(!encoded && !report.merged && !dropped);
    for (i = 0; report.phase == OPEN; ++i) {
        clock_ms += 200;
        observe_record();
        CHECK(report.merged == i + 1 - lost && encode_record(own + i) && encoded == i + 1);
        open_record();
        CHECK(i < 10);
    }
    observe_record();
    CHECK(finished && !encode_record(own + i) && report.saved == 1);
    CHECK(encoded == report.started && report.discarded == i && report.merged == i + 1 - lost && i > 3 && !report.error);
    clock_ms += 1000;
    watch();
    CHECK(report.phase == IDLE && !buffer_count);
    /* An ordinary photo after it. */
    open_record();
    observe_record();
    CHECK(!encode_record(next_slot - 1) && report.phase == IDLE);
}

int main(void)
{
    low = mmap((void *)0x20000000, (SLOTS + 2) * RECORD, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    CHECK(low == (unsigned char *)0x20000000);
    FM_BurstAverage_use(&user);
    burst_after(0, 0, 0);
    burst_after(1, 0, 0);
    burst_after(3, 0, 0);
    burst_after(1, 1, 0);
    burst_after(3, 2, 0);
    /* A photo that never reached the encoder costs the burst its first frame, nothing else. */
    open_record();
    burst_after(0, 0, 1);
    return 0;
}
