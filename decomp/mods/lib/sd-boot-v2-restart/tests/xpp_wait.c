#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_xpp_loader_stamp.h"
#include "fm_xpp_restart.h"
#include "x70_checksum.h"
#include "x70_ota_store.h"

extern volatile uint32_t fm_xpp_restart_gate;

volatile unsigned char ui_mode = 3, ui_mode_pending;
unsigned char xpp_restart_release_record[64];
const char x70_ota_release_identity[] = "XT20-211";

/* The host exercises admission and queue submission. SRAM execution has its
 * own native tests, so this fixture only needs aligned nonempty code spans. */
#ifdef __APPLE__
#define HOST_RODATA ".pushsection __TEXT,__const\n"
#define HOST_SYMBOL(name) "_" #name
#else
#define HOST_RODATA ".pushsection .rodata\n"
#define HOST_SYMBOL(name) #name
#endif
#define HOST_SPAN(start, end) \
        ".p2align 2\n.globl " HOST_SYMBOL(start) "," HOST_SYMBOL(end) "\n" \
        HOST_SYMBOL(start) ": .long 0\n" HOST_SYMBOL(end) ":\n"
__asm__(HOST_RODATA
        HOST_SPAN(fm_xpp_sd_reload_start, fm_xpp_sd_reload_end)
        HOST_SPAN(fm_xpp_sd_reload_peer_start, fm_xpp_sd_reload_peer_end)
        ".popsection\n");

static unsigned char loader[118784];
static unsigned int offset, polls, quiet_until, epoch, read_count, requests;
static int fail_shutdown, remove_card, keep_busy;

int FM_Cardio_busy(void) { return 0; }
int FM_Cardio_ready(void) { return 1; }
int FM_Cardio_stockBusy(void) { return keep_busy || polls < quiet_until; }
unsigned int FM_Cardio_mediaEpoch(void) { return epoch; }
int cfgstore_get8_wrapper(unsigned int index) { (void) index; return 0; }

int dispatch_delay_request(int milliseconds)
{
    assert(milliseconds == 10);
    ++polls;
    return 0;
}

int sys_submit_power_off_request(const unsigned int words[3])
{
    assert(words[0] == 0x86 && words[1] == 0 && words[2] == 0);
    assert(!FM_Cardio_stockBusy() && fm_xpp_restart_gate);
    ++requests;
    return fail_shutdown;
}

void xpp_cache_clean_va(const void *address, unsigned int size)
{
    assert(address && size);
}

static int size_file(void *context, const char *path, uint32_t *bytes)
{
    (void) context;
    assert(!strcmp(path, "FFBOOT.BIN"));
    *bytes = sizeof loader;
    return 0;
}

static int open_file(void *context, const char *path, int mode, void **file)
{
    (void) context;
    assert(!strcmp(path, "FFBOOT.BIN") && mode == X70_OTA_OPEN_READ);
    offset = 0;
    *file = loader;
    return 0;
}

static int read_file(void *context, void *file, void *data, unsigned int bytes)
{
    (void) context;
    assert(file == loader && bytes <= sizeof loader - offset);
    memcpy(data, loader + offset, bytes);
    offset += bytes;
    ++read_count;
    return (int) bytes;
}

static int close_file(void *context, void *file)
{
    (void) context;
    assert(file == loader && offset == sizeof loader);
    quiet_until = polls + 200;
    if (remove_card) ++epoch;
    return 0;
}

static void reset(void)
{
    fm_xpp_restart_gate = 0;
    offset = polls = epoch = requests = read_count = 0;
    quiet_until = 2;
    fail_shutdown = remove_card = keep_busy = 0;
}

int main(void)
{
    static unsigned char scratch[32768];
    const struct x70_ota_file_ops files = {
        .size = size_file, .open = open_file, .read = read_file, .close = close_file,
    };
    const struct x70_ota_store store = {.files = &files, .firmware = x70_ota_release_identity};
    struct fm_stage2_boot_record record;
    struct fm_xpp_loader_stamp stamp;
    fm_stage2_record_publish(&record, x70_ota_release_identity, 1, 0, 0);
    stamp.magic = FM_XPP_LOADER_STAMP_MAGIC;
    stamp.bytes = sizeof loader;
    stamp.crc32 = x70_crc32(loader, sizeof loader);
    stamp.release_check = record.check;
    stamp.check = fm_xpp_loader_stamp_check(stamp.bytes, stamp.crc32, stamp.release_check);
    memcpy(xpp_restart_release_record, &record, sizeof record);
    memcpy(xpp_restart_release_record + FM_XPP_LOADER_STAMP_OFFSET, &stamp, sizeof stamp);

    reset();
    assert(FM_XppRestart_request(&store, scratch, sizeof scratch) == 0);
    assert(polls == 202 && read_count == 4 && requests == 1 && fm_xpp_restart_gate);

    reset();
    remove_card = 1;
    assert(FM_XppRestart_request(&store, scratch, sizeof scratch) == FM_XPP_RESTART_BUSY);
    assert(polls == 2 && !requests && !fm_xpp_restart_gate);

    reset();
    keep_busy = 1;
    assert(FM_XppRestart_request(&store, scratch, sizeof scratch) == FM_XPP_RESTART_BUSY);
    assert(polls == 500 && !requests && !read_count && !fm_xpp_restart_gate);

    reset();
    fail_shutdown = -1;
    assert(FM_XppRestart_request(&store, scratch, sizeof scratch) == FM_XPP_RESTART_REJECTED);
    assert(requests == 1 && !fm_xpp_restart_gate);
}
