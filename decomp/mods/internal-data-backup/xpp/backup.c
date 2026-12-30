/* XPP serial-flash backup: native UI reads, asynchronous SD card writes.
 * A single aligned temporary block serves first the bounded listing,
 * then each payload. No graphics lease spans a UI event or mode transition. */
#if defined(XPP_TARGET) && defined(__arm__) && defined(__GNUC__) && __GNUC__ >= 7
#pragma GCC target("general-regs-only")
#endif
#include <string.h>
#include <stdint.h>
#include "x70mod.h"
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"
#include "x70_menu.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "fm_power_hold.h"
#include "backup.h"
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
#include "fm_caches.h"
#endif

extern volatile unsigned char ui_mode;
extern void FM_InternalBackup_setupProgress(void) __attribute__((weak));
#if defined(XPP_TARGET_XT20_211_H) && defined(__arm__)
/* Small X-T20 selections can place this call beyond A32 BL range of the
 * kernel reader at 0xc51644. Mod regions do not admit linker veneers. */
__attribute__((long_call))
#endif
int flash_read_wait(void *, unsigned int, unsigned int, unsigned int);
enum { FM_NAMES = 999,
       FM_POLL_MS = 5, FM_WAIT_POLLS = 60000 / FM_POLL_MS,
       FM_CHECKPOINT_BLOCKS = (4 * 1024 * 1024) / FM_BACKUP_BLOCK_BYTES };
struct FM_InternalBackupStatus FM_InternalBackup_status;
static struct FM_CardioJob FM_job;
static FM_CardioMedium FM_medium;     /* the SD card the backup began on */
static struct x70_timer FM_timer;
static char *FM_buffer;       /* the block, while a job has it */
static unsigned int FM_waited, FM_cancel, FM_registered;
static unsigned int FM_held;      /* the running job holds off auto power-off */
static unsigned int FM_gate, FM_pending;
static unsigned int FM_sessions, FM_chunk, FM_final;
static unsigned int FM_finishing, FM_uncertain;
static int FM_result;
static void (*FM_complete)(int result);
#define FM_CLOSED (1u << 31)
/* Admission covers start and timer publication. Closed admission still permits
 * cleanup posts while the existing allocation keeps the drain busy. */
static int FM_enter(int cleanup)
{
    unsigned int seen = __atomic_load_n(&FM_gate, __ATOMIC_ACQUIRE);
    for (;;) {
        if ((seen & FM_CLOSED) && (!cleanup || !__atomic_load_n(&FM_buffer, __ATOMIC_ACQUIRE))) return 0;
        if (__atomic_compare_exchange_n(&FM_gate, &seen, seen + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 1;
    }
}
static void FM_leave(void) { __atomic_fetch_sub(&FM_gate, 1u, __ATOMIC_RELEASE); }

static int FM_active(void)
{
    unsigned int state = __atomic_load_n(&FM_InternalBackup_status.state, __ATOMIC_ACQUIRE);
    return state == FM_BACKUP_LISTING || state == FM_BACKUP_READING ||
        state == FM_BACKUP_WRITING || state == FM_BACKUP_STAGED ||
        state == FM_BACKUP_RECEIPT_STAGED || state == FM_BACKUP_RECEIPT_WRITING;
}
static int FM_allowed(void)
{
    unsigned int mode = ui_mode;
    return mode == 3 || mode == 5 || mode == 6;
}
static void FM_tick(void);
static void FM_finish(int error, int uncertain)
{
    void (*complete)(int result) = FM_complete;
    FM_complete = 0;
    if (FM_held) {
        FM_held = 0;
        FM_PowerHold_give();
    }
    FM_InternalBackup_status.error = error;
    __atomic_store_n(&FM_InternalBackup_status.state, error ? FM_BACKUP_FAILED : FM_BACKUP_DONE, __ATOMIC_RELEASE);
    if (uncertain) {
        /* A late native DMA/SD request may still own these bytes. A runtime
         * drain must retain both the region and the allocation until restart. */
        FM_InternalBackup_status.poisoned = 1;
    } else if (FM_buffer) {
        FM_InternalBackup_blockGive();
        __atomic_store_n(&FM_buffer, 0, __ATOMIC_RELEASE);
    }
#ifdef XPP_CARDIO_BATCH
    FM_Cardio_endBatch(&FM_job);
#endif
    (void)x70_timer_stop(&FM_timer);
    FM_InternalBackup_redraw();
    if (complete) complete(error);
}
static int FM_drain(void *context)
{
    (void)context;
    __atomic_fetch_or(&FM_gate, FM_CLOSED, __ATOMIC_ACQ_REL);
    __atomic_store_n(&FM_cancel, 1u, __ATOMIC_RELEASE);
    return (__atomic_load_n(&FM_gate, __ATOMIC_ACQUIRE) & ~FM_CLOSED) ||
        __atomic_load_n(&FM_buffer, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&FM_pending, __ATOMIC_ACQUIRE) ? X70_LIFETIME_BUSY : 0;
}
static struct x70_lifetime_drain FM_drain_record = {0, FM_drain, 0};

/* PREFIX_NNN.IMG: the body prefix, '_', three digits and the extension in one
 * 8.3 name ("XT20_001.IMG", "XT2_001.IMG", "GFX_001.IMG"). */
#define FM_PREFIX_BYTES (sizeof(FM_INTERNAL_BACKUP_PREFIX) - 1u)
#define FM_DIGITS (FM_PREFIX_BYTES + 1u)
_Static_assert(FM_PREFIX_BYTES >= 1u && FM_PREFIX_BYTES <= 4u, "backup names are 8.3");
_Static_assert(sizeof(FM_INTERNAL_BACKUP_PREFIX "_000.IMG") <= sizeof(FM_InternalBackup_status.name),
               "backup name fits its status field");

static void FM_request_finish(int error, int uncertain)
{
    if (!FM_finishing) {
        FM_finishing = 1;
        FM_result = error;
        FM_waited = 0;
    }
    FM_uncertain |= uncertain != 0;
}

/* A DONE chunk releases staging, but its native handle stays parked until a
 * sized close commits the acknowledged prefix. Keep the UI cleanup pump and
 * lifetime drain alive until that close completes. During teardown the worker
 * may own the close already and refuse the public cleanup submission. */
static void FM_finish_pending(void)
{
    int retained;
    if (FM_job.state == FM_CARDIO_BUSY) return;
    if (FM_sessions && FM_Cardio_streamOpen(&FM_job)) {
        if (!FM_Cardio_streamClose(&FM_job)) FM_waited = 0;
        else if (++FM_waited > FM_WAIT_POLLS) {
            FM_Cardio_abandon(&FM_job);
            FM_uncertain = 1;
        }
        return;
    }
    /* A worker can reserve the parked bank before publishing BUSY. Absence of
     * a parked handle alone is not proof that its close has returned. */
    retained = FM_sessions && FM_Cardio_sessionRetained(&FM_job);
    if (retained) {
        if (FM_job.state != FM_CARDIO_FAILED || (!FM_job.lost && !FM_Cardio_transferPending())) return;
        FM_uncertain = 1; /* A lost native owner retains the allocation. */
    }
    if (FM_job.state == FM_CARDIO_BUSY) return;
    if (FM_job.lost) FM_uncertain = 1;
    if (FM_sessions && !retained && FM_job.state == FM_CARDIO_DONE && !FM_uncertain)
        FM_InternalBackup_status.committed_bytes = FM_InternalBackup_status.blocks * FM_BACKUP_BLOCK_BYTES;
    FM_finish(FM_result, FM_uncertain);
}

static void FM_set_name(unsigned int number)
{
    char *name = FM_InternalBackup_status.name;
    memcpy(name, FM_INTERNAL_BACKUP_PREFIX "_000.IMG", sizeof(FM_INTERNAL_BACKUP_PREFIX "_000.IMG"));
    name[FM_DIGITS] = '0' + number / 100;
    name[FM_DIGITS + 1u] = '0' + number / 10 % 10;
    name[FM_DIGITS + 2u] = '0' + number % 10;
}

#ifndef XPP_CARDIO_NO_LIST
/* The listing is complete before these bytes are reused as a payload. */
static int FM_choose_name(void)
{
    struct FM_CardioEntry *entries = (void *)FM_buffer;
    unsigned char used[(FM_NAMES + 8) / 8] = {0};
    unsigned int i, number;
    if (FM_job.seen > FM_NAMES || FM_job.count > FM_NAMES) return FM_BACKUP_NAMES_FULL;
    for (i = 0; i < (unsigned int)FM_job.count; ++i) {
        const char *name = entries[i].name;
        if (memcmp(name, FM_INTERNAL_BACKUP_PREFIX "_", FM_DIGITS) ||
            memcmp(name + FM_DIGITS + 3u, ".IMG", 5)) continue;
        number = 0;
        for (unsigned int j = FM_DIGITS; j < FM_DIGITS + 3u; ++j) {
            if (name[j] < '0' || name[j] > '9') { number = 0; break; }
            number = number * 10u + (unsigned int)(name[j] - '0');
        }
        if (number && number <= FM_NAMES) used[number / 8] |= 1u << (number % 8);
    }
    for (number = 1; number <= FM_NAMES; ++number) if (!(used[number / 8] & (1u << (number % 8)))) break;
    if (number > FM_NAMES) return FM_BACKUP_NAMES_FULL;
    FM_set_name(number);
    return 0;
}
#endif

static char FM_receipt_filename[13];
static unsigned int FM_receipt_len;

static char *FM_append_str(char *at, const char *s)
{
    while (*s) *at++ = *s++;
    return at;
}

static char *FM_append_dec(char *at, unsigned int value)
{
    char tmp[12];
    unsigned int n = 0;
    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value);
    while (n) *at++ = tmp[--n];
    return at;
}

static char *FM_append_hex8(char *at, unsigned int value)
{
    static const char hex[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4)
        *at++ = hex[(value >> shift) & 0xfu];
    return at;
}

static void FM_receipt_name(const char *img_name, char out[13])
{
    unsigned int i = 0;
    while (i < 12u && img_name[i]) {
        out[i] = img_name[i];
        ++i;
    }
    out[i] = '\0';
    if (i >= 4u) {
        out[i - 3u] = 'T';
        out[i - 2u] = 'X';
        out[i - 1u] = 'T';
    }
}

#ifdef XPP_CARDIO_NO_LIST
/* X100F shares the directory cursor with the image indexer. Probe one exact
 * path per job using the aligned block. Only a missing-file OPEN (stock 6)
 * permits reuse. A zero length file or an orphan receipt reserves its number. */
static unsigned int FM_number, FM_check_receipt, FM_probe_due;

static int FM_missing_path(void)
{
    return FM_job.op == FM_CARDIO_READ && FM_job.state == FM_CARDIO_FAILED &&
        FM_job.status == 6 && !FM_job.handle && !FM_job.lost;
}

static void FM_probe_path(void)
{
    const char *name = FM_InternalBackup_status.name;
    if (FM_check_receipt) {
        FM_receipt_name(name, FM_receipt_filename);
        name = FM_receipt_filename;
    } else {
        FM_set_name(FM_number);
    }
    /* Status 6 still starts the stock media quiet interval. A refused
     * submission owns no bytes. Retry the same path on later UI ticks. */
    FM_probe_due = FM_Cardio_read(&FM_job, "BACKUP", name, FM_buffer, FM_BACKUP_ALIGNMENT) != 0;
    if (!FM_probe_due) FM_waited = 0;
}

/* Positive while a new probe is pending, zero only for two absent paths. */
static int FM_choose_name(void)
{
    if (!FM_probe_due) {
        FM_waited = 0; /* A new path has its own admission timeout. */
        if (FM_missing_path()) {
            if (FM_check_receipt) return 0;
            FM_check_receipt = 1;
        } else {
            if (FM_job.state != FM_CARDIO_DONE) return -5;
            if (++FM_number > FM_NAMES) return FM_BACKUP_NAMES_FULL;
            FM_check_receipt = 0;
        }
    }
    FM_probe_path();
    return FM_probe_due && ++FM_waited > FM_WAIT_POLLS ? -110 : 1;
}
#endif

static unsigned int FM_format_receipt(char *buf, const struct FM_InternalBackupStatus *s)
{
    char *at = buf;
    at = FM_append_str(at, "FILE=");
    at = FM_append_str(at, s->name);
    at = FM_append_str(at, "\r\nBYTES=");
    at = FM_append_dec(at, FM_INTERNAL_STORAGE_BYTES);
    at = FM_append_str(at, "\r\nBLOCKS=");
    at = FM_append_dec(at, FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES);
    at = FM_append_str(at, "\r\nBASE=0x");
    at = FM_append_hex8(at, FM_INTERNAL_STORAGE_BASE);
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
    at = FM_append_str(at, "\r\nNOT_READ=0x");
    at = FM_append_hex8(at, FM_INTERNAL_STORAGE_BASE + FM_INTERNAL_STORAGE_BYTES - FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES);
    at = FM_append_str(at, " (");
    at = FM_append_dec(at, FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES);
    at = FM_append_str(at, " bytes filled with 0xa5)");
#endif
    at = FM_append_str(at, "\r\nCRC32=");
    at = FM_append_hex8(at, s->crc32);
    at = FM_append_str(at, "\r\nBLK0_CRC32=");
    at = FM_append_hex8(at, s->block0_crc32);
    for (unsigned int bank = 0; bank < FM_BACKUP_BANKS; ++bank) {
        at = FM_append_str(at, "\r\nBANK");
        *at++ = (char)('0' + bank);
        at = FM_append_str(at, "_CRC32=");
        at = FM_append_hex8(at, s->bank_crc32[bank]);
    }
    at = FM_append_str(at, "\r\nWRAP_CHECK=");
    at = FM_append_str(at, s->wrap_detected ? "FAIL\r\n" : "OK\r\n");
    return (unsigned int)(at - buf);
}

#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
_Static_assert(FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES > 0 &&
               FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES < FM_BACKUP_BLOCK_BYTES &&
               FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES % FM_BACKUP_ALIGNMENT == 0,
               "the unread tail is whole cache lines inside the last block");
#endif

/* Fills staging with one block of the window. A body whose stock reader refuses the end of the window declares those
 * bytes as FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES: the last block's request stops before them and the CPU writes 0xa5
 * in their place, so the file keeps the window's size and layout. The fill comes after the read, which invalidates
 * only the lines it requested, and is cleaned here because the SD card transfer takes the bytes from memory. */
static int FM_read_block(unsigned int block)
{
    unsigned int bytes = FM_BACKUP_BLOCK_BYTES;
    int error;
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
    if (block == FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES - 1u)
        bytes -= FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES;
#endif
    error = flash_read_wait(FM_buffer, FM_INTERNAL_STORAGE_BASE + block * FM_BACKUP_BLOCK_BYTES, bytes, 0);
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
    if (!error && bytes != FM_BACKUP_BLOCK_BYTES) {
        memset(FM_buffer + bytes, 0xa5, FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES);
        (void)FM_Caches_transfer(FM_buffer + bytes, FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES,
                                 FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
#endif
    return error;
}

/* One bounded unit on the native UI task. The read uses the stock initialized
 * serial-flash path, including its destination cache maintenance and synchronous
 * DMA completion. A failed native read cannot establish DMA completion. */
static void FM_step(void)
{
    struct FM_InternalBackupStatus *status = &FM_InternalBackup_status;
    if (!FM_active()) return;
    if (!FM_allowed() || x70_lifetime_stopping()) __atomic_store_n(&FM_cancel, 1u, __ATOMIC_RELEASE);
    if (FM_job.state == FM_CARDIO_BUSY) {
        (void)FM_Cardio_busy();
        if (FM_job.state == FM_CARDIO_BUSY) {
            if (++FM_waited > FM_WAIT_POLLS) {
                FM_Cardio_abandon(&FM_job);
                FM_request_finish(-110, 1);
                FM_finish_pending();
            }
            return;
        }
    }
    if (FM_job.state == FM_CARDIO_FAILED
#ifdef XPP_CARDIO_NO_LIST
        && !FM_missing_path()
#endif
    ) {
        /* Session failures close their acknowledged prefix before publishing.
         * Lost requests still retain staging; legacy jobs keep their existing
         * conservative failure quarantine. */
        FM_chunk = 0;
        FM_request_finish(FM_job.status ? FM_job.status : -5,
            !FM_sessions || FM_job.lost ||
            (FM_Cardio_sessionRetained(&FM_job) && FM_Cardio_transferPending()));
    } else if (FM_job.lost) {
        FM_request_finish(-5, 1);
    } else if (FM_chunk && FM_job.state == FM_CARDIO_DONE) {
        FM_chunk = 0;
        FM_waited = 0;
        ++status->blocks;
        if (!FM_sessions || FM_final)
            status->committed_bytes = status->blocks * FM_BACKUP_BLOCK_BYTES;
        if (status->blocks == FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES) {
            unsigned int bank_count = FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BANK_BYTES;
            if (bank_count > FM_BACKUP_BANKS) bank_count = FM_BACKUP_BANKS;
            status->wrap_detected = 0;
            for (unsigned int bank = 1; bank < bank_count; ++bank) {
                if (status->bank_crc32[bank] == status->bank_crc32[0])
                    status->wrap_detected = 1u;
            }
            FM_receipt_name(status->name, FM_receipt_filename);
            FM_receipt_len = FM_format_receipt(FM_buffer, status);
            __atomic_store_n(&status->state, FM_BACKUP_RECEIPT_STAGED, __ATOMIC_RELEASE);
            FM_InternalBackup_redraw();
        } else {
            if (status->blocks % 16u == 0) FM_InternalBackup_redraw();
            __atomic_store_n(&status->state, FM_BACKUP_READING, __ATOMIC_RELEASE);
        }
    } else if (status->state == FM_BACKUP_RECEIPT_WRITING && FM_job.state == FM_CARDIO_DONE) {
        FM_request_finish(status->wrap_detected ? FM_BACKUP_WRAP : 0, 0);
    }
    if (__atomic_load_n(&FM_cancel, __ATOMIC_ACQUIRE)) FM_request_finish(FM_BACKUP_CANCELED, 0);
    if (FM_finishing) {
        FM_finish_pending();
        return;
    }
    if (FM_CardioCheckMedium(FM_medium) == FM_CARDIO_STALE_MEDIUM) {
        FM_request_finish(FM_CARDIO_WRITES_REFUSED, 0);
        FM_finish_pending();
        return;
    }
    if (status->state == FM_BACKUP_LISTING) {
        int choice = FM_choose_name();
        if (choice > 0) return;
        if (choice < 0) { FM_request_finish(choice, 0); FM_finish_pending(); return; }
        FM_waited = 0;
        __atomic_store_n(&status->state, FM_BACKUP_READING, __ATOMIC_RELEASE);
#ifdef XPP_CARDIO_BATCH
        FM_Cardio_beginBatch(&FM_job);
#endif
    }
    if (FM_Cardio_busy()) return;
    if (status->state == FM_BACKUP_RECEIPT_STAGED) {
        if (FM_Cardio_write(&FM_job, FM_medium, "BACKUP", FM_receipt_filename, FM_buffer, (int)FM_receipt_len)) {
            if (++FM_waited > FM_WAIT_POLLS) {
                FM_request_finish(-110, 0);
                FM_finish_pending();
            }
            return;
        }
        __atomic_store_n(&status->state, FM_BACKUP_RECEIPT_WRITING, __ATOMIC_RELEASE);
        FM_waited = 0;
        return;
    }
    if (status->state == FM_BACKUP_READING) {
        int error = FM_read_block(status->blocks);
        if (error) { FM_request_finish(error, 1); FM_finish_pending(); return; }
        status->crc32 = x70_crc32_update(status->crc32, FM_buffer, FM_BACKUP_BLOCK_BYTES);
        if (status->blocks == 0)
            status->block0_crc32 = x70_crc32_update(0, FM_buffer, FM_BACKUP_BLOCK_BYTES);
        {
            unsigned int bank = status->blocks / (FM_BACKUP_BANK_BYTES / FM_BACKUP_BLOCK_BYTES);
            if (bank < FM_BACKUP_BANKS)
                status->bank_crc32[bank] = x70_crc32_update(status->bank_crc32[bank], FM_buffer, FM_BACKUP_BLOCK_BYTES);
        }
        __atomic_store_n(&status->state, FM_BACKUP_STAGED, __ATOMIC_RELEASE);
    }
    /* A refused submission owns none of the staged bytes. An older handle may
     * still be parked. Close every 4 MiB so a completed checkpoint has a sized
     * native close, then reopen the next checkpoint at that exact offset. */
    int final = (status->blocks + 1u) % FM_CHECKPOINT_BLOCKS == 0 ||
        status->blocks + 1u == FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES;
    int refused;
    if (!FM_sessions)
        refused = FM_Cardio_writeAt(&FM_job, FM_medium, "BACKUP", status->name, FM_buffer,
            FM_BACKUP_BLOCK_BYTES, status->blocks * FM_BACKUP_BLOCK_BYTES);
    else if (FM_Cardio_streamOpen(&FM_job))
        refused = FM_Cardio_streamWrite(&FM_job, FM_buffer, FM_BACKUP_BLOCK_BYTES, final);
    else
        refused = FM_Cardio_streamStartAt(&FM_job, FM_medium, "BACKUP", status->name, FM_buffer,
            FM_BACKUP_BLOCK_BYTES, status->blocks * FM_BACKUP_BLOCK_BYTES, final);
    if (refused) {
        if (++FM_waited > FM_WAIT_POLLS) {
            FM_request_finish(-110, 0);
            FM_finish_pending();
        }
        return;
    }
    FM_chunk = 1;
    FM_final = final;
    __atomic_store_n(&status->state, FM_BACKUP_WRITING, __ATOMIC_RELEASE);
    FM_waited = 0;
}

extern void xpp_menu_labels_changed(void) __attribute__((weak));

void FM_InternalBackup_redraw(void)
{
    if (xpp_menu_labels_changed) xpp_menu_labels_changed();
    x70_menu_redraw();
}

/* The lifetime callback count spans the queued and executing UI callback. */
static void FM_step_ui(void)
{
    FM_step();
    if (FM_InternalBackup_setupProgress) FM_InternalBackup_setupProgress();
    __atomic_store_n(&FM_pending, 0u, __ATOMIC_RELEASE);
    x70_callback_returned();
}
static void FM_tick(void)
{
    if (!FM_enter(1)) return;
    if (FM_active() && !__atomic_exchange_n(&FM_pending, 1u, __ATOMIC_ACQ_REL)) {
        x70_callback_issued();
        if (x70_menu_post(FM_step_ui)) {
            __atomic_store_n(&FM_pending, 0u, __ATOMIC_RELEASE);
            x70_callback_returned();
        }
    }
    FM_leave();
}
XPP_STOCK_CALLBACK(FM_tick);
static int FM_start(void)
{
    struct FM_InternalBackupStatus *status = &FM_InternalBackup_status;
    if ((__atomic_load_n(&FM_gate, __ATOMIC_ACQUIRE) & FM_CLOSED) || status->poisoned || FM_active() || !FM_allowed() || x70_lifetime_stopping()) return FM_BACKUP_BUSY;
    if (FM_Cardio_busy() || !FM_Cardio_ready()) return FM_BACKUP_BUSY;
    if (!FM_registered) {
        if (x70_lifetime_drain_register(&FM_drain_record)) return FM_BACKUP_BUSY;
        FM_registered = 1;
    }
    __atomic_store_n(&FM_cancel, 0u, __ATOMIC_RELEASE);
    if ((__atomic_load_n(&FM_gate, __ATOMIC_ACQUIRE) & FM_CLOSED) || x70_lifetime_stopping()) return FM_BACKUP_BUSY;
    /* No directory/file job has started when there is no block. */
    __atomic_store_n(&FM_buffer, FM_InternalBackup_blockTake(), __ATOMIC_RELEASE);
    if (!FM_buffer) { FM_finish(FM_BACKUP_MEMORY, 0); return FM_BACKUP_MEMORY; }
    status->blocks = status->crc32 = status->poisoned = status->committed_bytes = 0;
    status->error = 0;
    memset(status->name, 0, sizeof status->name);
    status->block0_crc32 = 0;
    status->wrap_detected = 0;
    memset(status->bank_crc32, 0, sizeof status->bank_crc32);
    FM_waited = 0;
    FM_sessions = FM_Cardio_supports(FM_CARDIO_SEQUENTIAL_OFFSETS);
    FM_chunk = FM_final = FM_finishing = FM_uncertain = 0;
    FM_result = 0;
    memset(&FM_job, 0, sizeof FM_job);
    FM_medium = FM_CardioCurrentMedium();
    if (x70_timer_start(&FM_timer, X70_TIMER_PERIODIC, FM_POLL_MS, FM_tick)) {
        FM_finish(-5, 0); return -5;
    }
    __atomic_store_n(&status->state, FM_BACKUP_LISTING, __ATOMIC_RELEASE);
    /* A backup without the hold still runs; auto power-off may then end it. */
    FM_held = FM_PowerHold_take() == 0;
#ifdef XPP_CARDIO_NO_LIST
    FM_number = 1;
    FM_check_receipt = 0;
    FM_probe_path();
#else
    if (FM_Cardio_list(&FM_job, "BACKUP", FM_INTERNAL_BACKUP_PREFIX "_???.IMG",
            (void *)FM_buffer, FM_NAMES)) { FM_finish(-5, 0); return -5; }
#endif
    return 0;
}
int FM_InternalBackup_start_notify(void (*complete)(int result))
{
    int result;
    if (!FM_enter(0)) return FM_BACKUP_BUSY;
    result = FM_start();
    if (!result) FM_complete = complete;
    FM_leave();
    return result;
}
int FM_InternalBackup_start(void) { return FM_InternalBackup_start_notify(0); }
void FM_InternalBackup_cancel(void) { __atomic_store_n(&FM_cancel, 1u, __ATOMIC_RELEASE); }

