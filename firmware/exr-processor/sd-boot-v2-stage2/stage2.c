/* EXR II stage 2: choose a FujiMod release from the card and load stage 3.
 *
 * The NAND bootloader loads this image at FM_STAGE2_BASE and calls its first
 * byte. Returning lets stock stage 1 run. The program uses the polled SD0
 * driver, or the card bridge on a body that has one, FatFs and the atomic
 * store. It identifies SD boots from NAND but
 * never hashes store contents, whose hashes were checked when they entered
 * the store. */
#include "fm_sd_host.h"
#include "fm_sd_fatfs.h"
#include "x70_fatfs_store.h"
#include "x70_ota_store.h"
#include "fm_stage3_handoff.h"
#include "fm_stage2_boot_record.h"
#include "x70_ota_cycles.h"
#include "fm_boot_timeline.h"
#include "fm_boot_caches.h"
#include "stage2_facts.h"
#include "sd_progress.h"
#include "sd0_board.h"
#include "boot_card_bridge.h"

#include <string.h>

typedef unsigned int u32;

struct fm_stage2_control {
    u32 magic;
    u32 chained;
    u32 boot_lr;
    u32 check;
};

struct fm_stage2_chain_args {
    u32 source;
    u32 destination;
    u32 length;
    u32 entry;
    u32 control;
    u32 boot_lr;
    u32 firmware;
};

extern int fm_stage2_down_held(const char *firmware);
extern void fm_stage2_chain_stub(struct fm_stage2_chain_args *args);
extern const char fm_stage2_chain_stub_end[];

static struct FM_SDHost sd __attribute__((aligned(512)));

static void progress_sd(unsigned int step)
{
    fm_sd_progress(step, sd.last_command, sd.last_normal_status,
                   sd.last_error_status);
}
/* FatFs uses the trailing win[] member as its sector buffer. Keep the whole
 * volume on a sector boundary; the polled driver relies on that buffer
 * alignment for its single-sector transfer path. */
static struct x70_fatfs fatfs __attribute__((aligned(512)));
static struct x70_fatfs_store files;
static struct x70_fatfs_block_device device;
static struct x70_ota_store store;
static struct x70_ota_manifest manifest_a;
static struct x70_ota_manifest manifest_b;
static struct x70_ota_state_workspace state_workspace;
static struct fm_boot_caches caches;
/* Chain arguments and identity must survive replacement of stage-2 BSS. */
#define chain_args (*(struct fm_stage2_chain_args *)(FM_STAGE2_CONTROL_BASE + 32u))
/* The bootloader hands the firmware id to stage 2 in r0 as a NUL-terminated
 * string in stage-1 code space. Stage 2 keeps its own copy: stage 3 patches
 * stage 1, and the record and handoff outlive that. */
static char firmware_name[FM_STAGE2_RECORD_FIRMWARE];

/* Identifies the installed body from its NAND section table (identity.c). */
extern const char *fm_stage2_identify(void);

/* Copies the bootloader's firmware id into stage-2 memory, or identifies NAND
 * when the id is zero. Returns zero for a missing, empty, unterminated or
 * unknown id, so a malformed handoff boots stock. */
static const char *keep_firmware(const char *firmware)
{
    unsigned int index;
    if (firmware == 0)
        firmware = fm_stage2_identify();
    if (firmware == 0)
        return 0;
    for (index = 0; index < FM_STAGE2_RECORD_FIRMWARE; ++index) {
        firmware_name[index] = firmware[index];
        if (firmware[index] == 0)
            return index != 0 ? firmware_name : 0;
    }
    return 0;
}

static void stage2_delay(void *context, u32 units)
{
    volatile u32 count = (units ? units : 1u) * 256u;
    (void)context;
    while (count)
        --count;
}

/* Stage 2 performs no downloads. The store still requires a SHA-256
 * interface for code shared with the update client; these operations refuse
 * rather than pretend to hash. */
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

static int read_whole_file(struct x70_ota_store *ota, const char *path,
                           void *destination, unsigned int capacity,
                           unsigned int *length)
{
    const struct x70_ota_file_ops *ops = ota->files;
    uint32_t size;
    unsigned int total = 0;
    void *file;
    int result;

    result = ops->size(ops->context, path, &size);
    if (result < 0)
        return result;
    if (size == 0 || size > capacity)
        return X70_OTA_ERROR_SIZE;
    result = ops->open(ops->context, path, X70_OTA_OPEN_READ, &file);
    if (result < 0)
        return result;
    while (total < size) {
        int count = ops->read(ops->context, file, (char *)destination + total,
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

/* Returns only on failure. On success the stub copies the new image over
 * this program and jumps to it, so this stack frame is never used again. */
static int chain_stage2(struct x70_ota_store *ota, u32 boot_lr,
                        const char *firmware, u32 source)
{
    unsigned int length = 0;
    unsigned int rounded;
    unsigned int stub_size;
    int result;

    result = read_whole_file(ota, FM_STAGE2_NEW, (void *)FM_STAGE2_CHAIN_SOURCE,
                             FM_STAGE2_CHAIN_CAPACITY - 4u, &length);
    if (result < 0)
        return result;
    rounded = (length + 3u) & ~3u;
    memset((char *)FM_STAGE2_CHAIN_SOURCE + length, 0, rounded - length);
    stub_size = (unsigned int)(fm_stage2_chain_stub_end -
        (const char *)(void *)fm_stage2_chain_stub);
    if (stub_size == 0 || stub_size > FM_STAGE2_STUB_CAPACITY - 0x100u)
        return X70_OTA_ERROR_SIZE;

    x70_fatfs_unmount(&fatfs);
    /* The stub and the new image run uncached, from memory. */
    fm_boot_caches_restore(&caches);
    memcpy((void *)FM_STAGE2_STUB_BASE,
           (const void *)(void *)fm_stage2_chain_stub, stub_size);
    chain_args.source = FM_STAGE2_CHAIN_SOURCE;
    chain_args.destination = FM_STAGE2_BASE;
    chain_args.length = rounded;
    chain_args.entry = FM_STAGE2_BASE;
    chain_args.control = FM_STAGE2_CONTROL_BASE;
    chain_args.boot_lr = boot_lr;
    memcpy((void *)(FM_STAGE2_CONTROL_BASE + 16u), firmware,
           FM_STAGE2_RECORD_FIRMWARE);
    chain_args.firmware = FM_STAGE2_CONTROL_BASE + 16u;
    *(volatile u32 *)(FM_STAGE2_CONTROL_BASE + 60u) = source;
    ((void (*)(struct fm_stage2_chain_args *))FM_STAGE2_STUB_BASE)(&chain_args);
    return X70_OTA_ERROR_IO;
}

/* Brings up the SD card on SD0 and fills the block device. */
static int open_sd0(void)
{
    int result;
    fm_sd_progress(FM_SD_PROGRESS_SD_WAIT, 61u, 0, 0);
    fm_sd0_board_select();
    result = FM_SDHost_configure(&sd, FM_STAGE2_SD_BASE,
                              FM_STAGE2_SD_INITIALIZATION_CLOCK,
                              FM_STAGE2_SD_TRANSFER_CLOCK,
                              FM_STAGE2_SD_POLL_LIMIT, stage2_delay, 0);
    if (result != FM_SD_OK) {
        fm_sd_progress(FM_SD_PROGRESS_SD_WAIT, 61u, 0, (unsigned int)(-result));
        return -1;
    }
    sd.parent_clock = fm_sd0_parent_clock;
    sd.progress = fm_sd_progress_driver;
    /* The loader that read FM_EXR2.BIN leaves the card identified and
     * powered (README, "Loader contract"); identify it again only if it
     * cannot be adopted. */
    result = FM_SDHost_adopt(&sd);
    if (result != FM_SD_OK)
        result = FM_SDHost_initialize(&sd);
    if (result != FM_SD_OK)
        return -1; /* Keep the last command or wait witness. */
    progress_sd(FM_SD_PROGRESS_SD_INIT);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_SD_READY);
    /* CMD6 high speed; a failed switch or transfer uses the ROM clock. */
    (void)FM_SDHost_high_speed(&sd, FM_SD0_HIGH_SPEED_CLOCK, fm_sd0_parent_clock, 0);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_SD_FAST);
    return FM_SDHost_fatfs_device(&sd, &device) == FM_SD_OK ? 0 : -1;
}

static int mount_card(const char *firmware)
{
    int result = FM_bootCardBridge_open(firmware, &device);
    if (result == FM_BootCardBridge_READY) {
        fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_SD_READY);
        fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_SD_FAST);
    } else if (result != FM_BootCardBridge_NONE) {
        fm_sd_progress(FM_SD_PROGRESS_SD_INIT, FM_SD_PROGRESS_NO_COMMAND, 0,
                       (unsigned int)(-result));
        return -1;
    } else if (open_sd0() != 0) {
        return -1;
    }
    progress_sd(FM_SD_PROGRESS_FAT_MOUNT);
    result = x70_fatfs_mount(&fatfs, &device);
    if (result != 0) {
        /* FatFs initializes the device again. Preserve an initialization
         * wait witness; report a filesystem error after a successful init. */
        if (sd.initialized)
            progress_sd(FM_SD_PROGRESS_FAT_MOUNT);
        return -1;
    }
    sd.progress = 0;
    progress_sd(FM_SD_PROGRESS_FAT_MOUNT);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_MOUNTED);
    x70_fatfs_store_init(&files, &fatfs);
    store.files = x70_fatfs_store_ops(&files);
    store.sha256 = &sha256_ops;
    store.base = "";
    store.firmware = firmware;
    return 0;
}

static int run(const char *firmware)
{
    volatile struct fm_stage2_control *control =
        (volatile struct fm_stage2_control *)FM_STAGE2_CONTROL_BASE;
    volatile struct fm_stage2_boot_record *record =
        (volatile struct fm_stage2_boot_record *)FM_STAGE2_RECORD_BASE;
    const char *identity;
    struct x70_ota_boot_plan plan;
    const struct x70_ota_manifest *selected;
    struct fm_stage3_handoff handoff;
    struct x70_ota_last_boot last_boot;
    char hash[X70_OTA_HASH_SIZE];
    char path[X70_OTA_PATH_SIZE];
    unsigned int length = 0;
    u32 boot_lr = control->boot_lr;
    /* The chained decision must survive the card mount; keep it in memory
     * rather than in a register across mount_card. */
    static int chained;
    static u32 stage1_source;
    int result;
    unsigned long long stage2_cycles = fm_boot_cycles_snapshot();

    fm_boot_timeline_clear();
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2);

    fm_sd_progress(FM_SD_PROGRESS_STAGE2, FM_SD_PROGRESS_NO_COMMAND, 0, 0);
    chained = control->magic == 0x53433243u
        && control->check == 0xacbccdbcu
        && control->chained == 1u
        && boot_lr >= FM_STAGE2_BOOTLOADER_LOW
        && (boot_lr < FM_STAGE2_BOOTLOADER_HIGH
            || (boot_lr >= 0xfff00800u && boot_lr < 0xfff01000u));
    stage1_source = chained ? *(volatile u32 *)(FM_STAGE2_CONTROL_BASE + 60u)
                            : firmware ? X70_OTA_STAGE1_INTERNAL_FLASH : X70_OTA_STAGE1_SD_CARD;
    fm_boot_timeline_set(FM_BOOT_WORD_STAGE1_SOURCE, stage1_source);
    control->magic = 0;
    control->chained = 0;
    control->check = 0;
    fm_stage2_record_clear(record);

    fm_sd_progress(FM_SD_PROGRESS_IDENTITY, FM_SD_PROGRESS_NO_COMMAND, 0, 0);
    identity = keep_firmware(firmware);
    if (identity == 0)
        return 0;
    /* Manual SD boot takes priority. A chained trial already counted its attempt. */
    if (!chained && stage1_source == X70_OTA_STAGE1_INTERNAL_FLASH
        && fm_stage2_down_held(identity))
        return 0;
    /* After identification, whose NAND reads stay uncached: everything below
     * is bound by instruction fetch and memory reads. */
    fm_boot_caches_enable(&caches);

    if (mount_card(identity) < 0)
        return 0;
    memset(&last_boot, 0, sizeof last_boot);
    last_boot.stage1 = (enum x70_ota_stage1_source)stage1_source;
    last_boot.time_fields = X70_OTA_TIME_STAGE2;
    last_boot.stage2_cycles = stage2_cycles;
    progress_sd(FM_SD_PROGRESS_BOOT_PLAN);
    result = x70_ota_boot_plan(&store, &manifest_a, &manifest_b,
                               &state_workspace, FM_STAGE2_FILE, 0, chained, &last_boot,
                               &plan);
    if (result < 0) {
        x70_fatfs_unmount(&fatfs);
        return 0;
    }
    if (plan.stage2_action == X70_OTA_STAGE2_CHAIN) {
        if (chain_stage2(&store, boot_lr, identity, stage1_source) < 0)
            x70_fatfs_unmount(&fatfs);
        return 0;
    }
    if (plan.gen < 0) {
        x70_fatfs_unmount(&fatfs);
        return 0;
    }
    selected = plan.slot == 1 ? &manifest_b : &manifest_a;
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_PLANNED);
    progress_sd(FM_SD_PROGRESS_STAGE3_LOAD);
    if (x70_ota_manifest_hash(selected, FM_STAGE3_STORE_PATH, hash) != 1
            || x70_ota_store_path(&store, hash, path, sizeof path) < 0
            || read_whole_file(&store, path, (void *)FM_STAGE3_BASE,
                               FM_STAGE3_CAPACITY, &length) < 0) {
        struct x70_ota_state state;
        if (x70_ota_state_read(&store, &state, &state_workspace) >= 0 &&
            state.last_boot.present) {
            state.last_boot.result = X70_OTA_BOOT_NO_RELEASE;
            memcpy(state.last_boot.error, "stage 3 is missing or unreadable",
                   sizeof "stage 3 is missing or unreadable");
            (void)x70_ota_state_write(&store, &state);
        }
        x70_fatfs_unmount(&fatfs);
        return 0;
    }
    x70_fatfs_unmount(&fatfs);
    fm_boot_timeline_mark(FM_BOOT_STEP_STAGE2_STAGE3_LOADED);

    fm_stage2_record_publish(record, identity,
        (unsigned int)selected->gen, (unsigned int)selected->slot,
        (unsigned int)chained);

    handoff.version = FM_STAGE3_INTERFACE_VERSION;
    handoff.size = sizeof handoff;
    handoff.firmware = identity;
    handoff.manifest = selected->text;
    handoff.manifest_length = (unsigned int)selected->length;
    handoff.gen = (unsigned int)selected->gen;
    handoff.slot = (unsigned int)selected->slot;
    handoff.chained = (unsigned int)chained;
    handoff.sd_rca = sd.rca;
    handoff.sd_sector_count = sd.sector_count;
    progress_sd(FM_SD_PROGRESS_STAGE3);
    /* Stage 3 starts from the state the loader handed over. */
    fm_boot_caches_restore(&caches);
    ((fm_stage3_entry)FM_STAGE3_BASE)(&handoff);
    return 0;
}

/* r0 is the installed firmware id, or zero for universal button SD boot. */
int fm_stage2_main(const char *firmware)
{
    int result = run(firmware);
    /* The loader continues from the state it handed over; restoring again
     * after a handoff that already restored is harmless. */
    fm_boot_caches_restore(&caches);
    return result;
}
