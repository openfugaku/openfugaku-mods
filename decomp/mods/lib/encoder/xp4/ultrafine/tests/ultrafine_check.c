/* Host check of ULTRAFINE on the X-Processor 4, with each body's facts: which reservations grow, which output record owns a
 * destination, and what the first attempt changes in stock's request. */
#define _GNU_SOURCE
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
#include "x70mod.h"
#include "../../../include/fm_still_jpeg.h"
#include "../../../include/target/fm_ultrafine_port.h"
#include "fm_ultrafine_attempt.h"

enum { MEMORY = 0x20000000, REQUEST = MEMORY + 0x100, TARGET = MEMORY + 0x800, THRESHOLD = MEMORY + 0x900 };
enum { STOCK = 0x12ea000, BASE = XPP_JPEG_OUTPUT_DRAM_END - 0x40000000u + 0x9a5000, DESTINATION = BASE + 0x1000,
       CAPACITY = (JPEG_ULTRA_FINE_FILE_BYTES - 0x1000 - 64) & ~7u };
enum { PRIMARY = XPP_JPEG_OUTPUT_MAIN_MODE, SECOND, PREVIEW };
#define WORD(address) (*(unsigned int *)(unsigned long)(address))

struct record { short frame; unsigned char group, mode; short code; unsigned short reserved; unsigned int payload[7]; };
struct record record_group_object_records[512];
static struct FM_UltrafineAttempt recorded;
static unsigned int reserved = STOCK;
static int selected, first, busy, taken, records;

unsigned int jpeg_output_allocation(void *context, unsigned int operation, int variant, void *slot);
unsigned int jpeg_current_output_allocation(int kind, int format, int aspect);
unsigned int jpeg_owned_output_capacity(unsigned int destination);
void emit_FM_StillJpegTables(const struct FM_StillJpegTables *);

bool FM_StillJpeg_ultrafineSelected(void) { return selected; }
bool FM_StillJpeg_ultrafineWatching(void) { return selected; }
bool FM_StillJpeg_ultrafineFirstAttempt(const struct FM_UltrafineAttempt *attempt) { (void)attempt; return first; }
void FM_StillJpeg_recordUltrafineAttempt(const struct FM_UltrafineAttempt *attempt) { recorded = *attempt; ++records; }
unsigned int record_background_operation_memory_size(void *context, unsigned int operation, int variant, void *slot)
{ (void)context; (void)operation; (void)variant; assert(slot == &reserved); return reserved; }
unsigned int conversion_lookup_buffer_size(int kind, int format, int aspect)
{ (void)kind; (void)format; (void)aspect; return STOCK; }
int jpeg_output_record_take(unsigned int resource, int timeout)
{ assert(resource == XPP_JPEG_OUTPUT_SEMAPHORE && !timeout); taken += !busy; return busy; }
int jpeg_output_record_release(unsigned int resource) { assert(resource == XPP_JPEG_OUTPUT_SEMAPHORE); --taken; return 0; }

static struct record main_record(void)
{
    return (struct record){.frame = 3, .group = 0x2b, .mode = PRIMARY, .code = 1,
                           .payload = {0, BASE, JPEG_ULTRA_FINE_FILE_BYTES, 0, 0, 0, 4}};
}

static unsigned char shot[0x4000];

static unsigned int allocation(unsigned int operation, int variant)
{
    const unsigned char *context = shot;
    return jpeg_output_allocation(&context, operation, variant, &reserved);
}

static void check_reservations(void)
{
    shot[XPP_JPEG_SHOT_FORMAT_OFFSET] = 1, shot[XPP_JPEG_SHOT_ASPECT_OFFSET] = 1;
    assert(allocation(0x2b, PRIMARY) == STOCK && jpeg_current_output_allocation(0, 1, 1) == STOCK);
    selected = 1;
    assert(allocation(0x2b, PRIMARY) == JPEG_ULTRA_FINE_FILE_BYTES);
    assert(allocation(0x2b, SECOND) == JPEG_ULTRA_FINE_FILE_BYTES);
    assert(allocation(0x2b, PREVIEW) == STOCK && allocation(0x2a, PRIMARY) == STOCK);
    shot[XPP_JPEG_SHOT_FORMAT_OFFSET] = 0;
    assert(allocation(0x2b, PRIMARY) == STOCK);
    shot[XPP_JPEG_SHOT_FORMAT_OFFSET] = 1, shot[XPP_JPEG_SHOT_SPECIAL_OFFSET] = 1, shot[XPP_JPEG_SHOT_SPECIAL_KIND_OFFSET] = 1;
    assert(allocation(0x2b, PRIMARY) == STOCK);
    /* A reservation that is not from stock's size table, and none. */
    shot[XPP_JPEG_SHOT_SPECIAL_OFFSET] = 0;
    reserved = STOCK + 8;
    assert(allocation(0x2b, PRIMARY) == STOCK + 8);
    reserved = 0;
    assert(!allocation(0x2b, PRIMARY));
    reserved = STOCK;
    assert(jpeg_current_output_allocation(2, 1, 3) == JPEG_ULTRA_FINE_FILE_BYTES);
    assert(jpeg_current_output_allocation(3, 1, 1) == STOCK && jpeg_current_output_allocation(0, 0, 1) == STOCK);
}

static void check_owner(void)
{
    struct record *record = record_group_object_records;
    assert(!jpeg_owned_output_capacity(DESTINATION));
    *record = main_record();
    assert(jpeg_owned_output_capacity(DESTINATION) == CAPACITY && !taken);
    busy = 1;
    assert(!jpeg_owned_output_capacity(DESTINATION));
    busy = 0;
    assert(!jpeg_owned_output_capacity(DESTINATION + 4) && !jpeg_owned_output_capacity(BASE - 8));
    record->mode = PREVIEW;
    assert(!jpeg_owned_output_capacity(DESTINATION));
    *record = main_record(), record->payload[2] = STOCK;
    assert(!jpeg_owned_output_capacity(DESTINATION));
    record[0] = record[1] = main_record();
    assert(!jpeg_owned_output_capacity(DESTINATION));
    memset(record, 0, 2 * sizeof *record);
    record[1] = main_record();      /* past the table's end */
    assert(!jpeg_owned_output_capacity(DESTINATION));
    record[0] = main_record(), record[1].frame = 0;
    assert(!taken);
}

static unsigned int build(void)
{
    unsigned int args[4] = {REQUEST + 0xa0, 40, 1, 0};
    emit_FM_StillJpegTables(&(struct FM_StillJpegTables){args});
    assert(args[0] == REQUEST + 0xa0 && args[2] == 1);
    return args[1];
}

int main(void)
{
    void *memory = mmap((void *)MEMORY, 0x1000, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(memory == (void *)MEMORY);
    check_reservations();
    check_owner();
    WORD(REQUEST + 0x04) = 10, WORD(REQUEST + 0x08) = 1, WORD(REQUEST + 0x0c) = 1;
    WORD(REQUEST + 0x10) = TARGET, WORD(REQUEST + 0x14) = THRESHOLD, WORD(REQUEST + 0xe4) = 4;
    WORD(REQUEST + 0x28) = 40;      /* history[1].value */
    WORD(REQUEST + 0xa0 + 0x0c) = 6240, WORD(REQUEST + 0xa0 + 0x10) = 4160;
    WORD(REQUEST + 0xa0 + 0x20) = DESTINATION;

    /* A disabled channel, then an attempt that is not the still's first. */
    assert(build() == 40 && !records);
    ((unsigned char *)memory)[0x100 + 0xa0 + 0x35] = 1;
    assert(build() == 40 && records == 1 && !recorded.mode && recorded.scale == 40);
    assert(recorded.kind == 1 && recorded.attempts == 10 && recorded.index == 1 && recorded.tag == 4);
    assert(recorded.width == 6240 && recorded.height == 4160 && recorded.option == 1);
    /* The first attempt, without and with a main allocation. */
    first = 1;
    record_group_object_records[0].mode = PREVIEW;
    assert(build() == 40 && WORD(REQUEST + 0x28) == 40 && !WORD(REQUEST + 0xc8));
    record_group_object_records[0].mode = SECOND;
    assert(build() == FM_ULTRAFINE_SCALE && WORD(REQUEST + 0x28) == FM_ULTRAFINE_SCALE);
    assert(recorded.mode == FM_ULTRAFINE_CHANGED && recorded.scale == FM_ULTRAFINE_SCALE);
    assert(WORD(REQUEST + 0xc8) == CAPACITY && WORD(REQUEST + 0xcc) == CAPACITY);
    assert(WORD(TARGET + 4) == CAPACITY * 9u / 10u && WORD(THRESHOLD) == CAPACITY * 9u / 10u * 95u / 100u);
    selected = 0;
    assert(build() == 40);
    return 0;
}
