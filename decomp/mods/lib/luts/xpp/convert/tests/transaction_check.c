#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "../notify.c"
#include "../convert.c"

enum Fault { OK, ACQUIRE, SLOT_BUSY, SLOT_HELD, SLOT_SLOW, TABLES, TABLES_SLOW, TABLES_CANCEL, NO_PACK, FULL, CANCEL, REMOVE, COMMIT_ACK_LOST, VERIFY, DELETE, EXISTS };
static enum Fault fault;
static const char *fault_name;
static FM_CardioMedium mounted;
static unsigned references, acquisitions, releases, table_polls, pack_named;
static bool slot_failed;     /* the loader's FAILED state, kept until its step after the release */
static const struct FM_LutConvertTables tables;
static unsigned transaction_started, transaction_ended, refresh, writes;
static struct {
    const char *name;
    char data[FM_LUT_MODEL_LIVE_BYTES];
    int bytes, exists;
} files[] = {
    {"LOOK.CUB", "cube", 4, 1},
    {"LOOK.LCJ", "", 0, 0},
    {"LOOK.LT0", "", 0, 0}, {"LOOK.LT1", "", 0, 0},
    {"LOOK.LT2", "", 0, 0}, {"LOOK.LT3", "", 0, 0},
    {"LOOK.LUT", "", 0, 0}, {"LOOK.LU4", "", 0, 0},
    {"LOOK.JS4", "", 0, 0}, {"LOOK.JSN", "", 0, 0},
    {"LOOK.LT4", "", 0, 0}, {"LOOK.LT5", "", 0, 0},
    {"LOOK.LVN", "", 0, 0}, {"LOOK.LV4", "", 0, 0},
};
#define FILE_COUNT (sizeof files / sizeof files[0])

volatile unsigned char ui_mode = 3;

int FM_Extension_acquire(enum FM_Extension extension)
{
    assert(extension == FM_EXTENSION_LUTS_XPP_CONVERT && !references && !slot_failed);
    ++acquisitions;
    if (fault == ACQUIRE)
        return FM_EXTENSION_ERROR_UNSAFE;
    ++references;
    table_polls = 0;
    return 0;
}
void FM_Extension_release(enum FM_Extension extension)
{
    assert(extension == FM_EXTENSION_LUTS_XPP_CONVERT && references == 1);
    --references;
    ++releases;
}
FM_ExtensionState FM_extensionState(void)
{
    FM_ExtensionState state = {0};
    unsigned char *status = &state.status[FM_EXTENSION_LUTS_XPP_CONVERT];
    if (!references) {
        *status = slot_failed ? FM_EXTENSION_FAILED : FM_EXTENSION_UNLOADED;
        slot_failed = false;
        return state;
    }
    *status = ++table_polls < 3 ? FM_EXTENSION_LOADING : FM_EXTENSION_LOADED;
    if (fault == TABLES_SLOW || fault == SLOT_SLOW)
        *status = FM_EXTENSION_LOADING;
    if (fault == TABLES_CANCEL) {
        *status = FM_EXTENSION_LOADING;
        if (table_polls == 3)
            FM_LutConvert_cancel();
    }
    /* Another extension is in the slot: for the first two loads, for good, or
     * for one load before a retry that never finishes. */
    if (table_polls >= 3 && (fault == SLOT_HELD || (fault == SLOT_BUSY && acquisitions < 3) ||
                             (fault == SLOT_SLOW && acquisitions < 2))) {
        slot_failed = true;
        *status = FM_EXTENSION_FAILED;
        state.error[FM_EXTENSION_LUTS_XPP_CONVERT] = FM_EXTENSION_ERROR_MEMORY;
    }
    if (fault == TABLES || (fault == NO_PACK && !pack_named)) {
        *status = FM_EXTENSION_FAILED;
        state.error[FM_EXTENSION_LUTS_XPP_CONVERT] =
            fault == TABLES ? FM_EXTENSION_ERROR_IMAGE : FM_EXTENSION_ERROR_NO_PACK;
    }
    return state;
}
const void *FM_Extension_exports(enum FM_Extension extension)
{
    assert(extension == FM_EXTENSION_LUTS_XPP_CONVERT && references == 1);
    return &tables;
}
int FM_Extension_setDefaultPack(const char *path)
{
    assert(!strcmp(path, "/lib/EXTENSIO.BIN"));
    pack_named = 1;
    return 0;
}

static unsigned int fileIndex(const char *folder, const char *name)
{
    assert(!strcmp(folder, "FUJIMOD\\LUTS"));
    for (unsigned int i = 0; i < FILE_COUNT; ++i)
        if (!strcmp(files[i].name, name))
            return i;
    abort();
}

static int injection(enum Fault type, const char *name)
{
    return fault == type && !strcmp(name, fault_name);
}

int FM_Cardio_listAll(struct FM_CardioJob *job, const char *folder, const char *pattern,
                        struct FM_CardioEntry *entries, int capacity)
{
    assert(!strcmp(folder, "FUJIMOD\\LUTS") && !strcmp(pattern, "*.*"));
    assert(capacity >= (int)FILE_COUNT);
    job->count = 0;
    for (unsigned int i = 0; i < FILE_COUNT; ++i) {
        if (!files[i].exists)
            continue;
        struct FM_CardioEntry *entry = &entries[job->count++];
        strcpy(entry->name, files[i].name);
        entry->attributes = 0;
        entry->bytes = files[i].bytes;
    }
    job->seen = job->count;
    job->state = FM_CARDIO_DONE;
    job->status = job->lost = 0;
    return 0;
}

int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder, const char *name,
                       char *buffer, int length, unsigned int offset)
{
    unsigned int i = fileIndex(folder, name);
    assert(files[i].exists && length > 0 && offset + (unsigned int)length <= (unsigned int)files[i].bytes);
    memcpy(buffer, files[i].data + offset, (unsigned int)length);
    job->length = length;
    job->state = FM_CARDIO_DONE;
    job->status = job->lost = 0;
    return 0;
}

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name,
                    char *buffer, int capacity)
{
    unsigned int i = fileIndex(folder, name);
    assert(capacity > files[i].bytes);
    int status = FM_Cardio_readAt(job, folder, name, buffer, files[i].bytes, 0);
    if (injection(VERIFY, name))
        buffer[job->length - 1] ^= 1;
    buffer[job->length] = 0;
    return status;
}

int FM_Cardio_writeChecked(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                             char *buffer, int length, int (*proceed)(struct FM_CardioJob *),
                             void (*closing)(struct FM_CardioJob *))
{
    (void)closing;
    unsigned int i = fileIndex(folder, name);
    assert(medium == mounted);
    assert(i != 0 && (i == 1 || files[1].exists));
    assert(!files[i].exists && length > 0 && length <= (int)sizeof files[i].data);
    ++writes;
    if (injection(CANCEL, name))
        FM_LutConvert_cancel();
    job->lost = job->status = job->handle = 0;
    if (!proceed(job)) {
        job->state = FM_CARDIO_FAILED;
        job->status = FM_CARDIO_CANCELED;
        return 0;
    }
    files[i].exists = 1;
    job->handle = 5;
    if (injection(FULL, name)) {
        job->state = FM_CARDIO_FAILED;
        job->status = LUTS_XPP_CONVERT_STORAGE_WRITE_FULL_STATUS;
        files[i].bytes = 0;
        return 0;
    }
    memcpy(files[i].data, buffer, (unsigned int)length);
    files[i].bytes = length;
    job->state = FM_CARDIO_DONE;
    if (injection(REMOVE, name))
        ++mounted;
    return 0;
}

int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name)
{
    unsigned int i = fileIndex(folder, name);
    assert(i != 0 && files[i].exists && medium == mounted);
    if (injection(DELETE, name)) {
        fault = OK;
        job->state = FM_CARDIO_FAILED;
        job->status = FM_CARDIO_TIMED_OUT;
        return 0;
    }
    files[i].exists = 0;
    job->state = FM_CARDIO_DONE;
    job->status = job->lost = 0;
    if (injection(COMMIT_ACK_LOST, name)) {
        job->state = FM_CARDIO_FAILED;
        job->status = FM_CARDIO_TIMED_OUT;
    }
    return 0;
}

volatile int FM_cardioHold;
int FM_Cardio_transferPending(void) { return 0; }
int FM_Cardio_busy(void) { return 0; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return mounted; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium bound)
{
    return mounted == bound ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_STALE_MEDIUM;
}

static int now = 5000;
int dispatch_elapsed_milliseconds(int start_ticks) { return now - start_ticks; }
int x70_lifetime_stopping(void) { return 0; }
int x70_lifetime_drain_register(struct x70_lifetime_drain *drain) { (void)drain; return 0; }
void *x70_malloc(unsigned int bytes) { return malloc(bytes); }
void x70_free(void *block) { free(block); }
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void))
{
    (void)timer;
    (void)id;
    (void)ms;
    (void)callback;
    return 0;
}
int x70_timer_stop(struct x70_timer *timer) { (void)timer; return 0; }
bool FM_Tasks_start(const struct FM_TaskConfig *config, FM_TaskId *task)
{
    (void)config;
    *task = 254;
    return true;
}
bool FM_Tasks_wake(FM_TaskId task) { (void)task; return true; }
bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds) { (void)task; (void)milliseconds; now += FM_WATCHDOG_WAKE_MS; return true; }

void FM_LutScan_conversionBegin(void) { ++transaction_started; }
void FM_LutScan_conversionEnd(int rescan) { ++transaction_ended; refresh = (unsigned int)rescan; }

struct FM_LutConvertModel { unsigned int fed; };
size_t FM_LutConvertModel_partSize(enum FM_LutModelPart part)
{
    return part == FM_LUT_MODEL_STATE ? sizeof(struct FM_LutConvertModel) : 1;
}
size_t FM_LutConvertModel_size(void) { return sizeof(struct FM_LutConvertModel) + 3; }

struct FM_LutConvertModel *FM_LutConvertModel_begin(void *storage, const struct FM_LutConvertTables *given,
                                                    unsigned int input,
                                                    const char *stem)
{
    assert(given == &tables && input == LUT_INPUT_REC709 && !strcmp(stem, "LOOK"));
    struct FM_LutConvertModel *model = storage;
    model->fed = 0;
    return model;
}

struct FM_LutConvertModel *FM_LutConvertModel_beginParts(void *const parts[FM_LUT_MODEL_PARTS],
                                                         const struct FM_LutConvertTables *given,
                                                         unsigned int input, const char *stem)
{
    return FM_LutConvertModel_begin(parts[FM_LUT_MODEL_STATE], given, input, stem);
}

enum FM_LutConvertResult FM_LutConvertModel_step(struct FM_LutConvertModel *model)
{
    return model->fed ? FM_LUT_CONVERT_DONE : FM_LUT_CONVERT_READ;
}
unsigned int FM_LutConvertModel_readOffset(const struct FM_LutConvertModel *model)
{
    assert(!model->fed);
    return 0;
}
void FM_LutConvertModel_feed(struct FM_LutConvertModel *model, const char *data,
                             unsigned int bytes, int eof)
{
    assert(eof && bytes == 4 && !memcmp(data, "cube", 4));
    model->fed = 1;
}
unsigned int FM_LutConvertModel_percent(const struct FM_LutConvertModel *model)
{
    return model->fed ? 100 : 0;
}
struct FM_LutConvertFiles FM_LutConvertModel_files(const struct FM_LutConvertModel *model,
                                                   unsigned int base)
{
    assert(model->fed && base < 2);
    static const char live_header[2][FM_LUT_MODEL_LIVE_HEADER_BYTES] = {"LVN1-100", "LVN1-400"};
    static const char live_nodes[FM_LUT_MODEL_LIVE_BYTES - FM_LUT_MODEL_LIVE_HEADER_BYTES] = "Live nodes";
    return (struct FM_LutConvertFiles){
        .recipe = base ? "Recipe 400" : "Recipe 100", .recipe_bytes = 10,
        .companion_header = "0123456789ABCDEF",
        .companion_nodes = base ? "Table 400" : "Table 100",
        .companion_bytes = FM_LUT_MODEL_HEADER_BYTES + 9,
        .live_header = live_header[base], .live_nodes = live_nodes,
    };
}

static enum FM_LutConversionState run(enum Fault failure, const char *name)
{
    struct lut_entry entry = {.path = "LOOK", .input = LUT_INPUT_REC709,
                              .status = LUT_NOT_PREPARED};
    mounted = 1;
    fault = failure;
    fault_name = name;
    table_polls = pack_named = acquisitions = releases = 0;
    slot_failed = false;
    const int started = now;
    writes = transaction_started = transaction_ended = refresh = 0;
    for (unsigned int i = 1; i < FILE_COUNT; ++i)
        files[i].exists = 0;
    if (fault == EXISTS)
        files[fileIndex("FUJIMOD\\LUTS", name)].exists = 1;
    assert(FM_LutConvert_start(&entry) == 0);
    assert(transaction_started == 1 && !transaction_ended);
    FM_LutConvertProbe.state = FM_run();
    assert(transaction_ended == 1 && !references);
    assert(releases == acquisitions - (fault == ACQUIRE));
    assert(now - started < FM_TABLES_WAIT_MS + 2 * FM_WATCHDOG_WAKE_MS);
    return FM_LutConvert_status().state;
}

static void expect_published(void)
{
    for (unsigned int i = 1; i < FILE_COUNT; ++i)
        assert(files[i].exists == (i != 1 && strncmp(files[i].name + 5, "LT", 2) != 0));
    assert(!memcmp(files[6].data, "0123456789ABCDEFTable 100", 25));
    assert(!memcmp(files[9].data, "Recipe 100", 10));
    assert(!memcmp(files[12].data, "LVN1-100", 8));
    assert(!memcmp(files[13].data, "LVN1-400", 8));
}

static void expect_clean(void)
{
    for (unsigned int i = 1; i < FILE_COUNT; ++i)
        assert(!files[i].exists);
}

int main(void)
{
    assert(run(OK, "") == FM_LUT_CONVERSION_DONE && refresh && writes == 13);
    expect_published();

    assert(run(NO_PACK, "") == FM_LUT_CONVERSION_DONE && pack_named && writes == 13);
    assert(run(ACQUIRE, "") == FM_LUT_CONVERSION_FAILED && !refresh && !writes);
    assert(acquisitions == 1 && !table_polls && !pack_named);
    assert(!strcmp(FM_LutConvert_status().error, "LUT converter files unreadable."));
    expect_clean();
    assert(run(SLOT_BUSY, "") == FM_LUT_CONVERSION_DONE && refresh && writes == 13 && acquisitions == 3);
    expect_published();
    assert(run(SLOT_HELD, "") == FM_LUT_CONVERSION_FAILED && !refresh && !writes && acquisitions > 3);
    assert(!strcmp(FM_LutConvert_status().error, "Available memory too low."));
    expect_clean();
    assert(run(SLOT_SLOW, "") == FM_LUT_CONVERSION_FAILED && !refresh && !writes && acquisitions == 2);
    assert(!strcmp(FM_LutConvert_status().error, "Available memory too low."));
    expect_clean();
    assert(run(TABLES, "") == FM_LUT_CONVERSION_FAILED && !refresh && !writes);
    assert(!strcmp(FM_LutConvert_status().error, "LUT converter files unreadable."));
    expect_clean();
    assert(run(TABLES_SLOW, "") == FM_LUT_CONVERSION_FAILED && !refresh && !writes);
    assert(!strcmp(FM_LutConvert_status().error, "LUT converter files unreadable."));
    expect_clean();
    assert(run(TABLES_CANCEL, "") == FM_LUT_CONVERSION_CANCELLED && !refresh && !writes);
    expect_clean();

    assert(run(FULL, "LOOK.LV4") == FM_LUT_CONVERSION_FAILED && !refresh && writes == 13);
    assert(!strcmp(FM_LutConvert_status().error, "SD card full."));
    expect_clean();

    const char *const live_files[] = {"LOOK.LT4", "LOOK.LT5", "LOOK.LVN", "LOOK.LV4"};
    for (unsigned int i = 0; i < 4; ++i) {
        assert(run(CANCEL, live_files[i]) == FM_LUT_CONVERSION_CANCELLED && !refresh);
        expect_clean();
        assert(run(VERIFY, live_files[i]) == FM_LUT_CONVERSION_FAILED && !refresh);
        expect_clean();
        assert(run(REMOVE, live_files[i]) == FM_LUT_CONVERSION_FAILED && refresh);
        assert(!strcmp(FM_LutConvert_status().error, "SD card removed."));
        assert(files[1].exists && files[fileIndex("FUJIMOD\\LUTS", live_files[i])].exists);
        assert(run(EXISTS, live_files[i]) == FM_LUT_CONVERSION_FAILED && !refresh && !writes);
        assert(files[fileIndex("FUJIMOD\\LUTS", live_files[i])].exists);
    }

    for (unsigned int i = 0; i < 2; ++i) {
        assert(run(DELETE, live_files[i]) == FM_LUT_CONVERSION_FAILED && !refresh);
        expect_clean();
    }

    assert(run(COMMIT_ACK_LOST, "LOOK.LCJ") == FM_LUT_CONVERSION_FAILED && refresh && writes == 13);
    expect_published();

    puts("LUT conversion transaction passed");
}
