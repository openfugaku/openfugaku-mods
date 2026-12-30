#ifdef __arm__
#pragma GCC target("general-regs-only")
#endif

#include <stdint.h>
#include <string.h>

#include "notify.h"
#include "fm_cardio.h"
#include "fm_extension.h"
#include "fm_lut_convert.h"
#include "fm_lut_convert_model.h"
#include "../../include/fm_lut_journal.h"
#include "fm_tasks.h"
#include "../../include/lut_catalog.h"
#ifndef LUTS_XPP_CONVERT_STORAGE_WRITE_FULL_STATUS
#include "luts_xpp_convert_target.generated.h"
#endif
#include "x70mod.h"

enum {
    FM_READ_BYTES = FM_LUT_MODEL_READ_BYTES,
    FM_IO_BYTES = (FM_LUT_MODEL_LIVE_BYTES + 64) & ~63,
    FM_HEAP_LIMIT = 512 * 1024,
    FM_CARDIO_WAIT_MS = 4500,
    FM_WATCHDOG_WAKE_MS = 200,
    FM_TABLES_WAIT_MS = 15000,
    FM_TABLES_RETRY_MS = 500,
    FM_FILES = FM_LUT_JOURNAL_FILES,
    FM_LIST_FILES = FM_LUT_CATALOG_FILE_LIMIT,
    FM_NON_FILE = 0x18,
    FM_IO_TIMEOUT = -110,
    FM_IO_REFUSED = -16,
    FM_IO_FULL = -28,
};

extern int dispatch_elapsed_milliseconds(int start_ticks);

static const char *const FM_final_ext[FM_FILES] = FM_LUT_JOURNAL_FINAL_SUFFIXES;
static const char *const FM_temp_ext[FM_FILES] = FM_LUT_JOURNAL_TEMP_SUFFIXES;
static const char FM_folder_root[] = "FUJIMOD\\LUTS";
static const char FM_error_card[] = "SD card removed.";
static const char FM_error_read[] = "SD card read error.";
static const char FM_error_write[] = "SD card write error.";
static const char FM_error_full[] = "SD card full.";
static const char FM_error_memory[] = "Available memory too low.";
static const char FM_error_tables[] = "LUT converter files unreadable.";
static const char FM_error_existing[] = "Prepared files already exist.";
static const char FM_error_cube[] = "Unsupported cube.";
static const char FM_error_fit[] = "Could not convert LUT.";

struct FM_Conversion {
    const char *error;
    char folder[sizeof FM_folder_root + LUT_GROUP_BYTES], stem[9];
    enum lut_input input;
    FM_CardioMedium medium;
    char *io;
    unsigned int cube_bytes;
    unsigned int owned_temps, owned_finals, owns_marker, commit_issued;
    struct FM_CardioEntry listing[FM_LIST_FILES];
};

X70_SHARED static struct FM_Conversion FM_conversion;
X70_SHARED static struct FM_CardioJob FM_job;
X70_SHARED static struct x70_timer FM_wake_timer;
X70_SHARED static unsigned char FM_stack[FM_TASK_STACK] __attribute__((aligned(8)));
struct FM_LutConvertStatus FM_LutConvert_status(void)
{
    struct FM_LutConvertStatus result;
    result.state = __atomic_load_n(&FM_LutConvertProbe.state, __ATOMIC_ACQUIRE);
    result.percent = __atomic_load_n(&FM_LutConvertProbe.percent, __ATOMIC_RELAXED);
    result.error = result.state == FM_LUT_CONVERSION_FAILED ? FM_conversion.error : NULL;
    return result;
}

static int FM_namePart(const char *text, char out[9])
{
    unsigned i = 0;
    for (; text[i] && text[i] != '\\' && i < 8; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c <= 32 || c >= 127 || strchr("\"*+,./:;<=>?[\\]|", c))
            return -1;
        out[i] = c >= 'a' && c <= 'z' ? (char)(c - ('a' - 'A')) : (char)c;
    }
    out[i] = 0;
    return i && (!text[i] || text[i] == '\\') ? (int)i : -1;
}

static int FM_setPath(const char *path)
{
    char part[9];
    int bytes = FM_namePart(path, part);
    if (bytes < 0)
        return 0;
    memcpy(FM_conversion.folder, FM_folder_root, sizeof FM_folder_root);
    if (path[bytes] == '\\') {
        strcat(FM_conversion.folder, "\\");
        strcat(FM_conversion.folder, part);
        path += bytes + 1;
        bytes = FM_namePart(path, part);
        if (bytes < 0 || path[bytes])
            return 0;
    }
    memcpy(FM_conversion.stem, part, (unsigned int)bytes + 1);
    return 1;
}

static void FM_fileName(char out[13], const char *extension)
{
    strcpy(out, FM_conversion.stem);
    strcat(out, ".");
    strcat(out, extension);
}

static int FM_sameName(const char *left, const char *right)
{
    for (; *right; ++left, ++right) {
        char c = *left;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - ('a' - 'A'));
        if (c != *right)
            return 0;
    }
    return *left == 0;
}

static int FM_beforeIO(unsigned int start, int cleanup)
{
    if (!FM_LutConvert_recordMode() || (!cleanup && FM_LutConvert_cancelled()) ||
        FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK)
        return 0;
    return (unsigned int)dispatch_elapsed_milliseconds(0) - start < FM_CARDIO_WAIT_MS;
}

static int FM_waitIO(void)
{
    while (FM_job.state == FM_CARDIO_BUSY) {
        (void)FM_Cardio_busy();
        if (FM_job.state == FM_CARDIO_BUSY)
            (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    /* A lost transfer can still access our buffer after FAILED. Keep the
     * request backing alive until Cardio has drained the held request. */
    while (FM_cardioHold || FM_Cardio_transferPending()) {
        (void)FM_Cardio_busy();
        if (FM_cardioHold || FM_Cardio_transferPending())
            (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    int status = FM_job.state == FM_CARDIO_DONE && !FM_job.lost ? 0 :
        FM_job.status ? FM_job.status : FM_IO_TIMEOUT;
    if (FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK)
        status = FM_CARDIO_WRITES_REFUSED;
    if (status && !FM_LutConvertProbe.io_status)
        FM_LutConvertProbe.io_status = status;
    return status;
}

static int FM_list(void)
{
    const unsigned int start = (unsigned int)dispatch_elapsed_milliseconds(0);
    while (FM_beforeIO(start, 0)) {
        if (FM_Cardio_listAll(&FM_job, FM_conversion.folder, "*.*",
                               FM_conversion.listing, FM_LIST_FILES) == 0)
            return FM_waitIO();
        (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    return FM_IO_REFUSED;
}

static int FM_listed(const char *extension)
{
    char name[13];
    FM_fileName(name, extension);
    for (int i = 0; i < FM_job.count; ++i)
        if (FM_sameName(FM_conversion.listing[i].name, name))
            return i;
    return -1;
}

static const char *FM_preflight(void)
{
    if (FM_list() || FM_job.count != FM_job.seen)
        return FM_error_read;
    if (FM_listed(FM_LUT_JOURNAL_EXT) >= 0)
        return FM_error_existing;
    for (unsigned int i = 0; i < FM_FILES; ++i)
        if (FM_listed(FM_temp_ext[i]) >= 0 || FM_listed(FM_final_ext[i]) >= 0)
            return FM_error_existing;
    int cube = FM_listed("CUB");
    if (cube < 0 || (FM_conversion.listing[cube].attributes & FM_NON_FILE))
        return FM_error_read;
    FM_conversion.cube_bytes = FM_conversion.listing[cube].bytes;
    return NULL;
}

static int FM_read(const char *extension, unsigned int offset, unsigned int length)
{
    char name[13];
    FM_fileName(name, extension);
    unsigned int start = (unsigned int)dispatch_elapsed_milliseconds(0);
    while (FM_beforeIO(start, 0)) {
        int status = length ?
            FM_Cardio_readAt(&FM_job, FM_conversion.folder, name, FM_conversion.io, (int)length, offset) :
            FM_Cardio_read(&FM_job, FM_conversion.folder, name, FM_conversion.io, FM_IO_BYTES);
        if (status == 0)
            return FM_waitIO();
        (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    return FM_IO_REFUSED;
}

struct FM_Payload {
    const void *bytes, *header;
    unsigned int length, header_bytes;
};

static int FM_write(const char *extension, const struct FM_Payload *data, unsigned int *owned)
{
    char name[13];
    FM_fileName(name, extension);
    if (data->header_bytes)
        memcpy(FM_conversion.io, data->header, data->header_bytes);
    memcpy(FM_conversion.io + data->header_bytes, data->bytes, data->length);
    unsigned int bytes = data->header_bytes + data->length;
    unsigned int start = (unsigned int)dispatch_elapsed_milliseconds(0);
    while (FM_beforeIO(start, 0)) {
        if (FM_Cardio_writeChecked(&FM_job, FM_conversion.medium, FM_conversion.folder, name, FM_conversion.io,
                                     (int)bytes, FM_LutConvert_canWrite, NULL) == 0) {
            int status = FM_waitIO();
            /* A checked admission canceled before open creates nothing. In
             * the other failure cases an empty or partial file may exist. */
            *owned = status != FM_CARDIO_CANCELED;
            if (FM_job.handle && status == LUTS_XPP_CONVERT_STORAGE_WRITE_FULL_STATUS)
                return FM_IO_FULL;
            return status;
        }
        (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    return FM_IO_REFUSED;
}

static int FM_writeVerified(const char *extension, const struct FM_Payload *data,
                             unsigned int *owned)
{
    int result = FM_write(extension, data, owned);
    if (result)
        return result;
    result = FM_read(extension, 0, 0);
    if (result)
        return result;
    if (FM_job.length != (int)(data->length + data->header_bytes) ||
        (data->header_bytes && memcmp(FM_conversion.io, data->header, data->header_bytes)) ||
        memcmp(FM_conversion.io + data->header_bytes, data->bytes, data->length))
        return -1;
    return 0;
}

static int FM_delete(const char *extension, int cleanup, unsigned int *issued)
{
    char name[13];
    FM_fileName(name, extension);
    unsigned int start = (unsigned int)dispatch_elapsed_milliseconds(0);
    while (FM_beforeIO(start, cleanup)) {
        if (FM_Cardio_delete(&FM_job, FM_conversion.medium, FM_conversion.folder, name) == 0) {
            if (issued)
                *issued = 1;
            return FM_waitIO();
        }
        (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    return FM_IO_REFUSED;
}

static void FM_rollback(void)
{
    /* Keep a journal until every member is gone. If this mount is lost the
     * card library refuses writes, so a later catalog scan recovers it. */
    int clean = 1;
    for (unsigned int i = 0; i < FM_FILES; ++i) {
        unsigned int bit = 1u << i;
        if ((FM_conversion.owned_finals & bit) && FM_delete(FM_final_ext[i], 1, NULL))
            clean = 0;
        if ((FM_conversion.owned_temps & bit) && FM_delete(FM_temp_ext[i], 1, NULL))
            clean = 0;
    }
    if (clean && FM_conversion.owns_marker &&
        !FM_delete(FM_LUT_JOURNAL_EXT, 1, NULL))
        FM_conversion.owns_marker = 0;
}

/* The model's sample tables are the extension of this library. The converter
 * holds it from here to the end of the run (*holds). Another extension that is
 * still referenced, such as playback's while it finishes a job, refuses the
 * memory: ask again until the wait is over. NULL with *error unset: canceled. */
static const struct FM_LutConvertTables *FM_loadTables(int *holds, const char **error)
{
    const unsigned int start = (unsigned int)dispatch_elapsed_milliseconds(0);
    unsigned int refused_at = 0;
    int default_pack = 0, refused = 0;
    int short_of_memory = 0; /* refused at least once: the reason if the wait ends mid-retry */
    while (!FM_LutConvert_cancelled()) {
        const unsigned int now = (unsigned int)dispatch_elapsed_milliseconds(0);
        FM_ExtensionState state = FM_extensionState();
        unsigned int status = state.status[FM_EXTENSION_LUTS_XPP_CONVERT];
        int failure = state.error[FM_EXTENSION_LUTS_XPP_CONVERT];
        /* After a release the loader clears the failure in its own step. */
        if (!*holds && status != FM_EXTENSION_FAILED) {
            if (FM_Extension_acquire(FM_EXTENSION_LUTS_XPP_CONVERT)) {
                *error = FM_error_tables;
                return NULL;
            }
            *holds = 1;
            refused = 0;
        } else if (*holds && status == FM_EXTENSION_LOADED) {
            return FM_Extension_exports(FM_EXTENSION_LUTS_XPP_CONVERT);
        } else if (*holds && status == FM_EXTENSION_FAILED) {
            /* No runtime named this card's pack: read the one at the default
             * path. The loader starts again when the path arrives. */
            if (failure == FM_EXTENSION_ERROR_NO_PACK) {
                if (!default_pack)
                    (void)FM_Extension_setDefaultPack("/lib/EXTENSIO.BIN");
                default_pack = 1;
            } else if (failure != FM_EXTENSION_ERROR_MEMORY) {
                *error = FM_error_tables;
                return NULL;
            } else if (!refused) {
                refused = short_of_memory = 1;
                refused_at = now;
            } else if (now - refused_at >= FM_TABLES_RETRY_MS) {
                FM_Extension_release(FM_EXTENSION_LUTS_XPP_CONVERT);
                *holds = 0;
            }
        }
        if (FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK) {
            *error = FM_error_card;
            return NULL;
        }
        if (now - start >= FM_TABLES_WAIT_MS) {
            *error = short_of_memory ? FM_error_memory : FM_error_tables;
            return NULL;
        }
        (void)FM_Tasks_park(FM_lutConvertWorker, 0);
    }
    return NULL;
}

static const char *FM_prepareCube(struct FM_LutConvertModel *model)
{
    for (;;) {
        if (!(FM_LutConvertProbe.steps & 127u) &&
            FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK)
            return FM_error_card;
        if (FM_LutConvert_cancelled())
            return NULL;
        enum FM_LutConvertResult result = FM_LutConvertModel_step(model);
        FM_LutConvertProbe.model_result = result;
        ++FM_LutConvertProbe.steps;
        __atomic_store_n(&FM_LutConvertProbe.percent, FM_LutConvertModel_percent(model) * 9 / 10,
                         __ATOMIC_RELAXED);
        if (result == FM_LUT_CONVERT_WORK)
            continue;
        if (result == FM_LUT_CONVERT_DONE)
            return NULL;
        if (result == FM_LUT_CONVERT_FIT_ERROR)
            return FM_error_fit;
        if (result != FM_LUT_CONVERT_READ)
            return FM_error_cube;

        unsigned int at = FM_LutConvertModel_readOffset(model);
        if (at > FM_conversion.cube_bytes)
            return FM_error_read;
        unsigned int length = FM_conversion.cube_bytes - at;
        if (length > FM_READ_BYTES)
            length = FM_READ_BYTES;
        if (length && (FM_read("CUB", at, length) || (int)length != FM_job.length))
            return FM_error_read;
        FM_LutConvertModel_feed(model, FM_conversion.io, length,
                                at + length == FM_conversion.cube_bytes);
    }
}

static const char *FM_publish(struct FM_LutConvertModel *model)
{
    static const char journal[] = FM_LUT_CONVERT_JOURNAL;
    struct FM_LutConvertFiles dr100 = FM_LutConvertModel_files(model, 0);
    struct FM_LutConvertFiles dr400 = FM_LutConvertModel_files(model, 1);
    const struct FM_Payload marker = {journal, NULL, sizeof journal - 1, 0};
    const struct FM_Payload payloads[] = {
        {dr100.companion_nodes, dr100.companion_header,
         dr100.companion_bytes ? dr100.companion_bytes - FM_LUT_MODEL_HEADER_BYTES : 0,
         dr100.companion_bytes ? FM_LUT_MODEL_HEADER_BYTES : 0},
        {dr400.companion_nodes, dr400.companion_header,
         dr400.companion_bytes ? dr400.companion_bytes - FM_LUT_MODEL_HEADER_BYTES : 0,
         dr400.companion_bytes ? FM_LUT_MODEL_HEADER_BYTES : 0},
        {dr400.recipe, NULL, dr400.recipe_bytes, 0},
        {dr100.recipe, NULL, dr100.recipe_bytes, 0},
        {dr100.live_nodes, dr100.live_header, FM_LUT_MODEL_LIVE_BYTES - FM_LUT_MODEL_LIVE_HEADER_BYTES,
         FM_LUT_MODEL_LIVE_HEADER_BYTES},
        {dr400.live_nodes, dr400.live_header, FM_LUT_MODEL_LIVE_BYTES - FM_LUT_MODEL_LIVE_HEADER_BYTES,
         FM_LUT_MODEL_LIVE_HEADER_BYTES},
    };

    if (!dr100.recipe_bytes || !dr400.recipe_bytes || !dr100.live_header || !dr400.live_header)
        return FM_error_cube;
    int result = FM_writeVerified(FM_LUT_JOURNAL_EXT, &marker, &FM_conversion.owns_marker);
    if (result)
        return result == FM_IO_FULL ? FM_error_full : FM_error_write;
    for (unsigned int publish = 0; publish < 2; ++publish) {
        const char *const *extensions = publish ? FM_final_ext : FM_temp_ext;
        unsigned int *owned = publish ? &FM_conversion.owned_finals : &FM_conversion.owned_temps;
        for (unsigned int i = 0; i < FM_FILES; ++i) {
            if (!payloads[i].length)
                continue;
            unsigned int attempted = 0;
            result = FM_writeVerified(extensions[i], &payloads[i], &attempted);
            *owned |= attempted << i;
            if (result)
                return result == FM_IO_FULL ? FM_error_full : FM_error_write;
        }
        __atomic_store_n(&FM_LutConvertProbe.percent, publish ? 98 : 94, __ATOMIC_RELAXED);
    }
    for (unsigned int i = 0; i < FM_FILES; ++i) {
        unsigned int bit = 1u << i;
        if (FM_conversion.owned_temps & bit) {
            if (FM_delete(FM_temp_ext[i], 0, NULL))
                return FM_error_write;
            FM_conversion.owned_temps &= ~bit;
        }
    }
    /* The final unlink publishes both bases. Once stock accepts the request,
     * a failed or missing acknowledgment cannot establish whether the marker
     * is still there. Keep all verified files for the scan to reconcile. */
    if (FM_delete(FM_LUT_JOURNAL_EXT, 0, &FM_conversion.commit_issued))
        return FM_error_write;
    FM_conversion.owns_marker = 0;
    return NULL;
}

static enum FM_LutConversionState FM_run(void)
{
    const char *error = NULL;
    int committed = 0;
    void *parts[FM_LUT_MODEL_PARTS] = {0};
    void *io = NULL;
    int holds_tables = 0;
    unsigned int model_bytes = (unsigned int)FM_LutConvertModel_size();
    unsigned int heap_bytes = model_bytes + FM_IO_BYTES + 63;
    FM_conversion.medium = FM_CardioCurrentMedium();
    FM_conversion.owned_temps = FM_conversion.owned_finals = FM_conversion.owns_marker = 0;
    FM_conversion.commit_issued = 0;
    FM_LutConvertProbe.heap_bytes = FM_LutConvertProbe.steps = 0;
    FM_LutConvertProbe.io_status = 0;
    FM_LutConvertProbe.model_result = FM_LUT_CONVERT_WORK;
    if (FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK) {
        error = FM_error_card;
    } else if (heap_bytes > FM_HEAP_LIMIT - sizeof FM_stack - sizeof FM_conversion -
                            sizeof FM_job - sizeof FM_wake_timer - sizeof FM_lutConvertWorker) {
        error = FM_error_memory;
    } else {
        for (unsigned int i = 0; i < FM_LUT_MODEL_PARTS; ++i) {
            unsigned int bytes = (unsigned int)FM_LutConvertModel_partSize((enum FM_LutModelPart)i);
            parts[i] = x70_malloc(bytes);
            if (!parts[i]) {
                error = FM_error_memory;
                break;
            }
            FM_LutConvertProbe.heap_bytes += bytes;
        }
        if (!error) {
            io = x70_malloc(FM_IO_BYTES + 63);
            if (io) {
                FM_LutConvertProbe.heap_bytes += FM_IO_BYTES + 63;
                FM_conversion.io = (char *)(((uintptr_t)io + 63) & ~(uintptr_t)63);
                error = FM_preflight();
            } else {
                error = FM_error_memory;
            }
        }
        const struct FM_LutConvertTables *tables = NULL;
        if (!error)
            tables = FM_loadTables(&holds_tables, &error);
        if (tables) {
            struct FM_LutConvertModel *model = FM_LutConvertModel_beginParts(parts, tables,
                FM_conversion.input, FM_conversion.stem);
#ifdef XPP_CARDIO_BATCH
            FM_Cardio_beginBatch(&FM_job);
#endif
            error = FM_prepareCube(model);
            if (!error && !FM_LutConvert_cancelled()) {
                error = FM_publish(model);
                committed = !error;
                if (!committed && !FM_conversion.commit_issued)
                    FM_rollback();
            }
#ifdef XPP_CARDIO_BATCH
            FM_Cardio_endBatch(&FM_job);
#endif
        }
        if (holds_tables)
            FM_Extension_release(FM_EXTENSION_LUTS_XPP_CONVERT);
        x70_free(io);
        for (unsigned int i = FM_LUT_MODEL_PARTS; i > 0; --i)
            x70_free(parts[i - 1]);
    }
    FM_LutScan_conversionEnd(committed || FM_conversion.commit_issued || FM_conversion.owns_marker);
    if (committed) {
        __atomic_store_n(&FM_LutConvertProbe.percent, 100, __ATOMIC_RELAXED);
        return FM_LUT_CONVERSION_DONE;
    }
    if (FM_CardioCheckMedium(FM_conversion.medium) != FM_CARDIO_MEDIUM_OK)
        error = FM_error_card;
    else if (!FM_conversion.commit_issued && FM_LutConvert_cancelled())
        return FM_LUT_CONVERSION_CANCELLED;
    FM_conversion.error = error ? error : FM_error_write;
    return FM_LUT_CONVERSION_FAILED;
}

static const struct FM_LutConvertWorkerOps FM_worker_ops = {FM_run, &FM_wake_timer};
static const struct FM_TaskConfig FM_worker_config = {
    .channel = 0, .priority = 14, .stack_bytes = sizeof FM_stack,
    .entry = FM_LutConvert_workerEntry, .context = (void *)&FM_worker_ops, .stack = FM_stack,
    .name = "FM_LUT_CONVERT", .cores = 1
};

int FM_LutConvert_start(const struct lut_entry *entry)
{
    static int registered;
    if (!entry || entry->status != LUT_NOT_PREPARED || entry->input < LUT_INPUT_FLOG ||
        entry->input > LUT_INPUT_REC709 || FM_LutConvert_active() || !FM_LutConvert_recordMode() ||
        x70_lifetime_stopping() || !FM_setPath(entry->path))
        return -1;
    if (!registered) {
        if (x70_lifetime_drain_register(&FM_lutConvertDrain))
            return -1;
        registered = 1;
    }
    if (!FM_lutConvertWorker &&
        !FM_Tasks_start(&FM_worker_config, &FM_lutConvertWorker))
        return -1;
    if (x70_timer_start(&FM_wake_timer, X70_TIMER_PERIODIC, FM_WATCHDOG_WAKE_MS, FM_LutConvert_wake))
        return -1;
    FM_conversion.input = entry->input;
    FM_conversion.error = NULL;
    __atomic_store_n(&FM_lutConvertCanceled, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_LutConvertProbe.percent, 0, __ATOMIC_RELAXED);
    FM_LutScan_conversionBegin();
    __atomic_store_n(&FM_LutConvertProbe.state, FM_LUT_CONVERSION_RUNNING, __ATOMIC_RELEASE);
    FM_LutConvert_wake();
    return 0;
}
