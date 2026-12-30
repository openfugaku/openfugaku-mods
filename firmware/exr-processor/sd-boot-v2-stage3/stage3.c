/* EXR II stage 3: install the release's boot patch and restart into it.
 *
 * Stage 2 selects a release, loads this image at FM_STAGE3_BASE and calls it
 * with the chosen manifest. This program reads /firmware.patch through that
 * manifest, validates it, runs its checks, applies its immediate runs and
 * copies its resident part; the stock boot then continues patched.
 *
 * A release boots fully patched or not at all. Every recorded failure updates
 * last_boot in STATE.JSN and restarts the camera; a patch that cannot be
 * applied on this NAND is marked exhausted in the same write so the next
 * boot chooses the other release, or stock. A card read error may be
 * transient, so it leaves the attempt stage 2 counted alone. A card that
 * cannot even be mounted leaves nothing to record; the restart lets the next
 * boot choose again.
 *
 * Every boot also opens a session in HEALTH.JSN, which the runtime closes
 * once it confirms the release at REC. A confirmed release whose sessions
 * keep ending before that is abandoned the same way (lib/sd-boot-v2-health). */
#include "fm_sd_host.h"
#include "fm_sd_fatfs.h"
#include "x70_fatfs_store.h"
#include "x70_fatfs_store_overwrite.h"
#include "x70_ota_store.h"
#include "fm_boot_health_file.h"
#include "fm_boot_patch.h"
#include "fm_boot_files.h"
#include "fm_boot_message.h"
#include "fm_camera_restart.h"
#include "fm_stage3_handoff.h"
#include "stage3_facts.h"
#include "x70_ota_cycles.h"
#include "fm_boot_caches.h"
#include "fm_boot_timeline.h"
#include "sd0_board.h"
#include "boot_card_bridge.h"

#include <string.h>

typedef unsigned int u32;

static struct FM_SDHost sd __attribute__((aligned(512)));
/* FatFs uses the trailing win[] member as its sector buffer. Keep the whole
 * volume on a sector boundary; the polled driver relies on that buffer
 * alignment for its single-sector transfer path. */
static struct x70_fatfs fatfs __attribute__((aligned(512)));
static struct x70_fatfs_store files;
static struct x70_fatfs_block_device device;
static struct x70_ota_store store;
static struct x70_ota_manifest selected;
static struct fm_boot_patch patch;
static struct fm_stage3_handoff handed_off;
static struct fm_boot_caches caches;
static struct fm_boot_patch_crc patch_crc;
/* Where the patch file is staged: the top of the patch buffer. The reader
 * sets it before the first transfer reports a block. */
static void *patch_staged;
_Static_assert(FM_STAGE3_PATCH_BUFFER % FM_STAGE3_PATCH_STAGE_ALIGNMENT == 0,
               "the staged patch must start on a sector boundary");
static unsigned long long stage3_cycles;
static unsigned long long patch_cycles;
static int patch_cycles_captured;
/* The firmware id from the handoff; every body's stage 2 hands stage 3 its id. */
static char firmware[24];
static struct x70_ota_state_workspace state_workspace;

static void stage3_delay(void *context, u32 units)
{
    volatile u32 count = (units ? units : 1u) * 256u;
    (void)context;
    while (count)
        --count;
}

/* Stage 3 performs no downloads or hashing. The store still requires a
 * SHA-256 interface for code shared with the update client; these operations
 * refuse rather than pretend to hash. */
static int no_hash_init(void *context)
{
    (void)context;
    return -1;
}

static int no_hash_update(void *context, const void *data, unsigned int length)
{
    (void)context;
    (void)data;
    (void)length;
    return -1;
}

static int no_hash_finish(void *context, unsigned char digest[32])
{
    (void)context;
    (void)digest;
    return -1;
}

static const struct x70_ota_sha256 sha256_ops = {
    0, no_hash_init, no_hash_update, no_hash_finish
};

/* Adopt the card stage 2 left selected; identify it again only if that
 * fails. Either way transfers run on stock's default-speed clock. */
static int open_sd0(const struct fm_stage3_handoff *handoff)
{
    if (FM_SDHost_configure(&sd, FM_STAGE3_SD_BASE,
                         FM_STAGE3_SD_INITIALIZATION_CLOCK,
                         FM_STAGE3_SD_TRANSFER_CLOCK,
                         FM_STAGE3_SD_POLL_LIMIT, stage3_delay, 0) != FM_SD_OK)
        return -1;
    /* Initialization after failed adoption must restore the ROM parent
     * after stopping the inherited controller clock. */
    sd.parent_clock = fm_sd0_parent_clock;
    if (FM_SDHost_resume(&sd, (uint16_t)handoff->sd_rca, handoff->sd_sector_count) != FM_SD_OK &&
        FM_SDHost_initialize(&sd) != FM_SD_OK)
        return -1;
    (void)FM_SDHost_high_speed(&sd, FM_SD0_HIGH_SPEED_CLOCK, fm_sd0_parent_clock, 0);
    return FM_SDHost_fatfs_device(&sd, &device) == FM_SD_OK ? 0 : -1;
}

static int mount_card(const struct fm_stage3_handoff *handoff)
{
    int result = FM_bootCardBridge_open(firmware, &device);
    if (result != FM_BootCardBridge_READY
            && (result != FM_BootCardBridge_NONE || open_sd0(handoff) != 0))
        return -1;
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_SD_READY);
    if (x70_fatfs_mount(&fatfs, &device) != 0)
        return -1;
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_MOUNTED);
    x70_fatfs_store_init(&files, &fatfs);
    store.files = x70_fatfs_store_ops(&files);
    store.sha256 = &sha256_ops;
    store.base = "";
    store.firmware = firmware;
    return 0;
}

/* Reads a whole file into [buffer, buffer + capacity): at its start, or with
 * `top` set, as high as it fits on a FM_STAGE3_PATCH_STAGE_ALIGNMENT
 * boundary. `*placed` is where. */
static int read_whole_file(struct x70_ota_store *ota, const char *path,
                           void *buffer, unsigned int capacity, int top,
                           void **placed, unsigned int *length)
{
    const struct x70_ota_file_ops *ops = ota->files;
    uint32_t size;
    unsigned int total = 0;
    char *destination = (char *)buffer;
    void *file;
    int result;

    result = ops->size(ops->context, path, &size);
    if (result < 0)
        return result;
    if (size == 0 || size > capacity)
        return X70_OTA_ERROR_SIZE;
    if (top)
        destination += (capacity - size) & ~(FM_STAGE3_PATCH_STAGE_ALIGNMENT - 1u);
    *placed = destination;
    result = ops->open(ops->context, path, X70_OTA_OPEN_READ, &file);
    if (result < 0)
        return result;
    while (total < size) {
        int count = ops->read(ops->context, file, destination + total,
                              size - total);
        if (count <= 0) {
            ops->close(ops->context, file);
            return count < 0 ? count : X70_OTA_ERROR_INCOMPLETE;
        }
        total += (unsigned int)count;
    }
    result = ops->close(ops->context, file);
    if (result < 0)
        return result;
    *length = total;
    return 0;
}

/* Stage 2 already parsed and chose this manifest. Reparse its text here so the
 * selected release stands on its own; a changed gen means the card moved under
 * stage 2, so the patch is not read and the release is left to the next boot. */
static int select_manifest(const struct fm_stage3_handoff *handoff)
{
    int index;

    if (!handoff->manifest || handoff->manifest_length == 0 ||
        handoff->manifest_length >= X70_OTA_MANIFEST_SIZE)
        return -1;
    if (handoff->slot != 0u && handoff->slot != 1u)
        return -1;
    memset(&selected, 0, sizeof selected);
    memcpy(selected.text, handoff->manifest, handoff->manifest_length);
    selected.text[handoff->manifest_length] = 0;
    selected.length = (int)handoff->manifest_length;
    selected.slot = (int)handoff->slot;
    selected.gen = -1;
    if (json_parse_ota_system_manifest_with_len(
            selected.text, (size_t)selected.length, &selected.document))
        return -1;
    for (index = 0; index < (int)selected.document.fs.n; ++index) {
        if (!selected.document.fs.items[index].path[0] ||
            !x70_ota_hash_valid(selected.document.fs.items[index].value))
            return -1;
    }
    selected.gen = (int)selected.document.gen;
    selected.parsed = 1;
    return selected.gen == (int)handoff->gen ? 0 : -1;
}

/* Checks the patch while it is read. FatFs reads the file's whole sectors
 * straight into the staging buffer, in file order, so the part the SD driver
 * reports at the position the CRC has reached is the next file data; the
 * driver reports it while it transfers the part after it. Other reads (FAT
 * sectors, the file's last partial sector) land elsewhere, and parse feeds
 * whatever was not reported here. */
static void check_received(void *context, const void *data, uint32_t bytes)
{
    uintptr_t next = (uintptr_t)patch_staged + patch_crc.length;
    (void)context;
    if (patch_staged && (uintptr_t)data == next &&
        bytes <= FM_STAGE3_PATCH_BUFFER + FM_STAGE3_PATCH_BUFFER_CAPACITY - next)
        fm_boot_patch_crc_feed(&patch_crc, data, bytes);
}

/* The patch file is staged at the top of the patch buffer, and the resident
 * part goes to the bottom of the same range. Immediate runs are applied
 * before the resident part is written. The head copy and the packed blob's
 * decode both write below what they have yet to read, so the decoded part
 * may grow over the staged file; the library refuses if it would not. */

/* The four bytes at a refusal's first differing offset, or the head of a
 * firmware id, as hex pairs. */
static void message_value(struct fm_boot_message *message, u32 value)
{
    uint8_t bytes[4];
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
    fm_boot_message_bytes(message, bytes, 4);
}

static void message_expect_found(struct fm_boot_message *message, u32 expected,
                                 u32 found)
{
    fm_boot_message_text(message, "expected 0x");
    fm_boot_message_hex(message, expected, 8);
    fm_boot_message_text(message, ", found 0x");
    fm_boot_message_hex(message, found, 8);
}

static void message_head(struct fm_boot_message *message,
                         const struct fm_stage3_handoff *handoff,
                         int attempt)
{
    fm_boot_message_begin(message, firmware);
    fm_boot_message_text(message, " release ");
    fm_boot_message_text(message, handoff->slot ? "B" : "A");
    fm_boot_message_text(message, " gen ");
    fm_boot_message_u32(message, handoff->gen);
    fm_boot_message_text(message, ", attempt ");
    fm_boot_message_u32(message, (u32)attempt);
    fm_boot_message_text(message, ": ");
}

static int persist_outcome(const struct fm_stage3_handoff *handoff,
                           enum x70_ota_boot_result result, int exhausted,
                           const char *error)
{
    struct x70_ota_state state;
    unsigned int index;

    if (handoff->slot > 1u ||
        x70_ota_state_read(&store, &state, &state_workspace) < 0)
        return -1;
    /* Stage 2 records a boot as running only for an unconfirmed release. For
     * a confirmed one the boot stays free of writes: the confirmation at REC
     * writes the record, and a failure here starts it. */
    if (!(state.last_boot.present && state.last_boot.slot == (int)handoff->slot &&
          state.last_boot.gen == (int)handoff->gen &&
          state.last_boot.result == X70_OTA_BOOT_RUNNING)) {
        if (result == X70_OTA_BOOT_RUNNING)
            return 0;
        memset(&state.last_boot, 0, sizeof state.last_boot);
        state.last_boot.stage1 = (enum x70_ota_stage1_source)
            fm_boot_timeline_word(FM_BOOT_WORD_STAGE1_SOURCE);
        state.last_boot.stage2_cycles = fm_boot_timeline_word(FM_BOOT_STEP_STAGE2);
        state.last_boot.time_fields = X70_OTA_TIME_STAGE2;
    }
    /* Stage 2 counts no attempt for a confirmed release, so a refusal that
     * leaves the release would restart into the same refusal forever. Count
     * this boot as its first unconfirmed attempt: stage 2 counts the next
     * one, and the attempt limit then falls back to the other release or
     * stock. A boot that reaches REC confirms the release again. */
    if (result != X70_OTA_BOOT_RUNNING && !exhausted &&
        state.slot[handoff->slot].gen == (int)handoff->gen &&
        state.slot[handoff->slot].confirmed) {
        state.slot[handoff->slot].confirmed = 0;
        state.slot[handoff->slot].attempts = 1;
    }
    state.last_boot.present = 1;
    state.last_boot.slot = (int)handoff->slot;
    state.last_boot.gen = (int)handoff->gen;
    state.last_boot.attempt = state.slot[handoff->slot].attempts;
    state.last_boot.result = result;
    state.last_boot.time_fields |= X70_OTA_TIME_STAGE3 | X70_OTA_TIME_PATCH;
    state.last_boot.stage3_cycles = stage3_cycles;
    if (!patch_cycles_captured) {
        patch_cycles = fm_boot_cycles_snapshot();
        patch_cycles_captured = 1;
    }
    state.last_boot.patch_cycles = patch_cycles;
    /* A running boot with no error of its own keeps what stage 2 put there
     * (a note that the boot before this one never reached REC). */
    index = 0;
    if (error[0] || result != X70_OTA_BOOT_RUNNING) {
        for (; index + 1u < sizeof state.last_boot.error && error[index]; ++index)
            state.last_boot.error[index] = error[index];
        state.last_boot.error[index] = 0;
    }
    if (result != X70_OTA_BOOT_RUNNING) {
        const char *outcome = exhausted
            ? (handoff->slot ? "\nrelease B marked failed; restarting"
                             : "\nrelease A marked failed; restarting")
            : (handoff->slot ? "\nrelease B not marked failed; restarting"
                             : "\nrelease A not marked failed; restarting");
        unsigned int length = index;
        while (length + 1u < sizeof state.last_boot.error && *outcome)
            state.last_boot.error[length++] = *outcome++;
        state.last_boot.error[length] = 0;
    }
    if (exhausted) {
        state.slot[handoff->slot].gen = (int)handoff->gen;
        state.slot[handoff->slot].attempts = X70_OTA_ATTEMPTS;
        state.slot[handoff->slot].confirmed = 0;
    }
    return x70_ota_state_write(&store, &state);
}

/* Names what the patch refused on, including both lines for a failed check. */
static void message_refusal(struct fm_boot_message *message,
                            const struct fm_stage3_handoff *handoff, int attempt)
{
    message_head(message, handoff, attempt);
    fm_boot_message_text(message, "patch refused");
    switch (patch.error_field) {
    case FM_BOOT_PATCH_FIELD_MAGIC:
        fm_boot_message_text(message, ": not an FMBPATCH file");
        break;
    case FM_BOOT_PATCH_FIELD_FORMAT_MAJOR:
        fm_boot_message_text(message, ": format major ");
        message_expect_found(message, patch.error_expected, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_HEADER_SIZE:
        fm_boot_message_text(message, ": header size ");
        message_expect_found(message, patch.error_expected, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_FILE_SIZE:
        fm_boot_message_text(message, ": size mismatch: header says ");
        fm_boot_message_u32(message, patch.error_expected);
        fm_boot_message_text(message, " bytes, file is ");
        fm_boot_message_u32(message, patch.error_found);
        fm_boot_message_text(message, " bytes");
        break;
    case FM_BOOT_PATCH_FIELD_CRC:
        fm_boot_message_text(message, ": bad CRC: expected 0x");
        fm_boot_message_hex(message, patch.error_expected, 8);
        fm_boot_message_text(message, ", computed 0x");
        fm_boot_message_hex(message, patch.error_found, 8);
        break;
    case FM_BOOT_PATCH_FIELD_ISA:
        fm_boot_message_text(message, ": ISA ");
        message_expect_found(message, patch.error_expected, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_FLAGS:
        fm_boot_message_text(message, ": flags ");
        message_expect_found(message, patch.error_expected, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_FIRMWARE_ID:
        fm_boot_message_text(message, ": firmware_id: expected ");
        fm_boot_message_text(message, firmware);
        fm_boot_message_text(message, ", found ");
        message_value(message, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_TABLE:
        fm_boot_message_text(message, ": bad table entry: limit 0x");
        fm_boot_message_hex(message, patch.error_expected, 8);
        fm_boot_message_text(message, ", offset 0x");
        fm_boot_message_hex(message, patch.error_found, 8);
        break;
    case FM_BOOT_PATCH_FIELD_RESIDENT:
        fm_boot_message_text(message, ": bad resident part: expected 0x");
        fm_boot_message_hex(message, patch.error_expected, 8);
        fm_boot_message_text(message, ", found 0x");
        fm_boot_message_hex(message, patch.error_found, 8);
        break;
    case FM_BOOT_PATCH_FIELD_BOOT_FILES:
        fm_boot_message_text(message, ": bad boot files: size 0x");
        fm_boot_message_hex(message, patch.error_expected, 8);
        fm_boot_message_text(message, ", address 0x");
        fm_boot_message_hex(message, patch.error_found, 8);
        break;
    case FM_BOOT_PATCH_FIELD_CHECK:
        fm_boot_message_text(message, ": check failed at 0x");
        fm_boot_message_hex(message, patch.error_address, 8);
        fm_boot_message_text(message, " offset ");
        fm_boot_message_u32(message, patch.error_offset);
        fm_boot_message_text(message, "\n  expected ");
        message_value(message, patch.error_expected);
        fm_boot_message_text(message, ", found ");
        message_value(message, patch.error_found);
        break;
    case FM_BOOT_PATCH_FIELD_MEMORY:
        fm_boot_message_text(message, ": memory 0x");
        fm_boot_message_hex(message, patch.error_address, 8);
        fm_boot_message_text(message, " length ");
        fm_boot_message_u32(message, patch.error_length);
        fm_boot_message_text(message, " is not writable");
        break;
    default:
        fm_boot_message_text(message, ": unknown error");
        break;
    }
}

static void restart(const struct fm_stage3_handoff *handoff, int abandoned)
    __attribute__((noreturn));

/* Abandons the release when the patch itself is at fault, then restarts. */
static void restart(const struct fm_stage3_handoff *handoff, int abandoned)
{
    (void)handoff;
    (void)abandoned;
    fm_camera_restart();
}

/* The patch cannot be applied on this NAND, so it never will be. */
static void refuse(const struct fm_stage3_handoff *handoff)
    __attribute__((noreturn));

static void refuse(const struct fm_stage3_handoff *handoff)
{
    struct x70_ota_state state;
    struct fm_boot_message message;
    int attempt = 0;

    if (x70_ota_state_read(&store, &state, &state_workspace) >= 0 &&
        handoff->slot < 2u)
        attempt = state.slot[handoff->slot].attempts;
    message_refusal(&message, handoff, attempt);
    persist_outcome(handoff, X70_OTA_BOOT_PATCH_REFUSED, 1, message.text);
    restart(handoff, 1);
}

/* A refusal that the patch's own error fields do not describe. */
static void refuse_text(const struct fm_stage3_handoff *handoff, const char *reason)
    __attribute__((noreturn));

static void refuse_text(const struct fm_stage3_handoff *handoff, const char *reason)
{
    struct x70_ota_state state;
    struct fm_boot_message message;
    int attempt = 0;
    if (x70_ota_state_read(&store, &state, &state_workspace) >= 0 && handoff->slot < 2u)
        attempt = state.slot[handoff->slot].attempts;
    message_head(&message, handoff, attempt);
    fm_boot_message_text(&message, reason);
    persist_outcome(handoff, X70_OTA_BOOT_PATCH_REFUSED, 1, message.text);
    restart(handoff, 1);
}

/* The card could not be read, which may be transient: preserve the attempt
 * stage 2 counted and record the refusal without exhausting the release. */
static void refuse_read(const struct fm_stage3_handoff *handoff,
                        const char *reason)
    __attribute__((noreturn));

static void refuse_read(const struct fm_stage3_handoff *handoff,
                        const char *reason)
{
    struct x70_ota_state state;
    struct fm_boot_message message;
    int attempt = 0;
    if (x70_ota_state_read(&store, &state, &state_workspace) >= 0 && handoff->slot < 2u)
        attempt = state.slot[handoff->slot].attempts;
    message_head(&message, handoff, attempt);
    fm_boot_message_text(&message, reason);
    persist_outcome(handoff, X70_OTA_BOOT_PATCH_REFUSED, 0, message.text);
    restart(handoff, 0);
}

/* Record this boot's session. Every boot does this before stock runs, so it
 * is one write of HEALTH.JSN's only sector, in place: replacing the file
 * would search the FAT from its start for a free cluster, which takes longer
 * the fuller the SD card is, and rewrite FAT and directory sectors. Only a
 * file that is absent or not one record long (a release's first boot, a
 * foreign file) is replaced. */
static void write_session(const struct FM_BootHealth *health)
{
    static unsigned char sector[512] __attribute__((aligned(512)));
    char path[X70_OTA_PATH_SIZE], text[FM_BOOT_HEALTH_TEXT_SIZE];
    int length = FM_BootHealth_format(health, text, sizeof text);
    if (length > 0 && !FM_BootHealth_path(&store, path, sizeof path) &&
        !x70_fatfs_store_overwrite(&files, path, text, (unsigned int)length, sector))
        return;
    (void)FM_BootHealth_write(&store, health);
}

/* Open this boot's session. A confirmed release whose earlier sessions ended
 * open too often is abandoned: the slot is exhausted in STATE.JSN and the
 * next boot chooses the other release, or stock. A health record that cannot
 * be read or written counts nothing, so it never abandons a release. */
static void open_session(const struct fm_stage3_handoff *handoff)
{
    struct x70_ota_state state;
    struct FM_BootHealth previous, next;
    struct fm_boot_message message;
    int attempt = 0, confirmed = 0;

    if (handoff->slot > 1u) return;
    if (x70_ota_state_read(&store, &state, &state_workspace) >= 0) {
        attempt = state.slot[handoff->slot].attempts;
        confirmed = state.slot[handoff->slot].confirmed &&
                    state.slot[handoff->slot].gen == (int)handoff->gen;
    }
    if (FM_BootHealth_read(&store, &previous) < 0) previous.present = 0;
    if (FM_BootHealth_begin(&previous, (int)handoff->slot, (int)handoff->gen,
                            confirmed, &next) == FM_BOOT_HEALTH_ABANDON) {
        (void)FM_BootHealth_write(&store, &next);
        message_head(&message, handoff, attempt);
        fm_boot_message_u32(&message, (u32)previous.unclean + 1u);
        fm_boot_message_text(&message, " sessions in a row ended before confirming at REC");
        persist_outcome(handoff, X70_OTA_BOOT_PATCH_REFUSED, 1, message.text);
        restart(handoff, 1);
    }
    write_session(&next);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_SESSION);
}

static int read_boot_file(void *context, const char *path, void *destination,
                          uint32_t capacity, uint32_t *length)
{
    unsigned int read = 0;
    void *placed;
    int result = read_whole_file((struct x70_ota_store *)context, path, destination,
                                 capacity, 0, &placed, &read);
    *length = read;
    return result;
}

/* Whether [address, address + size) is a nonempty range clear of stage 2 and
 * stage 3, which are still running below the patch buffer. */
static int clear_of_loaders(uint32_t address, uint32_t size)
{
    uint32_t end = address + size;
    if (!size || end < address)
        return 0;
    return end <= FM_STAGE3_LOADERS_BASE || address >= FM_STAGE3_PATCH_BUFFER;
}

static int overlaps(uint32_t a, uint32_t a_size, uint32_t b, uint32_t b_size)
{
    return a < b + b_size && b < a + a_size;
}

/* The patch's boot-file directory goes where the patch says; its header
 * records its whole extent, file buffers included. A directory that is not
 * clear of the loaders and the resident part is a refusal, like any other
 * malformed table; a file that is absent or too large is only recorded, and
 * its owner reads it later. */
static void read_boot_files(const struct fm_stage3_handoff *handoff)
{
    struct fm_boot_files header;
    struct fm_boot_files *files = (struct fm_boot_files *)patch.boot_files_address;

    if (!patch.boot_files_size)
        return;
    if (patch.boot_files_size < sizeof header)
        header.size = 0;
    else
        memcpy(&header, patch.file + patch.boot_files_offset, sizeof header);
    if (header.size < patch.boot_files_size ||
        !clear_of_loaders(patch.boot_files_address, header.size) ||
        overlaps(patch.boot_files_address, header.size,
                 patch.resident_address, patch.resident_size)) {
        patch.error_field = FM_BOOT_PATCH_FIELD_BOOT_FILES;
        patch.error_expected = header.size;
        patch.error_found = patch.boot_files_address;
        refuse(handoff);
    }
    memmove(files, patch.file + patch.boot_files_offset, patch.boot_files_size);
    if (fm_boot_files_load(files, header.size, read_boot_file, &store) < 0)
        refuse_text(handoff, "the boot-file directory is malformed");
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_BOOT_FILES);
}

static void install_patch(const struct fm_stage3_handoff *handoff)
{
    char hash[X70_OTA_HASH_SIZE];
    char path[X70_OTA_PATH_SIZE];
    unsigned int length = 0;
    void *staged;
    int result;

    if (select_manifest(handoff) < 0)
        refuse_read(handoff, "the release manifest did not reparse");
    if (x70_ota_manifest_hash(&selected, FM_STAGE3_PATCH_PATH, hash) != 1)
        refuse_text(handoff, "the release lists no /firmware.patch");
    if (x70_ota_store_path(&store, hash, path, sizeof path) < 0)
        refuse_text(handoff, "the stored /firmware.patch name is invalid");
    fm_boot_patch_crc_start(&patch_crc);
    patch_staged = 0;
    sd.received = check_received;
    result = read_whole_file(&store, path, (void *)FM_STAGE3_PATCH_BUFFER,
                             FM_STAGE3_PATCH_BUFFER_CAPACITY, 1, &patch_staged, &length);
    sd.received = 0;
    staged = patch_staged;
    if (result < 0)
        refuse_read(handoff, "/firmware.patch is missing from the card");
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_PATCH_READ);
    result = fm_boot_patch_parse(staged, (uint32_t)length, firmware, &patch_crc, &patch);
    if (result != FM_BOOT_PATCH_OK)
        refuse(handoff);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_PARSED);
    /* The resident part goes where the patch says, clear of the loaders. It
     * may land on the patch file only at or below its own staged bytes: the
     * copy and the decode read each word before writing over it. */
    if (!clear_of_loaders(patch.resident_address, patch.resident_size) ||
        (overlaps(patch.resident_address, patch.resident_size,
                  (uint32_t)(uintptr_t)staged, (uint32_t)length) &&
         patch.resident_address > (uint32_t)(uintptr_t)staged + patch.resident_offset)) {
        patch.error_field = FM_BOOT_PATCH_FIELD_RESIDENT;
        patch.error_expected = (uint32_t)(uintptr_t)staged;
        patch.error_found = patch.resident_address;
        refuse(handoff);
    }
    result = fm_boot_patch_verify(&patch);
    if (result != FM_BOOT_PATCH_OK)
        refuse(handoff);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_VERIFIED);
    result = fm_boot_patch_apply_immediate(&patch);
    if (result != FM_BOOT_PATCH_OK)
        refuse_text(handoff, "applying the immediate runs failed");
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_IMMEDIATE);
    result = fm_boot_patch_copy_resident(&patch);
    if (result != FM_BOOT_PATCH_OK)
        refuse_text(handoff, "copying the resident part failed");
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_RESIDENT);
    read_boot_files(handoff);
}

/* Copy the body's firmware id stage 2 identified ("X70-110"): 1 to 23
 * printable ASCII bytes, the boot-patch header's limit. */
static int take_firmware(const char *id)
{
    unsigned int length = 0;
    if (!id)
        return -1;
    while (id[length]) {
        if (length + 1 >= sizeof firmware || id[length] < 0x21 || id[length] > 0x7e)
            return -1;
        firmware[length] = id[length];
        ++length;
    }
    firmware[length] = 0;
    return length ? 0 : -1;
}

int fm_stage3_main(const struct fm_stage3_handoff *handoff)
{
    stage3_cycles = fm_boot_cycles_snapshot();
    if (!handoff || handoff->version != FM_STAGE3_INTERFACE_VERSION ||
        handoff->size != sizeof *handoff || take_firmware(handoff->firmware) < 0)
        return 0;
    /* Keep the selected release in our own storage. The polled SD
     * initialization returns with its caller's r4 changed (T10), so the
     * handoff cannot live only in a callee-saved register across the mount. */
    handed_off = *handoff;
    /* Every phase below is bound by instruction fetch and memory reads; the
     * stock loader enables the caches only after this program returns. */
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3);
    fm_boot_caches_enable(&caches);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_CACHES);
    if (mount_card(&handed_off) < 0)
        fm_camera_restart();
    open_session(&handed_off);
    install_patch(&handed_off);
    patch_cycles = fm_boot_cycles_snapshot();
    patch_cycles_captured = 1;
    if (persist_outcome(&handed_off, X70_OTA_BOOT_RUNNING, 0, "") < 0)
        fm_camera_restart();
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_RECORDED);
    x70_fatfs_unmount(&fatfs);
    fm_boot_caches_restore(&caches);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE3_DONE);
    return 0;
}
