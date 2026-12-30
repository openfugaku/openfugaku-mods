#include "sd_host.h"
#include "sd_card.h"
#include "x70_fatfs.h"
#include "x70_checksum.h"
#include "aarch64_boot.h"
#include "card_boot.h"
#include "board.h"
#include "xh2_host.h"
#ifndef XP5_HANDOFF_RESULT
#define XP5_HANDOFF_RESULT 1
#endif
#ifndef XP5_DIAGNOSTIC_TELEMETRY
#define XP5_DIAGNOSTIC_TELEMETRY 1
#endif
#ifndef XP5_EXTENT_ZERO_RUNS
#define XP5_EXTENT_ZERO_RUNS 1
#endif
#ifndef XP5_CARD_BOOT
#define XP5_CARD_BOOT 1
#endif
#if !defined(XP5_SD_INHERITED) && !XP5_BOARD_OPERATIONS
#error "Cold board initialization requires XP5_BOARD_OPERATIONS"
#endif
#define XP5_HAS_DIAGNOSTIC_STOP (XP5_DIAGNOSTIC_TELEMETRY || XP5_HANDOFF_RESULT)
#if XP5_DIAGNOSTIC_TELEMETRY || XP5_HANDOFF_RESULT
#include "marble_led_packet.h"
#endif
#if XP5_HANDOFF_RESULT
#include "card_result.h"
#include "handoff_result.h"
#endif
#ifdef XP5_SPEED
#if defined(XP5_INTERNAL_FLASH) || defined(XP5_READ_ONLY_STARTUP)
#error "The speed options belong to the default card build"
#endif
#include "speed.h"
static void speed_high_speed(void);
static int speed_valid(void);
#endif

/* Two builds share this file. The default one is the card-resident loader: the card carries
 * the setup tables as well (setup_sd_card_boot.enabled), and only then are the parked cores
 * held, RAM 0 gated and the reset entry kept back during the load. With
 * -DXP5_INTERNAL_FLASH the card carries the RAM image alone and the installed flash stays
 * attached; that build always holds, gates and keeps the entry back, releases the cores only
 * once the CRC has passed, and can continue from the installed flash after a failed load.
 * A third build, -DXP5_READ_ONLY_STARTUP, only reads FFBOOT.BIN into spare DRAM and checks it:
 * it writes no RAM 0, holds and gates nothing, and returns to the stock bootstrap, whatever
 * the card does. The one exception is a RAM 0 that changed while it ran: that halts.
 * A fourth build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT, is that read-only build plus one
 * proven redirect: it checks that a range of the DRAM copy equals the installed flash and, only
 * then (and only with the packager's `apply`), changes one word of the stock reset image so that
 * the stock stage copies that range from the DRAM copy (see checked_redirect.h).
 * A fifth build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT -DXP5_COPY_STUB, replaces that one
 * word by a stub (copy_stub.S) that the loader writes into dead padding of the stock reset image:
 * the stage's copy call goes through it, and it checks the DRAM copy and the destination at the
 * moment of use and falls back to the flash copy (see copy_stub.h).
 * A sixth build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT -DXP5_COPY_STUB -DXP5_MARKER, no
 * longer requires the DRAM copy of section 0 to equal the flash: it proves it equal, then applies a
 * small set of named words to the copy itself (marker.h), proves the result against the flash word
 * for word except those words, and binds the copy stub to the CRC-32 of the changed section.
 * A seventh build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT -DXP5_COPY_STUB -DXP5_OS, leaves section 0
 * to the flash and binds the stub (os_stub.S) to the stage's load of the OS section instead: the stub runs the
 * stage's own load (a hardware decode of a compressed flash range), compares the decode with the DRAM copy
 * word for word and only then writes the copy over the destination (see os.h).
 * An eighth build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT -DXP5_COPY_STUB -DXP5_EXIF, binds the same call
 * to a stub (exif_stub.S) that lets the stage's decode run, checks a few named words of it against their bound
 * stock values and only then writes the new values with the CPU: no OS bytes come from the card (see exif.h).
 * A ninth build, -DXP5_READ_ONLY_STARTUP -DXP5_CHECKED_REDIRECT -DXP5_COPY_STUB -DXP5_HOOK, uses the same route
 * (a hook stub of the same kind, hook_stub.S, with a table of sixteen words) for thirteen words that are a branch
 * at the entry of one OS function and a small program in alignment padding of the OS's code (see hook.h).
 *
 * Every build runs the board rows, the host prelude and the ordered host setups (board.h). Only the
 * default build runs the request's diagnostic stops (1-5: lamp marks, red error blinks and lamp
 * packets, the stop-5 result file FFRESULT.BIN), fills the RAM prefix's listed zero runs instead of
 * reading them, and reads the rest of the image straight to its address. The other builds refuse a
 * diagnostic stop and a result file and read every byte; the read-only builds also refuse a core
 * release. */
#if defined(XP5_CHECKED_REDIRECT) && !defined(XP5_READ_ONLY_STARTUP)
#error "XP5_CHECKED_REDIRECT is the read-only build plus a checked redirect"
#endif
#if defined(XP5_COPY_STUB) && !defined(XP5_CHECKED_REDIRECT)
#error "XP5_COPY_STUB is the checked-redirect build plus a copy stub"
#endif
#if defined(XP5_MARKER) && !defined(XP5_COPY_STUB)
#error "XP5_MARKER is the copy-stub build plus a marker in the section"
#endif
#if defined(XP5_OS) && (!defined(XP5_COPY_STUB) || defined(XP5_MARKER))
#error "XP5_OS is the copy-stub build with an OS stub, and not the marker build"
#endif
#if defined(XP5_EXIF) && (!defined(XP5_COPY_STUB) || defined(XP5_MARKER) || defined(XP5_OS))
#error "XP5_EXIF is the copy-stub build with a named-word stub, and neither the marker nor the OS build"
#endif
#if defined(XP5_HOOK) && (!defined(XP5_COPY_STUB) || defined(XP5_MARKER) || defined(XP5_OS) || defined(XP5_EXIF))
#error "XP5_HOOK is the copy-stub build with a hook stub, and none of the marker, OS and Exif builds"
#endif
#ifdef XP5_INTERNAL_FLASH
#ifdef XP5_READ_ONLY_STARTUP
#error "XP5_INTERNAL_FLASH and XP5_READ_ONLY_STARTUP are separate builds"
#endif
#include "internal_flash.h"
#define LOAD_GATED 1
#define SECONDARY_SGI(core) setup_sd_internal_flash.secondary_sgi[core]
#define FAIL(error) do { if (internal_flash_fallback(error)) return; fail(error); } while (0)
#elif defined(XP5_READ_ONLY_STARTUP)
#include "read_only.h"
#ifdef XP5_CHECKED_REDIRECT
#include "checked_redirect.h"
#endif
#ifdef XP5_COPY_STUB
#include "copy_stub.h"
#endif
#ifdef XP5_MARKER
#include "marker.h"
#endif
#ifdef XP5_OS
#include "os.h"
#endif
#ifdef XP5_EXIF
#include "exif.h"
#endif
#ifdef XP5_HOOK
#include "hook.h"
#endif
#define LOAD_GATED 0
#define SECONDARY_SGI(core) 0
#define FAIL(error) fail(error)
#else
#if XP5_CARD_BOOT
#define LOAD_GATED setup_sd_card_boot.enabled
#define SECONDARY_SGI(core) setup_sd_card_boot.secondary_sgi[core]
#else
#define LOAD_GATED 0
#define SECONDARY_SGI(core) 0
#endif
#define FAIL(error) fail(error)
#endif

extern const uint32_t boot_setup_initialize_call;
extern const uint32_t boot_setup_ram_entry_load;
extern void boot_setup_initialize(void);
extern void boot_setup_delay(uint32_t units);
/* The prelude's lamp: green, red, or both off (setup_entry.c). */
#if XP5_HAS_DIAGNOSTIC_STOP || defined(XP5_READ_ONLY_STARTUP)
extern void xp5_setup_lamp(int green, int red);
extern int xp5_setup_diagnostic_enabled(void);
#endif

#if XP5_EXTENT_ZERO_RUNS
/* ABI 3 lists the RAM prefix's zero runs: sorted, sector-aligned ranges past
 * its first page that hold only zeros. The default build fills them instead of
 * reading them; the CRC still covers them. */
#define SETUP_SD_ZERO_RUNS 16
#define XP5_REQUEST_ABI 3
struct setup_sd_zero_run { uint64_t offset, bytes; };
struct setup_sd_request {
    uint64_t abi, bytes, crc32, startup_ms, poll_limit, diagnostic_stop;
    uint64_t zero_runs;
    struct setup_sd_zero_run zero[SETUP_SD_ZERO_RUNS];
};
_Static_assert(sizeof(struct setup_sd_request) == 312, "setup SD request ABI");
#elif XP5_HAS_DIAGNOSTIC_STOP
#define XP5_REQUEST_ABI 3
struct setup_sd_request {
    uint64_t abi, bytes, crc32, startup_ms, poll_limit, diagnostic_stop;
};
_Static_assert(sizeof(struct setup_sd_request) == 48, "setup SD request ABI");
#else
#define XP5_REQUEST_ABI 1
struct setup_sd_request { uint64_t abi, bytes, crc32, startup_ms, poll_limit; };
_Static_assert(sizeof(struct setup_sd_request) == 40, "setup SD request ABI");
#endif
volatile struct setup_sd_request setup_sd_request = { .abi = XP5_REQUEST_ABI };
struct setup_sd_progress {
    uint64_t magic, stage, error, loaded, crc32, stock_delay_scale, current_el, sctlr;
} __attribute__((aligned(64)));
volatile struct setup_sd_progress setup_sd_progress;
static uint8_t bounce[4096] __attribute__((aligned(64)));
static struct sd_card card;
#if XP5_DIAGNOSTIC_TELEMETRY
static struct sd_card_ocr_trace ocr_trace;
/* Per host variant: OCR bits 31:8 with the card stage (0 on success), or
 * 0xf0 | -host error when root setup failed. */
volatile uint32_t setup_sd_host_variant_results[8];
#endif
#if XP5_HANDOFF_RESULT
volatile uint32_t setup_sd_handoff_values[16];
#endif
#if XP5_DIAGNOSTIC_TELEMETRY || XP5_HANDOFF_RESULT
static volatile uint8_t ocr_packet[9];
#endif
static struct x70_fatfs volume;
static FIL file;
static struct x70_fatfs_block_device device = {0, 0, 0, 0, 0, 0, 0};
#if XP5_CARD_BOOT
volatile struct setup_sd_card_boot setup_sd_card_boot = { .abi = 1 };
volatile struct setup_sd_runtime setup_sd_runtime = { .abi = 1 };
#endif
#if defined(XP5_INTERNAL_FLASH) || XP5_CARD_BOOT
static uint32_t secondary_enabled[3];
static uint8_t reset_entry[16];
#endif

_Static_assert(sizeof(struct setup_sd_progress) == 64, "setup SD progress ABI");
_Static_assert(sizeof(struct setup_sd_card_boot) == 216, "card setup ABI");
_Static_assert(sizeof(struct setup_sd_runtime) == 40, "card runtime ABI");
_Static_assert(sizeof(struct setup_sd_read_request) == 32, "card read request ABI");

#ifdef XP5_FAIL_PATTERN
void xp5_lamp_bits16(unsigned value);
#endif

static void fail(int error) __attribute__((noreturn));
static void delay(void *context, uint32_t milliseconds);
#if XP5_DIAGNOSTIC_TELEMETRY
unsigned setup_sd_error_blinks(int error) __attribute__((noinline));
unsigned setup_sd_error_blinks(int error)
{
    /* Distinguish the three host-initialize returns in a diagnostic image. */
    if (error == -301) return 6;
    if (error == -302) return 7;
    if (error == -303) return 8;
    if (error == -305) return 9;
    return error <= -200 ? (unsigned)(-error / 100) : 1u;
}

unsigned setup_sd_card_error_detail(int error, uint64_t stage) __attribute__((noinline));
unsigned setup_sd_card_error_detail(int error, uint64_t stage)
{
    if (error < -405 || error > -401 || stage < 0x101 || stage > 0x10b)
        return 0;
    return (unsigned)((stage - 0x100) << 8) | (unsigned)(-400 - error);
}

unsigned setup_sd_ocr_timeout_reason(int error, uint64_t stage) __attribute__((noinline));
unsigned setup_sd_ocr_timeout_reason(int error, uint64_t stage)
{
    if (error != -403) return 0;
    if (stage >= 0x10c && stage <= 0x10d)
        return 0x400u | (unsigned)(stage - 0x10b);
    if (stage >= 0x10e && stage <= 0x110)
        return 0x500u | (unsigned)(stage - 0x10d);
    return 0;
}

static void blink_group(unsigned count)
{
    for (unsigned n = 0; n < count; ++n) {
        xp5_setup_lamp(0, 1);
        delay(0, 500);
        xp5_setup_lamp(0, 0);
        delay(0, 500);
    }
}

static void blink_green(unsigned count)
{
    for (unsigned n = 0; n < count; ++n) {
        xp5_setup_lamp(0, 0);
        delay(0, 500);
        xp5_setup_lamp(1, 0);
        delay(0, 500);
    }
}
#endif

#if XP5_DIAGNOSTIC_TELEMETRY || XP5_HANDOFF_RESULT
static void transmit_ocr_packet(unsigned field, uint32_t value)
{
    marble_led_packet(ocr_packet, field, value);
    xp5_setup_lamp(1, 1);
    delay(0, 120);
    xp5_setup_lamp(0, 0);
    delay(0, 120);
    for (unsigned byte = 0; byte < 9; ++byte) {
        for (int bit = 7; bit >= 0; --bit) {
            unsigned one = (ocr_packet[byte] >> bit) & 1u;
            xp5_setup_lamp(!one, one);
            delay(0, 30);
            xp5_setup_lamp(0, 0);
            delay(0, 30);
        }
    }
}
#endif

#if XP5_DIAGNOSTIC_TELEMETRY
static void transmit_ocr_trace(void) __attribute__((noreturn));
static void transmit_ocr_trace(void)
{
    for (;;) {
        transmit_ocr_packet(0, MARBLE_LED_CALIBRATION);
        transmit_ocr_packet(41, ocr_trace.first_cmd55);
        transmit_ocr_packet(36, ocr_trace.first_ocr);
        transmit_ocr_packet(42, ocr_trace.last_cmd55);
        transmit_ocr_packet(37, ocr_trace.last_ocr);
        transmit_ocr_packet(43, ocr_trace.first_present_state);
        transmit_ocr_packet(44, ocr_trace.last_present_state);
        transmit_ocr_packet(38, (uint32_t)ocr_trace.first_normal_status |
                                  ((uint32_t)ocr_trace.last_normal_status << 16));
        transmit_ocr_packet(45, setup_sd_host_observation_first[0]);
        transmit_ocr_packet(47, setup_sd_host_observation_first[1]);
        transmit_ocr_packet(49, setup_sd_host_observation_first[2]);
        transmit_ocr_packet(51, xp5_xh2_host_trace.gate);
        transmit_ocr_packet(52, xp5_xh2_host_trace.phase);
        transmit_ocr_packet(53, (uint32_t)setup_sd_progress.error);
        transmit_ocr_packet(54, xp5_xh2_host_trace.power_last);
        transmit_ocr_packet(55, xp5_xh2_host_trace.property_base_low);
        transmit_ocr_packet(56, xp5_xh2_host_trace.property_base_high);
        transmit_ocr_packet(57, xp5_xh2_host_trace.property_byte);
        transmit_ocr_packet(58, xp5_xh2_host_trace.present_last);
    }
}

static void transmit_variant_trace(void) __attribute__((noreturn));
static void transmit_variant_trace(void)
{
    for (;;) {
        transmit_ocr_packet(0, MARBLE_LED_CALIBRATION);
        for (uint32_t n = 0; n < setup_sd_host_variants.count && n < 8; ++n)
            transmit_ocr_packet(60 + n, setup_sd_host_variant_results[n]);
        transmit_ocr_packet(41, ocr_trace.last_cmd55);
        transmit_ocr_packet(43, ocr_trace.last_present_state);
        transmit_ocr_packet(53, (uint32_t)setup_sd_progress.error);
    }
}
#endif

static void fail(int error)
{
#ifdef XP5_INTERNAL_FLASH
    /* A halted loader takes no interrupt. (The default build keeps its fail() as it is.) */
    __asm__ volatile("msr daifset, #0xf" : : : "memory");
#endif
    setup_sd_progress.error = (uint64_t)(int64_t)error;
    __asm__ volatile("dsb sy" : : : "memory");
#if XP5_DIAGNOSTIC_TELEMETRY
    /* Diagnostic builds blink the error band on the red lamp so a physical
     * trial can report which initialize_card step failed without reading
     * memory. Host errors -301, -302, -303 and -305 blink six, seven, eight
     * and nine times; other -100..-103 blink once, -200 twice, -400 four
     * times, etc. diagnostic_stop 4 or 5 selects blink/packet mode; stock
     * boot (0) and the marker stops (1-3) keep the silent wfi park. */
    if (setup_sd_request.diagnostic_stop >= 4) {
        if (setup_sd_request.diagnostic_stop == 5 && setup_sd_host_variants.count)
            transmit_variant_trace();
        if (setup_sd_request.diagnostic_stop == 5 && xp5_xh2_host_trace.phase)
            transmit_ocr_trace();
        unsigned ocr_blinks = setup_sd_ocr_timeout_reason(error, setup_sd_progress.stage);
        if ((ocr_blinks >> 8) == 5) transmit_ocr_trace();
        if (ocr_blinks) {
            for (;;) {
                blink_group(ocr_blinks >> 8);
                delay(0, 2500);
                blink_group(ocr_blinks & 0xffu);
                delay(0, 4000);
            }
        }
        unsigned detail = setup_sd_card_error_detail(error, setup_sd_progress.stage);
        if (detail) {
            for (;;) {
                blink_group(detail >> 8);
                delay(0, 2500);
                blink_group(detail & 0xff);
                delay(0, 4000);
            }
        }
        unsigned step = setup_sd_error_blinks(error);
        for (;;) {
            blink_group(step);
            delay(0, 1500);
        }
    }
#endif
#ifdef XP5_FAIL_PATTERN
    xp5_lamp_bits16((unsigned)((int64_t)error & 0xffff));
#endif
    for (;;) __asm__ volatile("wfi");
}

static void delay(void *context, uint32_t milliseconds)
{
    (void)context;
    /* Reuse the setup timer's 48-cycle unit instead of assuming CNTFRQ/CNTPCT
     * were configured by the ROM. The boot callbacks request at most 1000 ms. */
    boot_setup_delay(milliseconds * 1000u);
}

static int read_blocks(void *context, uint32_t lba, uint32_t sectors, void *buffer)
{
    (void)context;
    return sd_card_read_blocks(setup_sd_board_host(), &card, lba, sectors, buffer,
                              (uint32_t)setup_sd_request.poll_limit, delay, 0, 0, 0);
}

#ifdef XP5_SD_INHERITED
/* X-E5 inherits the boot ROM host setup because cold setup is incompatible. The sequence is
 * shared with the SD boot v2 loader: setup_sd_board_inherited_host (board.c) and
 * sd_card_initialize_inherited (lib/marble-sd). */
static int initialize_card(void)
{
    struct sd_inherited_result started = sd_card_initialize_inherited(
        setup_sd_board_inherited_host(), (uint32_t)setup_sd_request.poll_limit, delay, 0, &card);
    switch (started.step) {
    case SD_INHERITED_LINES: return -200 + started.code;
    case SD_INHERITED_CLOCK: return -300 + started.code;
    case SD_INHERITED_CARD: return -400 + started.code;
    case SD_INHERITED_READY: break;
    }
    if (card.sector_count > UINT32_MAX) return -500;
    device.sector_count = (uint32_t)card.sector_count;
    device.read = read_blocks;
    int result = x70_fatfs_mount(&volume, &device);
    return result ? -500 + result : 0;
}
#else
#if XP5_DIAGNOSTIC_TELEMETRY
static void mark_final_rmw_before_read(void)
{
    xp5_setup_lamp(1, 0);
}

static void mark_final_rmw_after_read(void)
{
    xp5_setup_lamp(0, 0);
    for (;;) __asm__ volatile("wfi");
}

static int initialize_card_commands(uint32_t *card_stage)
{
    uint32_t stage = 0;
    int result = sd_card_initialize(setup_sd_board_host(),
        (uint32_t)setup_sd_request.poll_limit, delay, 0, &card, &stage, &ocr_trace);
    *card_stage = stage;
    if (result) {
        if (setup_sd_request.diagnostic_stop >= 4)
            setup_sd_progress.stage = 0x100 + stage;
        return -400 + result;
    }
    return 0;
}

/* Without variants, run the stock root setup once. With variants, run the
 * host prelude once, then each root setup and card setup in order until a
 * card setup succeeds; green blinks then report its 1-based index. */
static int initialize_host_and_card(void)
{
    uint32_t count = setup_sd_host_variants.count;
    if (count == 0) {
        int result = setup_sd_board_host_initialize(delay, 0);
        if (result) return -300 + result;
        if (setup_sd_request.diagnostic_stop >= 4)
            xp5_setup_lamp(1, 0);
        uint32_t stage;
        return initialize_card_commands(&stage);
    }
    if (count > 8) return -300 + SD_HOST_INVALID_ARGUMENT;
    int result = setup_sd_board_host_prelude(delay, 0);
    if (result) return -300 + result;
    if (setup_sd_request.diagnostic_stop >= 4)
        xp5_setup_lamp(1, 0);
    int last = 0;
    for (uint32_t n = 0; n < count; ++n) {
        ocr_trace = (struct sd_card_ocr_trace){0};
        result = setup_sd_board_root_initialize(&setup_sd_host_variants.variants[n],
                                                delay, 0);
        if (result) {
            setup_sd_host_variant_results[n] = 0xf0u | ((uint32_t)-result & 0xfu);
            last = -300 + result;
            continue;
        }
        uint32_t stage = 0;
        result = initialize_card_commands(&stage);
        if (result == 0) {
            setup_sd_host_variant_results[n] = card.ocr & 0xffffff00u;
            if (setup_sd_request.diagnostic_stop >= 4) {
                blink_green(n + 1);
                delay(0, 1500);
            }
            return 0;
        }
        setup_sd_host_variant_results[n] = (ocr_trace.last_ocr & 0xffffff00u) |
            (stage & 0xffu);
        last = result;
    }
    return last;
}

static int initialize_card(void)
{
    /* Diagnostic stop 4 probes the final RMW; stop 5 keeps error packets
     * active while the full image read continues to its CRC stop. */
    if (setup_sd_request.diagnostic_stop >= 4)
        xp5_setup_lamp(0, 1);
    int probe = setup_sd_request.diagnostic_stop == 4
        && xp5_setup_diagnostic_enabled();
    int result = setup_sd_board_initialize(delay, 0,
        (uint32_t)setup_sd_request.startup_ms,
        probe ? mark_final_rmw_before_read : 0,
        probe ? mark_final_rmw_after_read : 0);
    if (result) return -200 + result;
    if (setup_sd_request.diagnostic_stop >= 4)
        xp5_setup_lamp(0, 0);
    result = initialize_host_and_card();
    if (result) return result;
    if (card.sector_count > UINT32_MAX) return -500;
#ifdef XP5_SPEED
    if (setup_sd_speed.flags & SPEED_HS) speed_high_speed();
#endif
    device.sector_count = (uint32_t)card.sector_count;
    device.read = read_blocks;
    result = x70_fatfs_mount(&volume, &device);
    return result ? -500 + result : 0;
}
#else
static int initialize_card(void)
{
    int result = setup_sd_board_initialize(delay, 0,
        (uint32_t)setup_sd_request.startup_ms, 0, 0);
    if (result) return -200 + result;
    result = setup_sd_board_host_initialize(delay, 0);
    if (result) return -300 + result;
    result = sd_card_initialize(setup_sd_board_host(),
        (uint32_t)setup_sd_request.poll_limit, delay, 0, &card, 0, 0);
    if (result) return -400 + result;
    if (card.sector_count > UINT32_MAX) return -500;
    device.sector_count = (uint32_t)card.sector_count;
    device.read = read_blocks;
    result = x70_fatfs_mount(&volume, &device);
    return result ? -500 + result : 0;
}
#endif
#endif

static int open_boot(FIL *opened)
{
    int result = f_open(opened, "FFBOOT.BIN", FA_READ);
    if (result) return result;
#if XP5_CARD_BOOT
    uint64_t expected = setup_sd_card_boot.enabled ? setup_sd_card_boot.file_size
                                                  : setup_sd_request.bytes;
#else
    uint64_t expected = setup_sd_request.bytes;
#endif
#ifdef XP5_SPEED
    if (setup_sd_speed.flags & SPEED_LZ4) expected = setup_sd_speed.packed_bytes;
#endif
    return f_size(opened) == expected ? 0 : -10;
}

#if XP5_CARD_BOOT
static int seek_file(FIL *input, uint64_t position)
{
    if (position > f_size(input) || position & 511) return -30;
    return (int)f_lseek(input, (FSIZE_t)position);
}

uint32_t setup_sd_layout_marker(uintptr_t ignored)
{
    (void)ignored;
    return (uint32_t)setup_sd_card_boot.layout_marker;
}

void setup_sd_flash_info(const uint32_t *ignored, uint32_t *output)
{
    (void)ignored;
    /* Supply the stock untrained timing representation without touching NOR. */
    output[0] = 0;
    output[1] = 0;
    output[2] = 0;
    output[3] = 0x10b;
    output[4] = (uint32_t)setup_sd_card_boot.jedec_id;
}

static int phy_payload(uint32_t phy, unsigned kind)
{
    if (phy >= 2 || !setup_sd_card_boot.enabled) return -900;
    unsigned layout = setup_sd_card_boot.layout_marker == 0x5555aaac ? 2 : 0;
    const volatile struct setup_sd_phy_payload *p = &setup_sd_card_boot.phy[layout+kind];
    if (!p->bytes || p->bytes > 0x10000 || (p->bytes & 1)
            || p->offset > setup_sd_request.bytes
            || p->bytes > setup_sd_request.bytes-p->offset) return -901;
    FIL input;
    int result = open_boot(&input);
    if (result) return result;
    uint64_t aligned_offset = p->offset & ~UINT64_C(511);
    result = seek_file(&input,aligned_offset);
    if (result) return result;
    uint64_t done = 0;
    while (done < p->bytes) {
        UINT n = 0;
        result = f_read(&input, bounce, sizeof(bounce), &n);
        size_t leading = done ? 0 : p->offset-aligned_offset;
        if (result || n <= leading) return result ? result : -903;
        n -= leading;
        if (n > p->bytes-done) n = p->bytes-done;
        if (n & 1) return -903;
        __asm__ volatile("dsb sy" : : : "memory");
        int (*copy)(uint64_t, uint64_t, uint32_t) =
            (int (*)(uint64_t, uint64_t, uint32_t))(uintptr_t)setup_sd_card_boot.dma_copy;
        result = copy(p->destination[phy]+done, (uintptr_t)bounce+leading, (uint32_t)n);
        if (result) return result;
        done += n;
    }
    return 0;
}

int setup_sd_phy_imem(uint32_t phy) { return phy_payload(phy, 0); }
int setup_sd_phy_dmem(uint32_t phy) { return phy_payload(phy, 1); }

int setup_sd_training_backup(void)
{
    /* This card already carries the retained training selected during setup.
     * Refuse a layout that would require a new persistent training record. */
    return setup_sd_card_boot.enabled && setup_sd_card_boot.layout_marker == 0x5555aaac
        ? 0 : -30;
}

static void clean_output(uintptr_t address, uint32_t bytes)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uintptr_t line = (uintptr_t)4 << ((ctr >> 16) & 15);
    uintptr_t end = address+bytes;
    for (uintptr_t at = address & ~(line-1); at < end; at += line)
        __asm__ volatile("dc cvac, %0" : : "r"(at) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}

int setup_sd_firmware_initialize(void)
{
    if (!setup_sd_card_boot.enabled || setup_sd_runtime.abi != 1
            || !setup_sd_runtime.state) return -30;
    uint64_t saved;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(saved) : : "memory");
    uintptr_t host = setup_sd_board_host();
    uint32_t signals = *(volatile uint32_t *)(host+0x38);
    int result = initialize_card();
    FIL input;
    if (!result) result = open_boot(&input);
    if (!result) {
        uint32_t *state = (uint32_t *)(uintptr_t)setup_sd_runtime.state;
        setup_sd_flash_info(0,state);
        state[5] = 0;
        state[6] = (uint32_t)setup_sd_card_boot.jedec_id;
    }
    *(volatile uint32_t *)(host+0x38) = 0;
    *(volatile uint32_t *)(host+0x30) = UINT32_MAX;
    *(volatile uint32_t *)(host+0x38) = signals;
    __asm__ volatile("msr daif, %0" : : "r"(saved) : "memory");
    return result;
}

int setup_sd_firmware_read(const struct setup_sd_read_request *request)
{
    if (!request) return -30;
    const struct setup_sd_read_request copy = *request;
    request = &copy;
    if (!setup_sd_card_boot.enabled || setup_sd_runtime.abi != 1
            || !setup_sd_runtime.lock || !setup_sd_runtime.unlock
            || !request->destination || request->destination >= 0x80000000
            || !request->bytes || request->bytes > 0x80000000-request->destination
            || request->mode > 1 || request->coherent > 1
            || request->source < 0xf0000000 || request->source >= 0xf8000000)
        return -30;
    uint64_t offset = request->source-0xf0000000;
    if (offset > setup_sd_card_boot.namespace_bytes
            || request->bytes > setup_sd_card_boot.namespace_bytes-offset
            || setup_sd_card_boot.namespace_offset > setup_sd_card_boot.file_size
            || setup_sd_card_boot.namespace_bytes > setup_sd_card_boot.file_size
                -setup_sd_card_boot.namespace_offset) return -30;
    int (*lock)(uint32_t,uint32_t) =
        (int (*)(uint32_t,uint32_t))(uintptr_t)setup_sd_runtime.lock;
    int (*unlock)(uint32_t) = (int (*)(uint32_t))(uintptr_t)setup_sd_runtime.unlock;
    int result = lock((uint32_t)setup_sd_runtime.lock_id,UINT32_MAX);
    if (result) return result;
    uint64_t saved;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(saved) : : "memory");
    uintptr_t host = setup_sd_board_host();
    uint32_t signals = *(volatile uint32_t *)(host+0x38);
    result = initialize_card();
    FIL input;
    if (!result) result = open_boot(&input);
    uint64_t position = setup_sd_card_boot.namespace_offset+offset;
    uint64_t aligned = position & ~UINT64_C(511);
    if (!result) result = seek_file(&input,aligned);
    uint32_t done = 0;
    while (!result && done < request->bytes) {
        UINT n;
        result = f_read(&input, bounce, sizeof(bounce), &n);
        size_t leading = done ? 0 : position-aligned;
        if (result) break;
        if (n <= leading) { result = -255; break; }
        n -= leading;
        if (n > request->bytes-done) n = request->bytes-done;
        uint8_t *output = (uint8_t *)(uintptr_t)(request->destination+done);
        for (size_t at = 0; at < n; ++at) output[at] = bounce[leading+at];
        done += n;
    }
    if (done && request->coherent) clean_output(request->destination,done);
    *(volatile uint32_t *)(host+0x38) = 0;
    *(volatile uint32_t *)(host+0x30) = UINT32_MAX;
    *(volatile uint32_t *)(host+0x38) = signals;
    __asm__ volatile("msr daif, %0" : : "r"(saved) : "memory");
    int released = unlock((uint32_t)setup_sd_runtime.lock_id);
    return result ? result : released;
}
#endif

#if defined(XP5_INTERNAL_FLASH) || XP5_CARD_BOOT
static void hold_secondaries(void)
{
    for (unsigned core = 0; core < 3; ++core) {
        uintptr_t base = (uintptr_t)SECONDARY_SGI(core);
        if (!base) continue;
        secondary_enabled[core] = *(volatile uint32_t *)(base+0x100);
        *(volatile uint32_t *)(base+0x180) = 0xffff;
    }
    __asm__ volatile("dsb sy" : : : "memory");
}
#endif

/* Group 0 SGI 0 to the held cores of a gated load and to the cores listed in
 * setup_sd_secondary_release, which wakes cores parked in the boot ROM. */
static void release_secondaries(void)
{
    uint64_t targets = setup_sd_secondary_release.targets;
#if defined(XP5_INTERNAL_FLASH) || XP5_CARD_BOOT
    for (unsigned core = 0; core < 3 && LOAD_GATED; ++core) {
        uintptr_t base = (uintptr_t)SECONDARY_SGI(core);
        if (!base) continue;
        *(volatile uint32_t *)(base+0x100) = secondary_enabled[core];
        targets |= 1u << (core+1);
    }
#endif
    __asm__ volatile("dsb sy" : : : "memory");
    if (targets) __asm__ volatile("msr S3_0_C12_C11_7, %0\n\tisb" : : "r"(targets) : "memory");
}

#ifdef XP5_INTERNAL_FLASH
_Static_assert(sizeof(struct setup_sd_internal_flash) == 96, "internal-flash ABI");
volatile struct setup_sd_internal_flash setup_sd_internal_flash = { .abi = 1 };
/* Set once RAM 0 holds the gate stub; from then on RAM 0 is not the stock reset image. */
static uint32_t gate_written;
/* Set when the aperture held the stock reset image before the gate was written. */
static uint32_t fallback_armed;
/* RAM 0's first 16 bytes before the gate stub replaced them. */
static uint32_t stock_entry[4];

/* RAM 0 is physical address zero: C may not dereference it, so every access is an explicit
 * 32-bit load or store. */
static inline uint32_t ram0_load32(uintptr_t at)
{
    uint32_t value;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(value) : "r"(at) : "memory");
    return value;
}

static inline void ram0_store32(uintptr_t at, uint32_t value)
{
    __asm__ volatile("str %w0, [%1]" : : "r"(value), "r"(at) : "memory");
}

/* Replace RAM 0's first 16 bytes so that a core fetching there sees the old word 0, a branch
 * to itself or the new word 0 with the other three words already in place: word 0 becomes
 * `b .` in one 32-bit store (single-copy atomic), the other three words follow, and the final
 * word 0 goes in last. This relies on the other cores being held and on their instruction
 * fetch seeing a 32-bit store whole; it is not a guard against anything else running there. */
static void ram0_entry(const uint32_t word[4])
{
    ram0_store32(0, 0x14000000);
    __asm__ volatile("dsb sy" : : : "memory");
    ram0_store32(4, word[1]);
    ram0_store32(8, word[2]);
    ram0_store32(12, word[3]);
    __asm__ volatile("dsb sy" : : : "memory");
    ram0_store32(0, word[0]);
    __asm__ volatile("dsb sy\n\tic ialluis\n\tdsb sy\n\tisb" : : : "memory");
}

static uint32_t le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16
        | (uint32_t)bytes[3] << 24;
}

static int internal_flash_valid(void)
{
    const volatile struct setup_sd_internal_flash *binding = &setup_sd_internal_flash;
    /* Without the card-resident setup tables, and with the interrupt frames to hold. */
    if (binding->abi != 1 || setup_sd_card_boot.enabled || setup_sd_request.bytes < 16)
        return 0;
    /* The frames are the second page of the first three redistributors after core 0's, as the
     * packager checks them: inside the redistributor window (which excludes the flash aperture,
     * where a write is a flash command), on the second page of a 0x20000-aligned redistributor,
     * and one stride apart. This is checked before any frame is read or written. */
    for (unsigned core = 0; core < 3; ++core) {
        uint64_t frame = binding->secondary_sgi[core];
        if (frame < 0xfa000000 || frame >= 0xfb000000 || frame % 0x20000 != 0x10000
                || frame != binding->secondary_sgi[0] + 0x20000 * core) return 0;
    }
    if (!binding->fallback) return 1;
    return binding->fallback == 1 && binding->wait_seconds <= 86400
        && binding->restore_source && !(binding->restore_source & 7)
        && binding->restore_bytes && !(binding->restore_bytes & 7)
        && binding->restore_bytes <= setup_sd_request.bytes
        && binding->restore_crc32 <= UINT32_MAX;
}

/* Before any frame is written, one byte of each redistributor's GICR_TYPER must match its
 * core: Aff0 of the affinity (upper word, at RD base + 0xc; the SGI frame sits 0x10000 above its
 * RD base) is core + 1. That is a check of one byte, on top of the window and stride check. */
static int internal_flash_frames_are_redistributors(void)
{
    for (unsigned core = 0; core < 3; ++core) {
        uintptr_t base = (uintptr_t)setup_sd_internal_flash.secondary_sgi[core];
        uint32_t affinity = *(volatile uint32_t *)(base-0x10000+0xc);
        if ((affinity & 0xff) != core+1) return 0;
    }
    return 1;
}

/* Give the parked cores their interrupt enables back without waking them. */
static void unhold_secondaries(void)
{
    for (unsigned core = 0; core < 3; ++core) {
        uintptr_t base = (uintptr_t)SECONDARY_SGI(core);
        if (!base) continue;
        *(volatile uint32_t *)(base+0x100) = secondary_enabled[core];
    }
    __asm__ volatile("dsb sy" : : : "memory");
}

/* CRC-32 of `bytes` of the flash aperture, read with 32-bit loads as the prelude's flash scan
 * does (read32). */
static uint32_t aperture_crc32(uintptr_t source, uint64_t bytes)
{
    const volatile uint32_t *words = (const volatile uint32_t *)source;
    uint32_t crc = 0;
    for (uint64_t done = 0; done < bytes;) {
        uint64_t n = bytes-done;
        if (n > sizeof(bounce)) n = sizeof(bounce);
        uint32_t *chunk = (uint32_t *)bounce;
        for (uint64_t at = 0; at < n/4; ++at) chunk[at] = words[done/4+at];
        crc = x70_crc32_update(crc, bounce, (size_t)n);
        done += n;
    }
    return crc;
}

/* Continue `crc` over RAM [from, to), both multiples of 4. */
static uint32_t ram0_crc32(uint32_t crc, uint64_t from, uint64_t to)
{
    for (uint64_t done = from; done < to;) {
        uint64_t n = to-done;
        if (n > sizeof(bounce)) n = sizeof(bounce);
        uint32_t *chunk = (uint32_t *)bounce;
        for (uint64_t at = 0; at < n/4; ++at) chunk[at] = ram0_load32((uintptr_t)(done+4*at));
        crc = x70_crc32_update(crc, bounce, (size_t)n);
        done += n;
    }
    return crc;
}

/* Called after the stock initializer, before the gate is written. With a fallback requested,
 * the aperture must hold the stock reset image the packager measured; RAM 0 and its entry are
 * recorded as they are. If the aperture differs (another firmware, an unreadable aperture)
 * the fallback is off for this boot and a failed load halts instead of restoring. */
static void internal_flash_arm(void)
{
    volatile struct setup_sd_internal_flash *binding = &setup_sd_internal_flash;
    if (!binding->fallback) return;
    uint32_t crc = aperture_crc32((uintptr_t)binding->restore_source, binding->restore_bytes);
    binding->aperture_crc32 = crc;
    for (unsigned n = 0; n < 4; ++n) stock_entry[n] = ram0_load32(4*n);
    if (crc != (uint32_t)binding->restore_crc32) {
        binding->status = FLASH_FALLBACK_OFF;
        return;
    }
    binding->status = FLASH_FALLBACK_ARMED;
    fallback_armed = 1;
}

/* A failed load after RAM 0 was gated: wait, put the stock reset image back, check it, give
 * the parked cores their enables back without waking them (the stock reset stage wakes them
 * itself) and publish ready = 2, which releases the bootstrap's gate to RAM 0 like a loaded
 * image does. When nothing past the held entry was written, only the 16 bytes saved before the
 * gate go back; otherwise the image from offset 16 on is copied from the flash aperture. The
 * gate stays in RAM 0 while the result is verified: the CRC of the entry about to be written and
 * RAM [16, restore_bytes) must equal the packager's. Only then is the entry written (atomically)
 * and read back. Any mismatch halts with -106; before the entry is written the gate is still in
 * RAM 0. After an aperture-path restore, whatever FFBOOT put above restore_bytes stays in DDR
 * unverified (the stock reset stage reloads it). Returns 0 when the failure is not one this can
 * continue from. */
static int internal_flash_fallback(int error)
{
    volatile struct setup_sd_internal_flash *binding = &setup_sd_internal_flash;
    if (!fallback_armed || !gate_written) return 0;
    setup_sd_progress.error = (uint64_t)(int64_t)error;
    for (uint64_t second = 0; second < binding->wait_seconds; ++second) delay(0, 1000);
    uint32_t entry[4] = { stock_entry[0], stock_entry[1], stock_entry[2], stock_entry[3] };
    if (setup_sd_progress.loaded > sizeof(reset_entry)) {
        const volatile uint32_t *source = (const volatile uint32_t *)(uintptr_t)binding->restore_source;
        uint32_t *words = (uint32_t *)bounce;
        for (uint64_t done = sizeof(reset_entry); done < binding->restore_bytes;) {
            uint64_t n = binding->restore_bytes-done;
            if (n > sizeof(bounce)) n = sizeof(bounce);
            for (uint64_t at = 0; at < n/4; ++at) words[at] = source[done/4+at];
            a64_copy_to_physical((uintptr_t)done, bounce, (size_t)n);
            done += n;
        }
        for (unsigned n = 0; n < 4; ++n) entry[n] = source[n];
        __asm__ volatile("dsb sy" : : : "memory");
    }
    uint8_t entry_bytes[16];
    for (unsigned n = 0; n < 16; ++n) entry_bytes[n] = (uint8_t)(entry[n/4] >> (8*(n%4)));
    uint32_t crc = x70_crc32_update(0, entry_bytes, sizeof(entry_bytes));
    crc = ram0_crc32(crc, sizeof(entry_bytes), binding->restore_bytes);
    binding->ram_crc32 = crc;
    if (crc != (uint32_t)binding->restore_crc32) {
        binding->status = FLASH_RESTORE_MISMATCH;
        fail(-106);
    }
    ram0_entry(entry);
    for (unsigned n = 0; n < 4; ++n)
        if (ram0_load32(4*n) != entry[n]) {
            binding->status = FLASH_RESTORE_MISMATCH;
            fail(-106);
        }
    binding->status = FLASH_RESTORED;
    unhold_secondaries();
    __atomic_store_n(&a64_boot_ready, 2, __ATOMIC_RELEASE);
    __asm__ volatile("dsb sy\n\tsev" : : : "memory");
    return 1;
}
#endif

#ifdef XP5_READ_ONLY_STARTUP
_Static_assert(sizeof(struct setup_sd_read_only) == 72, "read-only startup ABI");
volatile struct setup_sd_read_only setup_sd_read_only = { .abi = 1 };
/* Which step failed, as red blinks: 1 card initialization, 2 file open or length, 3 read,
 * 4 CRC-32, 5 anything else (request, binding, exception level, MMU), 6 the DRAM read back
 * differs from the file. */
static unsigned failure_blinks = 5;
/* Set once the SD host is touched, so that the host is quiesced before the hand-off. */
static uint32_t sd_touched;

static int read_only_valid(void)
{
    const volatile struct setup_sd_read_only *binding = &setup_sd_read_only;
    uint64_t destination = binding->destination;
    uint64_t bytes = setup_sd_request.bytes;
    /* The same request checks as the other builds, with no diagnostic stop, core release or
     * result file (this build has none; it reads every byte, so zero runs are not used), then a
     * destination that is aligned and leaves the whole file inside the DRAM this build may fill,
     * and a guard that covers a word-aligned prefix of RAM with the selector word inside it. */
    return setup_sd_request.abi == 3 && bytes && bytes < (1ull << 30)
        && setup_sd_request.crc32 <= UINT32_MAX
        && setup_sd_request.startup_ms && setup_sd_request.startup_ms <= 1000
        && setup_sd_request.poll_limit && setup_sd_request.poll_limit <= UINT32_MAX
        && !setup_sd_request.diagnostic_stop && !setup_sd_secondary_release.targets
        && !setup_sd_handoff_ranges.count
        && binding->abi == 1 && !(destination & 0xfff)
        && destination >= READ_ONLY_FLOOR && destination < READ_ONLY_CEILING
        && bytes <= READ_ONLY_CEILING - destination
        && binding->guard_bytes && binding->guard_bytes <= 0x100000 && !(binding->guard_bytes & 3)
        && binding->guard_bytes >= 8
        && !(binding->selector_offset & 3) && binding->selector_offset <= binding->guard_bytes - 8;
}

/* Physical memory is read with explicit loads: RAM 0 is address zero, which C may not
 * dereference. */
static inline uint32_t load32(uintptr_t at)
{
    uint32_t value;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(value) : "r"(at) : "memory");
    return value;
}

/* CRC-32 of `bytes` of physical memory at `from`, through the bounce buffer. */
static uint32_t physical_crc32(uintptr_t from, uint64_t bytes)
{
    uint32_t crc = 0;
    for (uint64_t done = 0; done < bytes;) {
        uint64_t n = bytes-done;
        if (n > sizeof(bounce)) n = sizeof(bounce);
        uint32_t *chunk = (uint32_t *)bounce;
        uint64_t words = n/4;
        for (uint64_t at = 0; at < words; ++at) chunk[at] = load32(from+done+4*at);
        for (uint64_t at = 4*words; at < n; ++at) {
            uint32_t byte;
            __asm__ volatile("ldrb %w0, [%1]" : "=r"(byte) : "r"(from+done+at) : "memory");
            bounce[at] = (uint8_t)byte;
        }
        crc = x70_crc32_update(crc, bounce, (size_t)n);
        done += n;
    }
    return crc;
}

static uint64_t selector_word(void)
{
    uintptr_t at = (uintptr_t)setup_sd_read_only.selector_offset;
    return (uint64_t)load32(at) | (uint64_t)load32(at+4) << 32;
}

/* The loader writes no RAM 0. This is the check that nothing else did either while it ran (a
 * DRAM address that aliased low memory, a stray store): the stock reset image the initializer
 * put in RAM 0, and its selector word, must be as they were. */
static void guard_arm(void)
{
    volatile struct setup_sd_read_only *binding = &setup_sd_read_only;
    binding->ram0_crc32_before = physical_crc32(0, binding->guard_bytes);
    binding->selector_before = selector_word();
}

static int guard_intact(void)
{
    volatile struct setup_sd_read_only *binding = &setup_sd_read_only;
    binding->ram0_crc32_after = physical_crc32(0, binding->guard_bytes);
    binding->selector_after = selector_word();
    return binding->ram0_crc32_after == binding->ram0_crc32_before
        && binding->selector_after == binding->selector_before;
}

/* RAM 0 changed under the loader: never hand over. Interrupts masked, the cores as they are, the
 * lamp alternating red and green for ever (no other path shows green after the read began). */
static void guard_halt(void) __attribute__((noreturn));
static void guard_halt(void)
{
    __asm__ volatile("msr daifset, #0xf" : : : "memory");
    setup_sd_progress.error = (uint64_t)(int64_t)-900;
    __asm__ volatile("dsb sy" : : : "memory");
    for (;;) {
        xp5_setup_lamp(1, 0);
        delay(0, 400);
        xp5_setup_lamp(0, 1);
        delay(0, 400);
    }
}

/* Leave the host with no interrupt source armed and no stale status: signal enables (0x38 and
 * 0x3a, one 32-bit write) off, status (0x30 and 0x32) cleared, as the default build's runtime
 * hooks do before they hand the host back. The card is not deselected: the stock SD driver starts
 * with CMD0. */
static void sd_host_quiesce(void)
{
    uintptr_t host = setup_sd_board_host();
    *(volatile uint32_t *)(host+0x38) = 0;
    *(volatile uint32_t *)(host+0x30) = UINT32_MAX;
    __asm__ volatile("dsb sy" : : : "memory");
}

/* Streams FFBOOT.BIN into DRAM at the bound destination and reads it back. This is the only write
 * outside SRAM, the SD host and the lamp: RAM 0 and everything the stock initializer put in DRAM
 * stay as they are. Returns 0 when the file's length and CRC-32 match the request and the DRAM
 * holds the same bytes, else an error (and `failure_blinks` names the step). */
static int read_only_load(void)
{
    uint64_t el, sctlr;
    failure_blinks = 5;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    setup_sd_progress.current_el = el;
    if (el == 12) __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
    else if (el == 8) __asm__ volatile("mrs %0, sctlr_el2" : "=r"(sctlr));
    else if (el == 4) __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    else return -101;
    setup_sd_progress.sctlr = sctlr;
    /* Physical addresses with MMU and caches off, as in the other builds. */
    if (sctlr & ((1u << 12) | (1u << 2) | 1u)) return -102;
    setup_sd_progress.stock_delay_scale = 1000;
    failure_blinks = 1;
    sd_touched = 1;
    int result = initialize_card();
    if (result) return result;
    setup_sd_progress.stage = 3;
    setup_sd_progress.stage = 4;
    setup_sd_progress.stage = 5;
    failure_blinks = 2;
    result = open_boot(&file);
    if (result) return -600 + result;
    setup_sd_progress.stage = 6;
    failure_blinks = 3;
    uintptr_t destination = (uintptr_t)setup_sd_read_only.destination;
    while (setup_sd_progress.loaded < setup_sd_request.bytes) {
        UINT received = 0;
        result = f_read(&file, bounce, sizeof(bounce), &received);
        if (result) return -700 + result;
        if (!received) return -710;
        if (received > setup_sd_request.bytes-setup_sd_progress.loaded)
            received = setup_sd_request.bytes-setup_sd_progress.loaded;
        setup_sd_progress.crc32 = x70_crc32_update((uint32_t)setup_sd_progress.crc32, bounce, received);
        a64_copy_to_physical(destination+(uintptr_t)setup_sd_progress.loaded, bounce, received);
        setup_sd_progress.loaded += received;
    }
    setup_sd_progress.stage = 7;
    failure_blinks = 4;
    if (setup_sd_progress.crc32 != setup_sd_request.crc32) return -800;
    /* The CRC above is of the bounce buffer. Read the DRAM back and check that too. */
    failure_blinks = 6;
    setup_sd_read_only.readback_crc32 = physical_crc32(destination, setup_sd_request.bytes);
    if (setup_sd_read_only.readback_crc32 != setup_sd_request.crc32) return -810;
    return 0;
}

/* Red blinks, `failure_blinks` of them, three times, so a failed read is told from a good one
 * (the lamp goes straight out). The loader then continues like a good one. */
static void read_only_signal_failure(void)
{
    for (unsigned repeat = 0; repeat < 3; ++repeat) {
        for (unsigned n = 0; n < failure_blinks; ++n) {
            xp5_setup_lamp(0, 1);
            delay(0, 400);
            xp5_setup_lamp(0, 0);
            delay(0, 400);
        }
        delay(0, 1000);
    }
}

#ifdef XP5_CHECKED_REDIRECT
_Static_assert(sizeof(struct setup_sd_redirect) == 160, "checked-redirect ABI");
volatile struct setup_sd_redirect setup_sd_redirect = { .abi = 1 };
/* The flash aperture the loader may read (a serial-flash window below the SoC registers). */
#define REDIRECT_APERTURE_LOW UINT64_C(0xf0000000)
#define REDIRECT_APERTURE_HIGH UINT64_C(0xf8000000)

static int redirect_aperture(uint64_t address, uint64_t bytes)
{
    return !(address & 3) && address >= REDIRECT_APERTURE_LOW && address < REDIRECT_APERTURE_HIGH
        && bytes <= REDIRECT_APERTURE_HIGH - address;
}

#ifdef XP5_MARKER
/* The marker build changes the DRAM copy, so what the copy stub and the hand-off recheck compare it with
 * is the CRC-32 of the changed section; the flash's CRC-32 (r->copy_crc32) stays the flash range's. */
#define COPY_CRC_EXPECTED (setup_sd_marker.modified_crc32)
#else
#define COPY_CRC_EXPECTED (r->copy_crc32)
#endif
#ifdef XP5_COPY_STUB
_Static_assert(sizeof(struct setup_sd_copy_stub) == 48 + COPY_STUB_MAX + 32, "copy-stub ABI");
extern void xp5_setup_lamp_config(uint64_t *pio, uint32_t *green, uint32_t *red, uint32_t *pin);
volatile struct setup_sd_copy_stub setup_sd_copy_stub = { .abi = 1 };

/* The stub's shape: inside the RAM-0 guard, word aligned, away from the selector word and from the
 * word of the copy call, and no longer than the binding's array. */
static int copy_stub_valid(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    return s->abi == 1 && s->stub_bytes >= 16 && s->stub_bytes <= COPY_STUB_MAX
        && !(s->stub_bytes & 3) && !(s->stub_offset & 3)
        && s->stub_offset <= guard->guard_bytes && s->stub_bytes <= guard->guard_bytes - s->stub_offset
        && (s->stub_offset + s->stub_bytes <= guard->selector_offset
            || s->stub_offset >= guard->selector_offset + 8)
        && (s->stub_offset + s->stub_bytes <= r->patch_offset || s->stub_offset >= r->patch_offset + 4)
        && s->stock_word <= UINT32_MAX && s->stub_crc32 <= UINT32_MAX;
}

static uint32_t copy_stub_word(unsigned index)
{
    const volatile uint8_t *bytes = setup_sd_copy_stub.image + 4 * index;
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16
        | (uint32_t)bytes[3] << 24;
}

static uint64_t copy_stub_param(uint64_t offset)
{
    const volatile uint8_t *bytes = setup_sd_copy_stub.image + setup_sd_copy_stub.params_offset + offset;
    uint64_t value = 0;
    for (unsigned n = 0; n < 8; ++n) value |= (uint64_t)bytes[n] << (8 * n);
    return value;
}

/* Every word of the stub's parameter block is what the rest of the binding and the loader's own lamp
 * configuration say it has to be: the stub's own address, the stage's copy function (the target of the
 * stock call word), the call's arguments (destination, flash source, length), the DRAM copy and the CRC-32
 * the checks compare with, the return address of the call, and the lamp as the prelude drives it (the two
 * port registers, the pin, the port-enable register and its two values, the function-select word and the
 * value that puts the bit at +8 back). The pulse lengths are only bounded; the outputs have to be zero.
 * A block that differs would make the stub check, copy or signal something else than the proof covers. */
static int copy_stub_params_ok(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    if (s->params_offset & 7 || s->params_offset > s->stub_bytes
            || s->stub_bytes - s->params_offset != COPY_STUB_PARAMS) return 0;
    uint64_t pio = 0;
    uint32_t green = 0, red = 0, pin = 0;
    xp5_setup_lamp_config(&pio, &green, &red, &pin);
    uint64_t bit = (uint64_t)1 << pin;
    if (((uint32_t)r->patch_old & 0xfc000000u) != 0x94000000u || green >= 16 || red >= 16 || pin >= 8) return 0;
    uint64_t copy = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    return copy_stub_param(STUB_P_SELF) == s->stub_offset
        && copy_stub_param(STUB_P_DST) == r->copy_file_offset
        && copy_stub_param(STUB_P_FLASH) == r->copy_nor
        && copy_stub_param(STUB_P_BYTES) == r->copy_bytes
        && copy_stub_param(STUB_P_DRAM) == guard->destination + r->copy_file_offset
        && copy_stub_param(STUB_P_CRC) == COPY_CRC_EXPECTED
        && copy_stub_param(STUB_P_COPY) == copy
        && copy_stub_param(STUB_P_GREEN) == pio + 64 * green
        && copy_stub_param(STUB_P_RED) == pio + 64 * red
        && copy_stub_param(STUB_P_PIN) == bit
        && copy_stub_param(STUB_P_ENABLE) == pio + 0x500
        && copy_stub_param(STUB_P_ENABLE_GREEN) == (((uint64_t)1 << (green + 16)) | ((uint64_t)1 << green))
        && copy_stub_param(STUB_P_ENABLE_RED) == (((uint64_t)1 << (red + 16)) | ((uint64_t)1 << red))
        && copy_stub_param(STUB_P_MUX) == ((uint64_t)3 << (2 * pin + 16))
        && copy_stub_param(STUB_P_RETURN) == r->patch_offset + 4
        && copy_stub_param(STUB_P_RESTORE) == ((bit << 16) | bit)
        && copy_stub_param(STUB_P_PULSE) >= 1 && copy_stub_param(STUB_P_PULSE) <= ((uint64_t)1 << 28)
        && copy_stub_param(STUB_P_GAP) >= 1 && copy_stub_param(STUB_P_GAP) <= ((uint64_t)1 << 28)
        && !copy_stub_param(STUB_OUT_STATUS) && !copy_stub_param(STUB_OUT_SRC_CRC)
        && !copy_stub_param(STUB_OUT_DST_CRC) && !copy_stub_param(STUB_OUT_RESULT);
}

/* CRC-32 of the stub bytes in the binding. */
static uint32_t copy_stub_image_crc32(void)
{
    uint32_t crc = 0;
    for (uint64_t done = 0; done < setup_sd_copy_stub.stub_bytes;) {
        uint64_t n = setup_sd_copy_stub.stub_bytes - done;
        if (n > sizeof(bounce)) n = sizeof(bounce);
        for (uint64_t at = 0; at < n; ++at) bounce[at] = setup_sd_copy_stub.image[done + at];
        crc = x70_crc32_update(crc, bounce, (size_t)n);
        done += n;
    }
    return crc;
}

/* 1 when every word of the stub's region in RAM 0 is the stock filler. */
static int copy_stub_region_is_stock(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    for (uint64_t at = 0; at < s->stub_bytes; at += 4)
        if (load32((uintptr_t)(s->stub_offset + at)) != (uint32_t)s->stock_word) return 0;
    return 1;
}

/* Write the region: `stock` the filler word, else the stub bytes. 32-bit stores, one barrier set at
 * the end. Nothing reaches this code yet (the call word is stored after it, and removed first on
 * a take-back), so a partial write is only ever dead padding. */
static void copy_stub_write(int stock)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    for (uint64_t at = 0; at < s->stub_bytes; at += 4) {
        uint32_t word = stock ? (uint32_t)s->stock_word : copy_stub_word((unsigned)(at / 4));
        __asm__ volatile("str %w1, [%0]" : : "r"((uintptr_t)(s->stub_offset + at)), "r"(word) : "memory");
    }
    __asm__ volatile("dsb sy\n\tic ialluis\n\tdsb sy\n\tisb" : : : "memory");
}
#endif

#ifdef XP5_OS
_Static_assert(sizeof(struct setup_sd_os) == 96, "OS ABI");
volatile struct setup_sd_os setup_sd_os = { .abi = 1 };

/* The OS binding is well formed: the compressed range lies in the aperture, the DRAM copy is the whole file (so
 * that the read-back CRC-32 the loader already takes is the copy's), and the stub's copy chunk is a sane
 * size. */
static int os_valid(void)
{
    const volatile struct setup_sd_os *o = &setup_sd_os;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    return o->abi == 1 && o->comp_bytes && !(o->comp_bytes & 3) && o->comp_crc32 <= UINT32_MAX
        && redirect_aperture(r->copy_nor, o->comp_bytes)
        && r->copy_file_offset == 0 && r->copy_bytes == setup_sd_request.bytes && !(r->copy_bytes & 15)
        && r->copy_crc32 == setup_sd_request.crc32
        && o->section_id < 0x100 && !(o->dst & 15) && o->dst
        && o->copy_fn && !(o->copy_fn & 3) && o->copy_fn + 4 <= guard->guard_bytes
        && o->chunk >= 0x1000 && o->chunk <= 0x20000 && !(o->chunk & 15);
}

/* Every word of the OS stub's parameter block is what the rest of the binding and the loader's own lamp
 * configuration say it has to be: its own address, the return address of the call (the instruction after
 * it), the stage's load function (the target of the stock call word), the section id and destination, the
 * bytes compared (the whole DRAM copy) and the DRAM copy itself, the stage's copy function and its chunk, and
 * the lamp as the prelude drives it. The pulse lengths are only bounded; the outputs have to be zero. */
static int os_stub_params_ok(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    const volatile struct setup_sd_os *o = &setup_sd_os;
    if (s->params_offset & 7 || s->params_offset > s->stub_bytes
            || s->stub_bytes - s->params_offset != OS_STUB_PARAMS) return 0;
    uint64_t pio = 0;
    uint32_t green = 0, red = 0, pin = 0;
    xp5_setup_lamp_config(&pio, &green, &red, &pin);
    uint64_t bit = (uint64_t)1 << pin;
    if (((uint32_t)r->patch_old & 0xfc000000u) != 0x94000000u || green >= 16 || red >= 16 || pin >= 8) return 0;
    uint64_t func = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    return copy_stub_param(OS_P_SELF) == s->stub_offset
        && copy_stub_param(OS_P_RETURN) == r->patch_offset + 4
        && copy_stub_param(OS_P_ID) == o->section_id
        && copy_stub_param(OS_P_FUNC) == func
        && copy_stub_param(OS_P_DST) == o->dst
        && copy_stub_param(OS_P_BYTES) == r->copy_bytes
        && copy_stub_param(OS_P_DRAM) == guard->destination + r->copy_file_offset
        && copy_stub_param(OS_P_COPY) == o->copy_fn
        && copy_stub_param(OS_P_CHUNK) == o->chunk
        && copy_stub_param(OS_P_GREEN) == pio + 64 * green
        && copy_stub_param(OS_P_RED) == pio + 64 * red
        && copy_stub_param(OS_P_PIN) == bit
        && copy_stub_param(OS_P_ENABLE) == pio + 0x500
        && copy_stub_param(OS_P_ENABLE_GREEN) == (((uint64_t)1 << (green + 16)) | ((uint64_t)1 << green))
        && copy_stub_param(OS_P_ENABLE_RED) == (((uint64_t)1 << (red + 16)) | ((uint64_t)1 << red))
        && copy_stub_param(OS_P_MUX) == ((uint64_t)3 << (2 * pin + 16))
        && copy_stub_param(OS_P_RESTORE) == ((bit << 16) | bit)
        && copy_stub_param(OS_P_PULSE) >= 1 && copy_stub_param(OS_P_PULSE) <= ((uint64_t)1 << 28)
        && copy_stub_param(OS_P_GAP) >= 1 && copy_stub_param(OS_P_GAP) <= ((uint64_t)1 << 28)
        && !copy_stub_param(OS_OUT_STATUS) && !copy_stub_param(OS_OUT_DIFF1)
        && !copy_stub_param(OS_OUT_DIFF2) && !copy_stub_param(OS_OUT_RESULT);
}
#define STUB_PARAMS_OK() os_stub_params_ok()
#elif defined(XP5_EXIF)
_Static_assert(sizeof(struct setup_sd_exif) == 296, "Exif ABI");
volatile struct setup_sd_exif setup_sd_exif = { .abi = 1 };

/* `mov w0, #id`, the instruction before the call that the stub replaces. */
#define EXIF_SET_ID(id) (0x52800000u | ((uint32_t)(id) << 5))

/* The Exif binding is well formed: the compressed range lies in the aperture, the file is the small file the
 * read-only startup streams (its CRC-32 is the request's), the section is described by sane numbers, and the
 * table of named words has at most EXIF_MAX_WORDS entries and a 16-byte window. */
static int exif_valid(void)
{
    const volatile struct setup_sd_exif *o = &setup_sd_exif;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    return o->abi == 1 && redirect_aperture(o->aperture, 0) && o->comp_bytes && !(o->comp_bytes & 3)
        && o->comp_crc32 <= UINT32_MAX && redirect_aperture(r->copy_nor, o->comp_bytes)
        && r->copy_file_offset == 0 && r->copy_bytes == setup_sd_request.bytes
        && r->copy_crc32 == setup_sd_request.crc32
        && o->section_id < 0x10000 && o->dst && !(o->dst & 15) && o->head_bytes && !(o->head_bytes & 15)
        /* the named words are DRAM words: the section ends below the flash aperture, which nothing here may reach */
        && o->head_bytes < (UINT64_C(1) << 31) && o->dst < REDIRECT_APERTURE_LOW
        && o->head_bytes <= REDIRECT_APERTURE_LOW - o->dst
        && o->table_ram && !(o->table_ram & 3) && r->table_bytes >= 0x80
        && o->count && o->count <= EXIF_MAX_WORDS
        && o->window_bytes == 16 && !(o->window_address & 3)
        && o->window_address >= o->dst && o->window_address + o->window_bytes <= o->dst + o->head_bytes
        && o->stock_crc32 <= UINT32_MAX && o->modified_crc32 <= UINT32_MAX
        && o->stock_crc32 != o->modified_crc32 && guard->guard_bytes >= 8;
}

/* 64-bit little-endian word of physical memory. */
static uint64_t load64(uintptr_t at) { return (uint64_t)load32(at) | (uint64_t)load32(at + 4) << 32; }

/* The stage's call and the section's row say what the binding says (-835). The call passes the bound id (the
 * `mov w0, #id` before it, in RAM 0, which is the stock image the CRC-32 has proven), the load function's first
 * word is a frame push (the function the stock call word targets), and the main section table in the flash (whose
 * CRC-32 has passed) has exactly one row for the id, with the bound destination, initialized size, bss that follows
 * it, flash offset and compressed length, and the compressed flag. The table's first word points at the rows. */
static int exif_stage_ok(void)
{
    const volatile struct setup_sd_exif *o = &setup_sd_exif;
    volatile struct setup_sd_exif *w = &setup_sd_exif;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    if (r->patch_offset < 4 || load32((uintptr_t)r->patch_offset - 4) != EXIF_SET_ID(o->section_id)) return 0;
    uint64_t func = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    if (func & 3 || func + 4 > setup_sd_read_only.guard_bytes || load32((uintptr_t)func) != 0xa9bc7bfdu) return 0;
    uintptr_t table = (uintptr_t)r->table_nor[0];
    uint64_t bytes = r->table_bytes;
    uint64_t rows = load64(table);
    if (rows < o->table_ram + 0x40 || rows >= o->table_ram + bytes) return 0;
    uint64_t found = 0, read = 0;
    for (uint64_t at = rows - o->table_ram; at + 0x40 <= bytes; at += 0x40) {
        uint32_t id = load32(table + at);
        if (id == UINT32_MAX) break;
        ++read;
        if (id == o->section_id) {
            if (found) return 0;            /* two rows for the section */
            found = at;
        }
    }
    w->rows_read = read;
    if (!found) return 0;
    uint64_t dst = load64(table + found + 8), declared = load64(table + found + 16), bss = load64(table + found + 24);
    uint64_t flash = load32(table + found + 40), size = load32(table + found + 48);
    return dst == o->dst && declared == o->head_bytes && bss == dst + declared
        && o->aperture + flash == r->copy_nor && size == o->comp_bytes && load32(table + found + 56) != 0;
}

/* The named-word table (-836): ascending, word aligned, every word inside the section's initialized bytes; a
 * word that changes lies inside the window, and the window's four words are all named (so that the bytes the
 * loader assembles from the table are the whole string); the string, before and after, is fifteen printable
 * characters and a NUL; and the CRC-32s of the window's bytes before and after the change are the bound ones. */
static int exif_words_ok(void)
{
    volatile struct setup_sd_exif *o = &setup_sd_exif;
    uint8_t before[16], after[16];
    unsigned seen = 0;
    for (uint64_t n = 0; n < o->count; ++n) {
        uint64_t address = o->words[n].address;
        uint32_t stock = o->words[n].stock, replacement = o->words[n].replacement;
        if ((address & 3) || address < o->dst || address + 4 > o->dst + o->head_bytes
                || (n && address <= o->words[n - 1].address))
            return 0;
        int inside = address >= o->window_address && address + 4 <= o->window_address + o->window_bytes;
        if (!inside && stock != replacement) return 0;
        if (inside) {
            unsigned at = (unsigned)(address - o->window_address);
            for (unsigned k = 0; k < 4; ++k) {
                before[at + k] = (uint8_t)(stock >> (8 * k));
                after[at + k] = (uint8_t)(replacement >> (8 * k));
            }
            seen |= 1u << (at / 4);
        }
    }
    if (seen != 0xf) return 0;
    for (unsigned k = 0; k < 15; ++k)
        if (before[k] < 0x20 || before[k] > 0x7e || after[k] < 0x20 || after[k] > 0x7e) return 0;
    if (before[15] || after[15]) return 0;
    o->window_crc32_measured[0] = x70_crc32_update(0, before, 16);
    o->window_crc32_measured[1] = x70_crc32_update(0, after, 16);
    return o->window_crc32_measured[0] == o->stock_crc32 && o->window_crc32_measured[1] == o->modified_crc32;
}

/* Every word of the stub's parameter block is what the rest of the binding and the loader's own lamp
 * configuration say it has to be: its own address, the return address of the call (the instruction after it), the
 * stage's load function (the target of the stock call word), the section id, destination and initialized bytes, the
 * named-word table (the binding's, and zero beyond the count), and the lamp as the prelude drives it. The pulse
 * lengths are only bounded; the outputs have to be zero. */
static int exif_stub_params_ok(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_exif *o = &setup_sd_exif;
    if (s->params_offset & 7 || s->params_offset > s->stub_bytes
            || s->stub_bytes - s->params_offset != EXIF_STUB_PARAMS) return 0;
    uint64_t pio = 0;
    uint32_t green = 0, red = 0, pin = 0;
    xp5_setup_lamp_config(&pio, &green, &red, &pin);
    uint64_t bit = (uint64_t)1 << pin;
    if (((uint32_t)r->patch_old & 0xfc000000u) != 0x94000000u || green >= 16 || red >= 16 || pin >= 8) return 0;
    uint64_t func = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    for (uint64_t n = 0; n < EXIF_MAX_WORDS; ++n) {
        uint64_t address = n < o->count ? o->words[n].address : 0;
        uint64_t words = n < o->count ? ((uint64_t)o->words[n].stock | (uint64_t)o->words[n].replacement << 32) : 0;
        if (copy_stub_param(EX_P_TABLE + 16 * n) != address || copy_stub_param(EX_P_TABLE + 16 * n + 8) != words)
            return 0;
    }
    return copy_stub_param(EX_P_SELF) == s->stub_offset
        && copy_stub_param(EX_P_RETURN) == r->patch_offset + 4
        && copy_stub_param(EX_P_ID) == o->section_id
        && copy_stub_param(EX_P_FUNC) == func
        && copy_stub_param(EX_P_DST) == o->dst
        && copy_stub_param(EX_P_BYTES) == o->head_bytes
        && copy_stub_param(EX_P_COUNT) == o->count
        && copy_stub_param(EX_P_GREEN) == pio + 64 * green
        && copy_stub_param(EX_P_RED) == pio + 64 * red
        && copy_stub_param(EX_P_PIN) == bit
        && copy_stub_param(EX_P_ENABLE) == pio + 0x500
        && copy_stub_param(EX_P_ENABLE_GREEN) == (((uint64_t)1 << (green + 16)) | ((uint64_t)1 << green))
        && copy_stub_param(EX_P_ENABLE_RED) == (((uint64_t)1 << (red + 16)) | ((uint64_t)1 << red))
        && copy_stub_param(EX_P_MUX) == ((uint64_t)3 << (2 * pin + 16))
        && copy_stub_param(EX_P_RESTORE) == ((bit << 16) | bit)
        && copy_stub_param(EX_P_PULSE) >= 1 && copy_stub_param(EX_P_PULSE) <= ((uint64_t)1 << 28)
        && copy_stub_param(EX_P_GAP) >= 1 && copy_stub_param(EX_P_GAP) <= ((uint64_t)1 << 28)
        && !copy_stub_param(EX_OUT_STATUS) && !copy_stub_param(EX_OUT_BAD)
        && !copy_stub_param(EX_OUT_RESULT) && !copy_stub_param(EX_OUT_WRITTEN);
}
#define STUB_PARAMS_OK() exif_stub_params_ok()
#elif defined(XP5_HOOK)
_Static_assert(sizeof(struct setup_sd_hook) == 424, "Hook ABI");
volatile struct setup_sd_hook setup_sd_hook = { .abi = 1 };

/* `mov w0, #id`, the instruction before the call that the stub replaces. */
#define HOOK_SET_ID(id) (0x52800000u | ((uint32_t)(id) << 5))

/* The hook binding is well formed: the compressed range lies in the aperture, the file is the small file the
 * read-only startup streams (its CRC-32 is the request's), the section is described by sane numbers, the hook word
 * and the twelve cave words lie inside the section's initialized bytes and apart from each other, and the table has
 * exactly the thirteen words of the program. */
static int hook_valid(void)
{
    const volatile struct setup_sd_hook *o = &setup_sd_hook;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    return o->abi == 1 && redirect_aperture(o->aperture, 0) && o->comp_bytes && !(o->comp_bytes & 3)
        && o->comp_crc32 <= UINT32_MAX && redirect_aperture(r->copy_nor, o->comp_bytes)
        && r->copy_file_offset == 0 && r->copy_bytes == setup_sd_request.bytes
        && r->copy_crc32 == setup_sd_request.crc32
        && o->section_id < 0x10000 && o->dst && !(o->dst & 15) && o->head_bytes && !(o->head_bytes & 15)
        /* the named words are DRAM words: the section ends below the flash aperture, which nothing here may reach */
        && o->head_bytes < (UINT64_C(1) << 31) && o->dst < REDIRECT_APERTURE_LOW
        && o->head_bytes <= REDIRECT_APERTURE_LOW - o->dst
        && o->table_ram && !(o->table_ram & 3) && r->table_bytes >= 0x80
        && o->count == HOOK_WORDS
        && !(o->hook_address & 3) && !(o->cave_address & 7)
        && o->hook_address >= o->dst && o->hook_address + 4 <= o->dst + o->head_bytes
        && o->cave_address >= o->dst && o->cave_address + 4 * HOOK_CAVE_WORDS <= o->dst + o->head_bytes
        && (o->hook_address + 4 <= o->cave_address || o->cave_address + 4 * HOOK_CAVE_WORDS <= o->hook_address)
        && o->stock_crc32 <= UINT32_MAX && o->modified_crc32 <= UINT32_MAX
        && o->stock_crc32 != o->modified_crc32 && guard->guard_bytes >= 8;
}

/* 64-bit little-endian word of physical memory. */
static uint64_t load64(uintptr_t at) { return (uint64_t)load32(at) | (uint64_t)load32(at + 4) << 32; }

/* The stage's call and the section's row say what the binding says (-835); as the Exif build's check of the
 * same facts: the call passes the bound id (the `mov w0, #id` before it, in RAM 0, which is the stock image the
 * CRC-32 has proven), the load function's first word is a frame push, and the main section table in the flash
 * (whose CRC-32 has passed) has exactly one row for the id, with the bound destination, initialized size, bss that
 * follows it, flash offset and compressed length, and the compressed flag. */
static int hook_stage_ok(void)
{
    const volatile struct setup_sd_hook *o = &setup_sd_hook;
    volatile struct setup_sd_hook *w = &setup_sd_hook;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    if (r->patch_offset < 4 || load32((uintptr_t)r->patch_offset - 4) != HOOK_SET_ID(o->section_id)) return 0;
    uint64_t func = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    if (func & 3 || func + 4 > setup_sd_read_only.guard_bytes || load32((uintptr_t)func) != 0xa9bc7bfdu) return 0;
    uintptr_t table = (uintptr_t)r->table_nor[0];
    uint64_t bytes = r->table_bytes;
    uint64_t rows = load64(table);
    if (rows < o->table_ram + 0x40 || rows >= o->table_ram + bytes) return 0;
    uint64_t found = 0, read = 0;
    for (uint64_t at = rows - o->table_ram; at + 0x40 <= bytes; at += 0x40) {
        uint32_t id = load32(table + at);
        if (id == UINT32_MAX) break;
        ++read;
        if (id == o->section_id) {
            if (found) return 0;            /* two rows for the section */
            found = at;
        }
    }
    w->rows_read = read;
    if (!found) return 0;
    uint64_t dst = load64(table + found + 8), declared = load64(table + found + 16), bss = load64(table + found + 24);
    uint64_t flash = load32(table + found + 40), size = load32(table + found + 48);
    return dst == o->dst && declared == o->head_bytes && bss == dst + declared
        && o->aperture + flash == r->copy_nor && size == o->comp_bytes && load32(table + found + 56) != 0;
}

/* `b to` placed at `from` (a 26-bit word offset, so +-128 MiB); 0 when out of range or not word aligned. */
static uint32_t hook_branch(uint64_t from, uint64_t to)
{
    int64_t d = (int64_t)to - (int64_t)from;
    if ((d & 3) || d < -(INT64_C(1) << 27) || d >= (INT64_C(1) << 27)) return 0;
    return 0x14000000u | ((uint32_t)(d >> 2) & 0x03ffffffu);
}
/* The 19-bit word offset of a PC-relative load or conditional branch, in place. */
static uint32_t hook_imm19(uint64_t from, uint64_t to)
{
    return (((uint32_t)((int64_t)(to - from) >> 2)) & 0x7ffffu) << 5;
}

/* The named-word table (-836). The loader assembles the thirteen words itself from the two addresses and the eight
 * new bytes of text, and the table has to be exactly those words, in this order:
 *     [0]    hook_address:         stock `stp x29, x30, [sp, #-16]!`, new `b cave + 16`
 *     [1..4] cave + 0, 4, 8, 12:   stock zero or nop; new: the old text (two words), the new text (two words)
 *     [5..12] cave + 16 .. + 44:   stock zero or nop; new: ldr x16, [x0, #48]; ldr x17, <old>; cmp x16, x17;
 *                                  b.ne <the displaced instruction>; ldr x17, <new>; str x17, [x0, #48];
 *                                  stp x29, x30, [sp, #-16]!; b hook_address + 4
 * The old text is "Digital ", the new text is eight printable characters that differ from it, and the CRC-32s of
 * the table's stock words and of its new words are the bound ones. */
static int hook_words_ok(void)
{
    volatile struct setup_sd_hook *o = &setup_sd_hook;
    uint64_t h = o->hook_address, c = o->cave_address;
    uint64_t at[HOOK_WORDS];
    uint32_t want[HOOK_WORDS];
    uint32_t new_lo = o->words[3].replacement, new_hi = o->words[4].replacement;
    uint8_t bytes[8];
    for (unsigned k = 0; k < 4; ++k) {
        bytes[k] = (uint8_t)(new_lo >> (8 * k));
        bytes[4 + k] = (uint8_t)(new_hi >> (8 * k));
    }
    for (unsigned k = 0; k < 8; ++k)
        if (bytes[k] < 0x20 || bytes[k] > 0x7e) return 0;
    if (((uint64_t)new_lo | (uint64_t)new_hi << 32) == HOOK_OLD_TEXT) return 0;
    uint32_t hook_new = hook_branch(h, c + 16), back = hook_branch(c + 44, h + 4);
    if (!hook_new || !back) return 0;
    at[0] = h;
    want[0] = hook_new;
    for (unsigned k = 0; k < 4; ++k) at[1 + k] = c + 4 * k;
    want[1] = (uint32_t)HOOK_OLD_TEXT;
    want[2] = (uint32_t)(HOOK_OLD_TEXT >> 32);
    want[3] = new_lo;
    want[4] = new_hi;
    for (unsigned k = 0; k < 8; ++k) at[5 + k] = c + 16 + 4 * k;
    want[5] = 0xf9401810u;                               /* ldr x16, [x0, #48] */
    want[6] = 0x58000011u | hook_imm19(c + 20, c);       /* ldr x17, <old text> */
    want[7] = 0xeb11021fu;                               /* cmp x16, x17 */
    want[8] = 0x54000001u | hook_imm19(c + 28, c + 40);  /* b.ne the displaced instruction */
    want[9] = 0x58000011u | hook_imm19(c + 32, c + 8);   /* ldr x17, <new text> */
    want[10] = 0xf9001811u;                              /* str x17, [x0, #48] */
    want[11] = HOOK_DISPLACED;                           /* stp x29, x30, [sp, #-16]! */
    want[12] = back;                                     /* b hook_address + 4 */
    uint8_t stock_bytes[4 * HOOK_WORDS], new_bytes[4 * HOOK_WORDS];
    for (unsigned n = 0; n < HOOK_WORDS; ++n) {
        uint32_t stock = o->words[n].stock;
        if (o->words[n].address != at[n] || o->words[n].replacement != want[n]) return 0;
        if (n == 0 ? stock != HOOK_DISPLACED : (stock != 0 && stock != 0xd503201fu)) return 0;
        for (unsigned k = 0; k < 4; ++k) {
            stock_bytes[4 * n + k] = (uint8_t)(stock >> (8 * k));
            new_bytes[4 * n + k] = (uint8_t)(want[n] >> (8 * k));
        }
    }
    for (unsigned n = HOOK_WORDS; n < HOOK_MAX_WORDS; ++n)
        if (o->words[n].address || o->words[n].stock || o->words[n].replacement) return 0;
    o->words_crc32_measured[0] = x70_crc32_update(0, stock_bytes, sizeof stock_bytes);
    o->words_crc32_measured[1] = x70_crc32_update(0, new_bytes, sizeof new_bytes);
    return o->words_crc32_measured[0] == o->stock_crc32 && o->words_crc32_measured[1] == o->modified_crc32;
}

/* Every word of the stub's parameter block is what the rest of the binding and the loader's own lamp
 * configuration say it has to be (as the Exif build's check): its own address, the return address of the call, the
 * stage's load function, the section id, destination and initialized bytes, the named-word table (the binding's,
 * and zero beyond the count), and the lamp as the prelude drives it. The outputs have to be zero. */
static int hook_stub_params_ok(void)
{
    const volatile struct setup_sd_copy_stub *s = &setup_sd_copy_stub;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_hook *o = &setup_sd_hook;
    if (s->params_offset & 7 || s->params_offset > s->stub_bytes
            || s->stub_bytes - s->params_offset != HOOK_STUB_PARAMS) return 0;
    uint64_t pio = 0;
    uint32_t green = 0, red = 0, pin = 0;
    xp5_setup_lamp_config(&pio, &green, &red, &pin);
    uint64_t bit = (uint64_t)1 << pin;
    if (((uint32_t)r->patch_old & 0xfc000000u) != 0x94000000u || green >= 16 || red >= 16 || pin >= 8) return 0;
    uint64_t func = (uint64_t)redirect_bl_target((uint32_t)r->patch_old, r->patch_offset);
    for (uint64_t n = 0; n < HOOK_MAX_WORDS; ++n) {
        uint64_t address = n < o->count ? o->words[n].address : 0;
        uint64_t words = n < o->count ? ((uint64_t)o->words[n].stock | (uint64_t)o->words[n].replacement << 32) : 0;
        if (copy_stub_param(HK_P_TABLE + 16 * n) != address || copy_stub_param(HK_P_TABLE + 16 * n + 8) != words)
            return 0;
    }
    return copy_stub_param(HK_P_SELF) == s->stub_offset
        && copy_stub_param(HK_P_RETURN) == r->patch_offset + 4
        && copy_stub_param(HK_P_ID) == o->section_id
        && copy_stub_param(HK_P_FUNC) == func
        && copy_stub_param(HK_P_DST) == o->dst
        && copy_stub_param(HK_P_BYTES) == o->head_bytes
        && copy_stub_param(HK_P_COUNT) == o->count
        && copy_stub_param(HK_P_GREEN) == pio + 64 * green
        && copy_stub_param(HK_P_RED) == pio + 64 * red
        && copy_stub_param(HK_P_PIN) == bit
        && copy_stub_param(HK_P_ENABLE) == pio + 0x500
        && copy_stub_param(HK_P_ENABLE_GREEN) == (((uint64_t)1 << (green + 16)) | ((uint64_t)1 << green))
        && copy_stub_param(HK_P_ENABLE_RED) == (((uint64_t)1 << (red + 16)) | ((uint64_t)1 << red))
        && copy_stub_param(HK_P_MUX) == ((uint64_t)3 << (2 * pin + 16))
        && copy_stub_param(HK_P_RESTORE) == ((bit << 16) | bit)
        && copy_stub_param(HK_P_PULSE) >= 1 && copy_stub_param(HK_P_PULSE) <= ((uint64_t)1 << 28)
        && copy_stub_param(HK_P_GAP) >= 1 && copy_stub_param(HK_P_GAP) <= ((uint64_t)1 << 28)
        && !copy_stub_param(HK_OUT_STATUS) && !copy_stub_param(HK_OUT_BAD)
        && !copy_stub_param(HK_OUT_RESULT) && !copy_stub_param(HK_OUT_WRITTEN);
}
#define STUB_PARAMS_OK() hook_stub_params_ok()
#else
#define STUB_PARAMS_OK() copy_stub_params_ok()
#endif

#ifdef XP5_MARKER
_Static_assert(sizeof(struct setup_sd_marker) == 40 + 12 * MARKER_MAX_WORDS + 32, "marker ABI");
volatile struct setup_sd_marker setup_sd_marker = { .abi = 1 };

/* The marker binding is well formed: the named words ascend, are aligned, differ from their stock
 * words and lie below the section's declared size (never in the zero tail the stage fills in parallel),
 * the program's parameter block is inside it, and the modified CRC-32 is not the flash's. */
static int marker_valid(void)
{
    const volatile struct setup_sd_marker *m = &setup_sd_marker;
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    if (m->abi != 1 || !m->count || m->count > MARKER_MAX_WORDS || m->modified_crc32 > UINT32_MAX
            || m->modified_crc32 == r->copy_crc32 || !m->code_bytes || (m->code_bytes & 3)
            || m->code_bytes > r->copy_bytes || (m->params_offset & 7) || m->params_offset > m->code_bytes
            || m->code_bytes - m->params_offset < MARKER_PARAMS)
        return 0;
    for (uint64_t n = 0; n < m->count; ++n) {
        uint64_t offset = m->words[n].offset;
        if ((offset & 3) || offset + 4 > m->code_bytes || m->words[n].stock == m->words[n].replacement
                || (n && offset <= m->words[n - 1].offset))
            return 0;
    }
    return 1;
}

/* The word at `offset` of the copy range as it is or will be after the named words: the named word's
 * new value, else the DRAM copy (equal to the flash, proven, outside the named words). */
static uint32_t marker_effective(uint64_t offset)
{
    const volatile struct setup_sd_marker *m = &setup_sd_marker;
    for (uint64_t n = 0; n < m->count; ++n)
        if (m->words[n].offset == offset) return m->words[n].replacement;
    return load32((uintptr_t)setup_sd_read_only.destination + (uintptr_t)setup_sd_redirect.copy_file_offset
                  + (uintptr_t)offset);
}

static uint64_t marker_param(uint64_t offset)
{
    uint64_t at = setup_sd_marker.params_offset + offset;
    return (uint64_t)marker_effective(at) | (uint64_t)marker_effective(at + 4) << 32;
}

/* The binding agrees with the section's own header, which is in the copy and equals the flash at this point: the
 * address at +8 is the copy's, the declared size at +0x10 is the binding's (so a binding cannot move the limit that
 * keeps the named words out of the zero tail), and the entry point at +0x18 is one of the named words (the hook). */
static int marker_header_ok(void)
{
    const volatile struct setup_sd_marker *m = &setup_sd_marker;
    uintptr_t at = (uintptr_t)setup_sd_read_only.destination + (uintptr_t)setup_sd_redirect.copy_file_offset;
    uint64_t address = (uint64_t)load32(at + MARKER_HEADER_ADDRESS) | (uint64_t)load32(at + MARKER_HEADER_ADDRESS + 4) << 32;
    uint64_t declared = (uint64_t)load32(at + MARKER_HEADER_DECLARED) | (uint64_t)load32(at + MARKER_HEADER_DECLARED + 4) << 32;
    uint64_t entry = (uint64_t)load32(at + MARKER_HEADER_ENTRY) | (uint64_t)load32(at + MARKER_HEADER_ENTRY + 4) << 32;
    if (address != setup_sd_redirect.copy_file_offset || declared != m->code_bytes || entry < address) return 0;
    for (uint64_t n = 0; n < m->count; ++n)
        if (m->words[n].offset == entry - address) return 1;
    return 0;
}

/* Every word of the marker program's parameter block is what the loader's own lamp configuration says,
 * as for the copy stub's block: the program drives only the lamp pins and registers the prelude does. */
static int marker_params_ok(void)
{
    uint64_t pio = 0;
    uint32_t green = 0, red = 0, pin = 0;
    xp5_setup_lamp_config(&pio, &green, &red, &pin);
    if (green >= 16 || red >= 16 || pin >= 8) return 0;
    uint64_t bit = (uint64_t)1 << pin;
    return marker_param(MARKER_P_GREEN) == pio + 64 * green
        && marker_param(MARKER_P_RED) == pio + 64 * red
        && marker_param(MARKER_P_PIN) == bit
        && marker_param(MARKER_P_ENABLE) == pio + 0x500
        && marker_param(MARKER_P_ENABLE_GREEN) == (((uint64_t)1 << (green + 16)) | ((uint64_t)1 << green))
        && marker_param(MARKER_P_ENABLE_RED) == (((uint64_t)1 << (red + 16)) | ((uint64_t)1 << red))
        && marker_param(MARKER_P_MUX) == ((uint64_t)3 << (2 * pin + 16))
        && marker_param(MARKER_P_RESTORE) == ((bit << 16) | bit)
        && marker_param(MARKER_P_PHASE) >= 1 && marker_param(MARKER_P_PHASE) <= ((uint64_t)1 << 28);
}

/* The flash range against the DRAM copy, word for word, with the named words allowed to differ:
 *   modified 0 (the card's file is the stock-derived one): the copy equals the flash everywhere;
 *   modified 1 (after the change): the copy equals the flash everywhere but the named words, which hold
 *   their new values.
 * In both, each named word has to hold its bound stock value in the flash. Counts the named words that do
 * not (flash_word_errors) and the other words that are not as they must be (other_word_errors), and
 * returns the CRC-32 of the flash range and of the section as it is (modified 1) or will be (modified 0)
 * after the change. */
static void marker_compare(uintptr_t flash, uintptr_t copy, uint64_t bytes, int modified,
                           uint32_t *flash_crc, uint32_t *image_crc)
{
    volatile struct setup_sd_marker *m = &setup_sd_marker;
    uint32_t crc_flash = 0, crc_image = 0;
    uint64_t flash_bad = 0, other_bad = 0, next = 0;
    uint32_t *flash_words = (uint32_t *)bounce;
    uint32_t *image_words = flash_words + sizeof(bounce) / 8;
    for (uint64_t done = 0; done < bytes;) {
        uint64_t n = bytes - done;
        if (n > sizeof(bounce) / 2) n = sizeof(bounce) / 2;
        for (uint64_t at = 0; at < n / 4; ++at) {
            uint64_t offset = done + 4 * at;
            uint32_t word = load32(flash + offset), held = load32(copy + offset);
            flash_words[at] = word;
            if (next < m->count && m->words[next].offset == offset) {
                uint32_t stock = m->words[next].stock, replacement = m->words[next].replacement;
                ++next;
                if (word != stock) ++flash_bad;
                if (held != (modified ? replacement : word)) ++other_bad;
                image_words[at] = modified ? held : replacement;
            } else {
                if (held != word) ++other_bad;
                image_words[at] = modified ? held : word;
            }
        }
        crc_flash = x70_crc32_update(crc_flash, flash_words, (size_t)n);
        crc_image = x70_crc32_update(crc_image, image_words, (size_t)n);
        done += n;
        setup_sd_redirect.compared_bytes = done;
    }
    m->flash_word_errors = flash_bad;
    m->other_word_errors = other_bad;
    *flash_crc = crc_flash;
    *image_crc = crc_image;
}

/* Store the named words into the DRAM copy: `stock` the flash's words (taking the change back), else the
 * new ones. 32-bit stores, one barrier at the end. The stage reads the copy only after the hand-off,
 * and the copy stub checks it at that moment. */
static void marker_dram_write(int stock)
{
    volatile struct setup_sd_marker *m = &setup_sd_marker;
    uintptr_t base = (uintptr_t)setup_sd_read_only.destination + (uintptr_t)setup_sd_redirect.copy_file_offset;
    for (uint64_t n = 0; n < m->count; ++n) {
        uint32_t word = stock ? m->words[n].stock : m->words[n].replacement;
        __asm__ volatile("str %w1, [%0]" : : "r"(base + m->words[n].offset), "r"(word) : "memory");
    }
    __asm__ volatile("dsb sy" : : : "memory");
    m->words_written = stock ? 0 : m->count;
}
#endif

/* The same kind of check as read_only_valid(): nothing is read or written before the binding is
 * known to be well formed. The copy has to lie inside the file, the changed word inside the guard
 * and away from the selector, and both flash ranges inside the aperture. */
static int redirect_valid(void)
{
    const volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    uint64_t file = setup_sd_request.bytes;
    return r->abi == 1 && r->apply <= 1
        && !(r->patch_offset & 3) && r->patch_offset <= guard->guard_bytes - 4
        && (r->patch_offset + 4 <= guard->selector_offset || r->patch_offset >= guard->selector_offset + 8)
        && r->patch_old <= UINT32_MAX && r->patch_new <= UINT32_MAX && r->patch_old != r->patch_new
#ifdef XP5_COPY_STUB
        /* The stock word and the new word are both `bl`; the new one calls the stub's entry. */
        && ((uint32_t)r->patch_old & 0xfc000000u) == 0x94000000u
        && redirect_word_is_bl_to((uint32_t)r->patch_new, r->patch_offset, setup_sd_copy_stub.stub_offset)
        && copy_stub_valid()
#ifdef XP5_MARKER
        && marker_valid()
#endif
#ifdef XP5_OS
        && os_valid()
#endif
#ifdef XP5_EXIF
        && exif_valid()
#endif
#ifdef XP5_HOOK
        && hook_valid()
#endif
#else
        && redirect_word_is_orr_of((uint32_t)r->patch_new, guard->destination)
#endif
        && r->ram0_stock_crc32 <= UINT32_MAX && r->ram0_patched_crc32 <= UINT32_MAX
        && r->ram0_stock_crc32 != r->ram0_patched_crc32
        && !(r->copy_file_offset & 3) && r->copy_bytes && !(r->copy_bytes & 3)
        && r->copy_file_offset <= file && r->copy_bytes <= file - r->copy_file_offset
        && r->copy_crc32 <= UINT32_MAX && redirect_aperture(r->copy_nor, r->copy_bytes)
        && r->table_bytes && !(r->table_bytes & 3) && r->table_bytes <= 0x1000
        && redirect_aperture(r->table_nor[0], r->table_bytes)
        && redirect_aperture(r->table_nor[1], r->table_bytes)
        && r->table_crc32[0] <= UINT32_MAX && r->table_crc32[1] <= UINT32_MAX;
}

/* One word, 32-bit store, then the barriers a code change needs (the instruction cache is off at
 * this stage; the maintenance is for the day it is not). The other cores are parked in the ROM
 * and RAM 0 holds the complete stock image either way, so a core that woke here would run either
 * the stock word or the proven one, both of which are whole programs. */
static inline void ram0_word_store(uintptr_t at, uint32_t value)
{
    __asm__ volatile("str %w1, [%0]\n\tdsb sy\n\tic ialluis\n\tdsb sy\n\tisb"
                     : : "r"(at), "r"(value) : "memory");
}

/* CRC-32 of the flash range while comparing it, word for word, with the DRAM copy: both are read
 * with 32-bit loads (the flash through the aperture). Returns 1 when every word is equal. */
static int redirect_compare(uintptr_t flash, uintptr_t copy, uint64_t bytes, uint32_t *flash_crc)
{
    uint32_t crc = 0, differ = 0;
    for (uint64_t done = 0; done < bytes;) {
        uint64_t n = bytes-done;
        if (n > sizeof(bounce)) n = sizeof(bounce);
        uint32_t *chunk = (uint32_t *)bounce;
        for (uint64_t at = 0; at < n/4; ++at) {
            uint32_t word = load32(flash+done+4*at);
            chunk[at] = word;
            differ |= word ^ load32(copy+done+4*at);
        }
        crc = x70_crc32_update(crc, bounce, (size_t)n);
        done += n;
        setup_sd_redirect.compared_bytes = done;
    }
    *flash_crc = crc;
    return differ == 0;
}

/* A change to RAM 0 that cannot be verified or taken back (-901), or a RAM 0 that is not the stock
 * image at the end of a verify-only run (-902): never hand over. As the guard halt, with its own
 * error code. */
static void redirect_halt(int error) __attribute__((noreturn));
static void redirect_halt(int error)
{
    __asm__ volatile("msr daifset, #0xf" : : : "memory");
    setup_sd_progress.error = (uint64_t)(int64_t)error;
    __asm__ volatile("dsb sy" : : : "memory");
    for (;;) {
        xp5_setup_lamp(1, 0);
        delay(0, 200);
        xp5_setup_lamp(0, 1);
        delay(0, 200);
    }
}

/* Store the stock word again and read RAM 0 back: 1 when it is the stock image (CRC-32 and selector). */
static int redirect_take_back(void)
{
    volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    ram0_word_store((uintptr_t)r->patch_offset, (uint32_t)r->patch_old);
#ifdef XP5_COPY_STUB
    /* The call word first, so that nothing reaches the stub, then the stub's region. */
    copy_stub_write(1);
#endif
#ifdef XP5_MARKER
    /* The DRAM copy is the flash's again too (nothing reads it once RAM 0 is the stock image). */
    marker_dram_write(1);
#endif
    r->ram0_crc32_final = physical_crc32(0, guard->guard_bytes);
    return r->ram0_crc32_final == r->ram0_stock_crc32 && selector_word() == guard->selector_before;
}

/* The checks, in the order that keeps everything read-only until the last one has passed:
 *  1. the two section tables in the flash are the bound ones (they name the range the stock stage
 *     copies, its destination and its length);
 *  2. the flash range is the bound one, and the DRAM copy equals it word for word;
 *  3. RAM 0 is the stock reset image the packager measured (the guard's CRC from after the stock
 *     initializer) and holds the stock word at the site.
 * With `apply`, the one word is then stored, RAM 0 read back (CRC and word) and, if that does not
 * match the packager's patched image, the stock word is stored again and RAM 0 checked against
 * the stock image; a change that cannot be taken back halts (-901).
 * Returns 0 or a negative error, with `failure_blinks` 7 (not proven) or 8 (changed, not
 * verified, restored). RAM 0 is as it was in every returned failure. */
static int redirect_run(void)
{
    volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    uintptr_t destination = (uintptr_t)guard->destination;
    failure_blinks = 7;
    /* From here the loader reads the flash aperture with the CPU, which a camera has never done at
     * this scale: steady orange (red and green), held for 0.4 s so that it can be seen, and kept
     * for as long as the reads take. A hang in them stays orange. */
    xp5_setup_lamp(1, 1);
    delay(0, 400);
    for (unsigned n = 0; n < 2; ++n) {
        if (physical_crc32((uintptr_t)r->table_nor[n], r->table_bytes) != r->table_crc32[n]) {
            r->status = REDIRECT_TABLE_DIFFERS;
            return -830;
        }
    }
    uint32_t flash_crc = 0;
#ifdef XP5_MARKER
    /* The flash range is the stock section (its bound CRC-32) and every named word holds its bound
     * stock value in it; the card's file is the stock-derived one, so the DRAM copy equals the flash in
     * every word now; and applying the named words gives the bound modified CRC-32. */
    uint32_t image_crc = 0;
    marker_compare((uintptr_t)r->copy_nor, destination+(uintptr_t)r->copy_file_offset, r->copy_bytes, 0,
                   &flash_crc, &image_crc);
    r->nor_crc32 = flash_crc;
    if (flash_crc != r->copy_crc32) {
        r->status = REDIRECT_NOR_DIFFERS;
        return -831;
    }
    if (setup_sd_marker.other_word_errors) {
        r->status = REDIRECT_COPY_DIFFERS;
        return -832;
    }
    if (setup_sd_marker.flash_word_errors || image_crc != setup_sd_marker.modified_crc32 || !marker_header_ok()) {
        r->status = REDIRECT_MARKER_UNPROVEN;
        return -835;
    }
    if (!marker_params_ok()) {
        r->status = REDIRECT_MARKER_UNPROVEN;
        return -836;
    }
#elif defined(XP5_OS)
    /* The compressed flash range is the stock one (its bound CRC-32), and the DRAM copy is the decoded section
     * the packager made from it: the read-back CRC-32 of the whole file (which is the copy) has to be the bound
     * one. Whether the hardware decodes that flash to those bytes is what the stub finds out at the moment of
     * use. */
    flash_crc = physical_crc32((uintptr_t)r->copy_nor, setup_sd_os.comp_bytes);
    setup_sd_os.comp_crc32_measured = flash_crc;
    r->nor_crc32 = flash_crc;
    if (flash_crc != setup_sd_os.comp_crc32) {
        r->status = REDIRECT_NOR_DIFFERS;
        return -831;
    }
    setup_sd_os.copy_crc32_measured = guard->readback_crc32;
    r->compared_bytes = r->copy_bytes;
    if (guard->readback_crc32 != r->copy_crc32) {
        r->status = REDIRECT_COPY_DIFFERS;
        return -832;
    }
#elif defined(XP5_EXIF)
    /* The compressed flash range is the stock one (its bound CRC-32); nothing of the OS comes from the card. The
     * only file is the small one the read-only startup requires, and its read-back CRC-32 has to be the bound one.
     * Whether the hardware decodes the flash to the bytes the packager expects around the named words is what the
     * stub finds out, word by word, at the moment of use. */
    flash_crc = physical_crc32((uintptr_t)r->copy_nor, setup_sd_exif.comp_bytes);
    setup_sd_exif.comp_crc32_measured = flash_crc;
    r->nor_crc32 = flash_crc;
    if (flash_crc != setup_sd_exif.comp_crc32) {
        r->status = REDIRECT_NOR_DIFFERS;
        return -831;
    }
    setup_sd_exif.copy_crc32_measured = guard->readback_crc32;
    r->compared_bytes = r->copy_bytes;
    if (guard->readback_crc32 != r->copy_crc32) {
        r->status = REDIRECT_COPY_DIFFERS;
        return -832;
    }
#elif defined(XP5_HOOK)
    /* As the Exif build: the compressed flash range is the stock one (its bound CRC-32), nothing of the OS comes from
     * the card, and the small file's read-back CRC-32 is the bound one. Whether the hardware decodes the flash to the
     * bytes the packager expects at the thirteen named words is what the stub finds out at the moment of use. */
    flash_crc = physical_crc32((uintptr_t)r->copy_nor, setup_sd_hook.comp_bytes);
    setup_sd_hook.comp_crc32_measured = flash_crc;
    r->nor_crc32 = flash_crc;
    if (flash_crc != setup_sd_hook.comp_crc32) {
        r->status = REDIRECT_NOR_DIFFERS;
        return -831;
    }
    setup_sd_hook.copy_crc32_measured = guard->readback_crc32;
    r->compared_bytes = r->copy_bytes;
    if (guard->readback_crc32 != r->copy_crc32) {
        r->status = REDIRECT_COPY_DIFFERS;
        return -832;
    }
#else
    int equal = redirect_compare((uintptr_t)r->copy_nor,
                                 destination+(uintptr_t)r->copy_file_offset, r->copy_bytes,
                                 &flash_crc);
    r->nor_crc32 = flash_crc;
    if (flash_crc != r->copy_crc32) {
        r->status = REDIRECT_NOR_DIFFERS;
        return -831;
    }
    if (!equal) {
        r->status = REDIRECT_COPY_DIFFERS;
        return -832;
    }
#endif
    /* The guard has already shown RAM 0 unchanged since the stock initializer. */
    if (guard->ram0_crc32_before != r->ram0_stock_crc32
            || load32((uintptr_t)r->patch_offset) != (uint32_t)r->patch_old) {
        r->status = REDIRECT_RAM0_UNEXPECTED;
        return -833;
    }
#ifdef XP5_EXIF
    /* The stage's call and the section's row in the (proven) flash table are the bound ones, and the named
     * words are well formed: the stub then checks each of them against the decode at the moment of use. */
    if (!exif_stage_ok()) {
        r->status = REDIRECT_EXIF_UNPROVEN;
        return -835;
    }
    if (!exif_words_ok()) {
        r->status = REDIRECT_EXIF_UNPROVEN;
        return -836;
    }
#endif
#ifdef XP5_HOOK
    /* The stage's call and the section's row in the (proven) flash table are the bound ones, and the thirteen
     * words are exactly the program this loader assembles: the stub then checks each of them against the decode at
     * the moment of use. */
    if (!hook_stage_ok()) {
        r->status = REDIRECT_HOOK_UNPROVEN;
        return -835;
    }
    if (!hook_words_ok()) {
        r->status = REDIRECT_HOOK_UNPROVEN;
        return -836;
    }
#endif
#ifdef XP5_COPY_STUB
    /* The stub's region is the stock filler, and the stub bytes are the bound ones. (The first is
     * also covered by the stock image's CRC-32 above; it is checked word for word because the
     * stub's place is only dead padding if it holds nothing else.) */
    if (!copy_stub_region_is_stock() || copy_stub_image_crc32() != (uint32_t)setup_sd_copy_stub.stub_crc32
            || !STUB_PARAMS_OK()) {
        r->status = REDIRECT_STUB_UNEXPECTED;
        return -834;
    }
#endif
    if (!r->apply) {
        /* Nothing was written: RAM 0 has to be the stock image still. If it is not, something else
         * wrote it. */
        r->ram0_crc32_final = physical_crc32(0, guard->guard_bytes);
        if (r->ram0_crc32_final != r->ram0_stock_crc32 || selector_word() != guard->selector_before) {
            r->status = REDIRECT_RAM0_CHANGED;
            redirect_halt(-902);
        }
        r->status = REDIRECT_VERIFIED;
        return 0;
    }
    uintptr_t at = (uintptr_t)r->patch_offset;
#ifdef XP5_MARKER
    /* The named words into the DRAM copy (RAM 0 is still the stock image, so nothing reads the copy
     * yet), then the whole copy against the flash again: every word but the named ones equal, each
     * named word its new value, the bound modified CRC-32. Anything else: the words go back. */
    marker_dram_write(0);
    uint32_t after_flash = 0, after_image = 0;
    marker_compare((uintptr_t)r->copy_nor, destination+(uintptr_t)r->copy_file_offset, r->copy_bytes, 1,
                   &after_flash, &after_image);
    setup_sd_marker.applied_crc32 = after_image;
    if (setup_sd_marker.flash_word_errors || setup_sd_marker.other_word_errors
            || after_flash != r->copy_crc32 || after_image != setup_sd_marker.modified_crc32) {
        marker_dram_write(1);
        failure_blinks = 8;
        r->status = REDIRECT_MARKER_RESTORED;
        return -837;
    }
#endif
#ifdef XP5_COPY_STUB
    /* The stub first, into padding nothing reaches; read the region back; only then the call word
     * that makes the stage reach it. A region that does not read back is taken back with the call
     * word never stored. */
    copy_stub_write(0);
    setup_sd_copy_stub.region_crc32 = physical_crc32((uintptr_t)setup_sd_copy_stub.stub_offset,
                                                      setup_sd_copy_stub.stub_bytes);
    int stored = setup_sd_copy_stub.region_crc32 == setup_sd_copy_stub.stub_crc32;
    if (stored) ram0_word_store(at, (uint32_t)r->patch_new);
    r->ram0_crc32_final = physical_crc32(0, guard->guard_bytes);
    if (stored && r->ram0_crc32_final == r->ram0_patched_crc32 && load32(at) == (uint32_t)r->patch_new
            && selector_word() == guard->selector_before) {
        r->status = REDIRECT_ARMED;
        return 0;
    }
#else
    ram0_word_store(at, (uint32_t)r->patch_new);
    r->ram0_crc32_final = physical_crc32(0, guard->guard_bytes);
    if (r->ram0_crc32_final == r->ram0_patched_crc32 && load32(at) == (uint32_t)r->patch_new
            && selector_word() == guard->selector_before) {
        r->status = REDIRECT_ARMED;
        return 0;
    }
#endif
    if (!redirect_take_back()) {
        r->status = REDIRECT_STUCK;
        redirect_halt(-901);
    }
    failure_blinks = 8;
    r->status = REDIRECT_RESTORED;
    return -840;
}

/* The last look, after the lamp blinks and right before the hand-off: an armed redirect is only
 * kept if the DRAM copy still has the bound CRC-32 and RAM 0 is still the packager's patched image.
 * If not, the stock word goes back (-901 halt if RAM 0 then is not the stock image) and the stock
 * boot goes on from the flash (-841, status COPY_CHANGED, red x9). It narrows the window between
 * the check and the stage's copy to the hand-off; it does not close it. */
static int redirect_recheck(void)
{
    volatile struct setup_sd_redirect *r = &setup_sd_redirect;
    const volatile struct setup_sd_read_only *guard = &setup_sd_read_only;
    if (!r->apply || r->status != REDIRECT_ARMED) return 0;
    failure_blinks = 9;
    xp5_setup_lamp(1, 1);
    uint32_t copy = physical_crc32((uintptr_t)guard->destination+(uintptr_t)r->copy_file_offset,
                                   r->copy_bytes);
    uint32_t ram0 = physical_crc32(0, guard->guard_bytes);
    xp5_setup_lamp(0, 0);
    if (copy == COPY_CRC_EXPECTED && ram0 == r->ram0_patched_crc32) return 0;
    if (!redirect_take_back()) {
        r->status = REDIRECT_STUCK;
        redirect_halt(-901);
    }
    r->status = REDIRECT_COPY_CHANGED;
    return -841;
}

/* A proven redirect, told from the plain read: green blinks after the lamp has gone out, two for
 * "verified" and three for "armed" (a failure is red). */
static void redirect_signal(void)
{
#if defined(XP5_HOOK)
    unsigned blinks = setup_sd_redirect.apply ? 8 : 2;
#elif defined(XP5_EXIF)
    unsigned blinks = setup_sd_redirect.apply ? 7 : 2;
#elif defined(XP5_OS)
    unsigned blinks = setup_sd_redirect.apply ? 6 : 2;
#elif defined(XP5_MARKER)
    unsigned blinks = setup_sd_redirect.apply ? 5 : 2;
#elif defined(XP5_COPY_STUB)
    unsigned blinks = setup_sd_redirect.apply ? 4 : 2;
#else
    unsigned blinks = setup_sd_redirect.apply ? 3 : 2;
#endif
    delay(0, 400);
    for (unsigned n = 0; n < blinks; ++n) {
        xp5_setup_lamp(1, 0);
        delay(0, 200);
        xp5_setup_lamp(0, 0);
        delay(0, 200);
    }
}
#endif

/* Runs in place of the stock initializer's call. The stock initializer always runs, first,
 * unchanged (clocks, DDR training, the reset image into RAM 0); what follows fails soft, with one
 * exception: an error is recorded in the progress block, shown on the lamp, and the stock
 * bootstrap goes on from the installed flash, but RAM 0 found changed halts (guard_halt). */
void setup_sd_initialize(void)
{
    setup_sd_progress.magic = (uint64_t)'S' | (uint64_t)'D' << 8 |
                              (uint64_t)'B' << 16 | (uint64_t)'T' << 24;
    setup_sd_progress.stage = 1;
    int error = read_only_valid() ? 0 : -100;
#ifdef XP5_CHECKED_REDIRECT
    if (!error && !redirect_valid()) error = -100;
#endif
    boot_setup_initialize();
    setup_sd_progress.stage = 2;
    if (!error) {
        guard_arm();
        /* Reading: green, which the stock initializer may have put out. */
        xp5_setup_lamp(1, 0);
        error = read_only_load();
        if (!guard_intact()) guard_halt();
#ifdef XP5_CHECKED_REDIRECT
        if (!error) error = redirect_run();
#endif
    }
    if (sd_touched) sd_host_quiesce();
    __asm__ volatile("dsb sy" : : : "memory");
    if (error) {
        setup_sd_progress.error = (uint64_t)(int64_t)error;
        __atomic_store_n(&a64_boot_ready, 2, __ATOMIC_RELEASE);
        xp5_setup_lamp(0, 0);
        read_only_signal_failure();
        return;
    }
#ifdef XP5_CHECKED_REDIRECT
    xp5_setup_lamp(0, 0);
    redirect_signal();
    error = redirect_recheck();
    if (error) {
        setup_sd_progress.error = (uint64_t)(int64_t)error;
        __atomic_store_n(&a64_boot_ready, 2, __ATOMIC_RELEASE);
        read_only_signal_failure();
        return;
    }
    setup_sd_progress.stage = 8;
    __atomic_store_n(&a64_boot_ready, 1, __ATOMIC_RELEASE);
#else
    setup_sd_progress.stage = 8;
    __atomic_store_n(&a64_boot_ready, 1, __ATOMIC_RELEASE);
    xp5_setup_lamp(0, 0);
#endif
}
#else
#ifndef XP5_INTERNAL_FLASH
#if XP5_HANDOFF_RESULT || XP5_EXTENT_ZERO_RUNS
static uint8_t scratch[512] __attribute__((aligned(64)));
#endif
#if XP5_EXTENT_ZERO_RUNS
static int crc_instructions;
#endif

#if XP5_HANDOFF_RESULT
/* The first 16 requested words are the lamp fallback when the result file
 * cannot be written. The range loop records them as it reads them, so a risky
 * range is never read before the earlier ranges are on the card; after a
 * failure the words it did not reach are read here. */
static uint32_t handoff_values_read;

static void record_handoff_value(uint32_t index, uint32_t value)
{
    if (index < 16 && index == handoff_values_read) {
        setup_sd_handoff_values[index] = value;
        handoff_values_read = index + 1;
    }
}

static uint32_t capture_handoff_values(void)
{
    uint32_t index = 0;
    for (uint32_t k = 0; k < setup_sd_handoff_ranges.count && k < HANDOFF_RESULT_RANGES; ++k) {
        const struct setup_sd_handoff_range *range = &setup_sd_handoff_ranges.ranges[k];
        for (uint32_t n = 0; n < range->words && index < 16; ++n, ++index)
            if (index >= handoff_values_read)
                record_handoff_value(index,
                    *(volatile uint32_t *)(uintptr_t)(range->address + 4u * n));
    }
    __asm__ volatile("dsb sy" : : : "memory");
    return index;
}

/* Field 53 is the result-file error, 70-73 the gate arrival slots and 74+n
 * the first requested words. */
static void transmit_handoff_trace(uint32_t count) __attribute__((noreturn));
static void transmit_handoff_trace(uint32_t count)
{
    for (;;) {
        transmit_ocr_packet(0, MARBLE_LED_CALIBRATION);
        transmit_ocr_packet(53, (uint32_t)setup_sd_progress.error);
        for (unsigned n = 0; n < 4; ++n)
            transmit_ocr_packet(70 + n, a64_boot_arrivals[n]);
        for (uint32_t n = 0; n < count; ++n)
            transmit_ocr_packet(74 + n, setup_sd_handoff_values[n]);
    }
}

#define RESULT_PROGRAM_ATTEMPTS 1000u
/* Transfer complete for a write follows the card's programming busy. The
 * request's poll limit (100,000) suits reads: W1 (2026-11-11) wrote sector 0
 * of the result file, then timed out (-1203) while the X-H2 card was still
 * programming. The X100VI boot-ROM dump wrote 512 KiB with this bound and the
 * same library calls (decomp/mods/setup-sd-dump/dump.c). */
#define RESULT_WRITE_POLLS 100000000u
static struct handoff_result_header result_header __attribute__((aligned(64)));
static struct handoff_result_echo result_echo[HANDOFF_RESULT_RANGES] __attribute__((aligned(64)));
static struct card_result_file result_file;

/* Only the result file's own data sectors are written, never the FAT or a
 * directory sector, so FatFs's window stays valid. */
static int write_result_sector(void *context, uint32_t lba, const uint8_t data[512])
{
    (void)context;
    uintptr_t host = setup_sd_board_host();
    int result = sd_card_write_blocks(host, &card, lba, 1, data, RESULT_WRITE_POLLS, delay, 0, 0, 0);
    return result ? result
                  : sd_card_wait_transfer_state(host, &card, RESULT_WRITE_POLLS,
                                                RESULT_PROGRAM_ATTEMPTS, delay, 0);
}

static int save_result_header(void)
{
    result_header.crc32 = x70_crc32(&result_header, 508);
    return card_result_write_header(&result_file, (const uint8_t *)&result_header, scratch);
}

static uint32_t range_sectors(uint32_t words)
{
    return (words + 127u) / 128u;
}

/* Errors: -1001 invalid request, then -1100/-1200/-1300/-1400 plus the
 * library result for open, header, echo and range data. */
static int write_handoff_result(void)
{
    const struct setup_sd_handoff_ranges *request = &setup_sd_handoff_ranges;
    uint32_t count = request->count;
    if (!count || count > HANDOFF_RESULT_RANGES || request->file_bytes & 511) return -1001;
    uint64_t sectors = HANDOFF_RESULT_DATA_SECTOR;
    for (uint32_t k = 0; k < count; ++k) {
        const struct setup_sd_handoff_range *range = &request->ranges[k];
        if (!range->words || range->address & 3
                || range->address + 4ull * range->words > (1ull << 32)) return -1001;
        sectors += range_sectors(range->words);
    }
    if (sectors * 512u > request->file_bytes) return -1001;
    int result = card_result_open(&result_file, &volume, HANDOFF_RESULT_NAME, request->file_bytes,
                                  write_result_sector, 0, scratch);
    if (result) return -1100 + result;
    static const char magic[8] = CARD_RESULT_MAGIC;
    for (unsigned n = 0; n < 8; ++n) result_header.magic[n] = magic[n];
    result_header.version = HANDOFF_RESULT_VERSION;
    result_header.stage = HANDOFF_RESULT_OPENED;
    result_header.range_count = count;
    result_header.ocr = card.ocr;
    result_header.rca = card.rca;
    result_header.capacity = card.capacity_bytes;
    result_header.image_bytes = setup_sd_progress.loaded;
    result_header.image_crc32 = (uint32_t)setup_sd_progress.crc32;
    result_header.current_el = setup_sd_progress.current_el;
    result_header.sctlr = setup_sd_progress.sctlr;
    for (unsigned n = 0; n < 4; ++n) result_header.arrivals[n] = a64_boot_arrivals[n];
    result = save_result_header();
    if (result) return -1200 + result;

    uint32_t first = HANDOFF_RESULT_DATA_SECTOR;
    uint32_t word_index = 0;
    for (uint32_t k = 0; k < count; ++k) {
        result_echo[k].address = request->ranges[k].address;
        result_echo[k].words = request->ranges[k].words;
        result_echo[k].first_sector = first;
        first += range_sectors(request->ranges[k].words);
    }
    for (unsigned s = 0; s < HANDOFF_RESULT_DATA_SECTOR - HANDOFF_RESULT_ECHO_SECTOR; ++s) {
        result = card_result_append(&result_file, (const uint8_t *)result_echo + 512u * s, 0, scratch);
        if (result) return -1300 + result;
    }
    result_header.stage = HANDOFF_RESULT_ECHOED;

    /* A range is read only after the previous one is on the card, so a read
     * that hangs leaves every earlier range and its own index in the file. */
    for (uint32_t k = 0; k < count; ++k) {
        const struct setup_sd_handoff_range *range = &request->ranges[k];
        result_header.completed = result_header.current = k;
        result = save_result_header();
        if (result) return -1200 + result;
        uint32_t crc = 0;
        for (uint32_t done = 0; done < range->words;) {
            uint32_t n = range->words - done;
            if (n > 128) n = 128;
            for (uint32_t w = 0; w < 128; ++w) {
                uint32_t value = 0;
                if (w < n) {
                    value = *(volatile uint32_t *)(uintptr_t)(range->address + 4ull * (done + w));
                    record_handoff_value(word_index++, value);
                }
                for (unsigned b = 0; b < 4; ++b) bounce[4 * w + b] = (uint8_t)(value >> (8 * b));
            }
            crc = x70_crc32_update(crc, bounce, 4 * n);
            result = card_result_append(&result_file, bounce, 0, scratch);
            if (result) return -1400 + result;
            done += n;
        }
        result_header.range_crc32[k] = crc;
    }
    result_header.completed = result_header.current = count;
    result_header.stage = HANDOFF_RESULT_DONE;
    result_header.flags = HANDOFF_RESULT_COMPLETE;
    result = save_result_header();
    return result ? -1200 + result : 0;
}

/* Steady green: every range is on the card and was read back. Otherwise the
 * lamp transmits the error and the first 16 words. */
static void finish_handoff_result(void) __attribute__((noreturn));
static void finish_handoff_result(void)
{
    int result = write_handoff_result();
    if (result) {
        setup_sd_progress.error = (uint64_t)(int64_t)result;
        if (result_file.header_written) {
            /* Best effort: a header that still writes also records the error. */
            result_header.error = result;
            (void)save_result_header();
        }
        __asm__ volatile("dsb sy" : : : "memory");
        transmit_handoff_trace(capture_handoff_values());
    }
    xp5_setup_lamp(1, 0);
    for (;;) __asm__ volatile("wfi");
}
#endif

#if XP5_EXTENT_ZERO_RUNS
/* CRC32 (IEEE) of 8-byte words, with the CRC32X instruction when the CPU has
 * it (ID_AA64ISAR0_EL1.CRC32) and the table code otherwise. Reads are 64-bit,
 * which Device memory (the MMU is off) needs aligned. */
static uint32_t crc32_words(uint32_t crc, const volatile uint64_t *words, uint64_t count)
{
    if (!crc_instructions) {
        for (uint64_t n = 0; n < count; ++n) {
            uint64_t word = words[n];
            crc = x70_crc32_update(crc, &word, 8);
        }
        return crc;
    }
    uint32_t value = ~crc;
    for (uint64_t n = 0; n < count; ++n)
        __asm__("crc32x %w0, %w0, %x1" : "+r"(value) : "r"(words[n]));
    return ~value;
}

static uint32_t crc32_zeros(uint32_t crc, uint64_t bytes)
{
    static const uint64_t zero;
    if (!crc_instructions) {
        for (uint64_t n = 0; n < bytes / 8; ++n) crc = x70_crc32_update(crc, &zero, 8);
        return crc;
    }
    uint32_t value = ~crc;
    for (uint64_t n = 0; n < bytes / 8; ++n)
        __asm__("crc32x %w0, %w0, xzr" : "+r"(value));
    return ~value;
}

static int zero_runs_valid(void)
{
    uint64_t count = setup_sd_request.zero_runs, total = setup_sd_request.bytes, end = 4096;
    if (count > SETUP_SD_ZERO_RUNS) return 0;
    for (uint64_t n = 0; n < count; ++n) {
        uint64_t offset = setup_sd_request.zero[n].offset, bytes = setup_sd_request.zero[n].bytes;
        if (!bytes || (offset | bytes) & 511 || offset < end || offset > total
                || bytes > total - offset) return 0;
        end = offset + bytes;
    }
    return 1;
}

/* The MMU stays off, so data accesses are uncached Device accesses, but the
 * instruction cache can run without it: on for the image read, then off and
 * invalidated before stock code runs. */
static uint64_t instruction_cache_on(void)
{
    uint64_t el, sctlr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el == 12) {
        __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
        __asm__ volatile("msr sctlr_el3, %0\n\tisb" : : "r"(sctlr | 1u << 12) : "memory");
    } else if (el == 8) {
        __asm__ volatile("mrs %0, sctlr_el2" : "=r"(sctlr));
        __asm__ volatile("msr sctlr_el2, %0\n\tisb" : : "r"(sctlr | 1u << 12) : "memory");
    } else {
        __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
        __asm__ volatile("msr sctlr_el1, %0\n\tisb" : : "r"(sctlr | 1u << 12) : "memory");
    }
    return sctlr;
}

static void instruction_cache_restore(uint64_t sctlr)
{
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el == 12) __asm__ volatile("msr sctlr_el3, %0" : : "r"(sctlr) : "memory");
    else if (el == 8) __asm__ volatile("msr sctlr_el2, %0" : : "r"(sctlr) : "memory");
    else __asm__ volatile("msr sctlr_el1, %0" : : "r"(sctlr) : "memory");
    __asm__ volatile("isb\n\tic iallu\n\tdsb sy\n\tisb" : : : "memory");
}

/* Up to the SDHCI block count register's limit per command. */
#define IMAGE_READ_SECTORS 0xffffu
struct image_read { uint32_t lba, sectors; uint64_t at; };

/* Reads the pending sectors straight to their physical address. */
static void image_flush(struct image_read *pending)
{
    if (!pending->sectors) return;
    if (read_blocks(0, pending->lba, pending->sectors, (void *)(uintptr_t)pending->at)) fail(-720);
    setup_sd_progress.crc32 = crc32_words((uint32_t)setup_sd_progress.crc32,
        (const volatile uint64_t *)(uintptr_t)pending->at, (uint64_t)pending->sectors * 64);
    setup_sd_progress.loaded = pending->at + (uint64_t)pending->sectors * 512;
    pending->sectors = 0;
}

static void image_zero(uint64_t at, uint64_t bytes)
{
    for (uint64_t to = at; to < at + bytes; to += 16)
        __asm__ volatile("stp xzr, xzr, [%0]" : : "r"(to) : "memory");
    setup_sd_progress.crc32 = crc32_zeros((uint32_t)setup_sd_progress.crc32, bytes);
    setup_sd_progress.loaded = at + bytes;
}

/* Reads the RAM prefix from its first page on, following the file's extents.
 * Contiguous sectors are read in one command straight to their physical
 * address; zero runs are filled instead. */
static void read_image(FIL *input)
{
    const uint64_t total = setup_sd_request.bytes;
    struct image_read pending = {0, 0, 0};
    uint64_t run = 0, runs = setup_sd_request.zero_runs;
    while (f_tell(input) < total) {
        uint64_t start = f_tell(input);
        uint32_t lba, sectors;
        int result = x70_fatfs_next_extent(input, IMAGE_READ_SECTORS, &lba, &sectors);
        if (result) fail(-700 + result);
        if (!sectors) fail(-710);
        uint64_t end = f_tell(input) < total ? f_tell(input) : total;
        for (uint64_t at = start; at < end;) {
            while (run < runs && setup_sd_request.zero[run].offset
                    + setup_sd_request.zero[run].bytes <= at) ++run;
            uint64_t zero = run < runs ? setup_sd_request.zero[run].offset : total;
            if (zero <= at) {
                uint64_t stop = zero + setup_sd_request.zero[run].bytes;
                if (stop > end) stop = end;
                image_flush(&pending);
                image_zero(at, stop - at);
                at = stop;
                continue;
            }
            uint64_t stop = zero < end ? zero : end;
            uint32_t first = lba + (uint32_t)((at - start) / 512);
            uint32_t whole = (uint32_t)((stop - at) / 512);
            if (whole && pending.sectors && pending.lba + pending.sectors == first
                    && pending.at + (uint64_t)pending.sectors * 512 == at
                    && pending.sectors + whole <= IMAGE_READ_SECTORS) {
                pending.sectors += whole;
            } else if (whole) {
                image_flush(&pending);
                pending = (struct image_read){first, whole, at};
            }
            uint64_t tail = (stop - at) % 512;
            if (tail) {
                /* The prefix ends inside this sector. */
                image_flush(&pending);
                if (read_blocks(0, first + whole, 1, scratch)) fail(-720);
                uint64_t to = at + (uint64_t)whole * 512;
                a64_copy_to_physical((uintptr_t)to, scratch, tail);
                setup_sd_progress.crc32 = x70_crc32_update((uint32_t)setup_sd_progress.crc32,
                                                           scratch, (uint32_t)tail);
                setup_sd_progress.loaded = to + tail;
            }
            at = stop;
        }
    }
    image_flush(&pending);
}
#ifdef XP5_SPEED
#include "speed_loader.inc"
#endif
#endif
#endif

void setup_sd_initialize(void)
{
#if XP5_DIAGNOSTIC_TELEMETRY
    if (xp5_setup_diagnostic_enabled()) xp5_setup_lamp(1, 0);
#endif
    setup_sd_progress.magic = (uint64_t)'S' | (uint64_t)'D' << 8 |
                              (uint64_t)'B' << 16 | (uint64_t)'T' << 24;
    setup_sd_progress.stage = 1;
    if (setup_sd_request.abi != XP5_REQUEST_ABI || !setup_sd_request.bytes
            || setup_sd_request.bytes >= (1ull << 30) || setup_sd_request.crc32 > UINT32_MAX
            || !setup_sd_request.startup_ms || setup_sd_request.startup_ms > 1000
            || !setup_sd_request.poll_limit || setup_sd_request.poll_limit > UINT32_MAX
            || setup_sd_secondary_release.targets & ~UINT64_C(0xe)
#if XP5_CARD_BOOT
            || (setup_sd_secondary_release.targets && setup_sd_card_boot.enabled)
#endif
#ifdef XP5_INTERNAL_FLASH
            /* This build has no diagnostic stop or result file and reads every byte. */
#if XP5_HAS_DIAGNOSTIC_STOP
            || setup_sd_request.diagnostic_stop
#endif
#if XP5_HANDOFF_RESULT
            || setup_sd_handoff_ranges.count
#endif
            )
#else
#if XP5_HAS_DIAGNOSTIC_STOP
            || setup_sd_request.diagnostic_stop > 5
#endif
#if XP5_EXTENT_ZERO_RUNS
            || !zero_runs_valid()
#endif
#ifdef XP5_SPEED
            || !speed_valid()
#endif
            )
#endif
        FAIL(-100);
#if XP5_DIAGNOSTIC_TELEMETRY
    if (setup_sd_request.diagnostic_stop >= 4) xp5_setup_lamp(0, 1);
#endif
#ifdef XP5_INTERNAL_FLASH
    if (!internal_flash_valid()) FAIL(-104);
    if (!internal_flash_frames_are_redistributors()) FAIL(-105);
    hold_secondaries();
#elif XP5_CARD_BOOT
    if (setup_sd_card_boot.enabled) {
        if (setup_sd_card_boot.abi != 1 || !setup_sd_card_boot.dma_copy || setup_sd_request.bytes < 16
                || !setup_sd_card_boot.jedec_id || setup_sd_card_boot.jedec_id > 0xffffff
                || setup_sd_card_boot.file_size < setup_sd_request.bytes) FAIL(-103);
        hold_secondaries();
        int result = initialize_card();
        if (result) FAIL(result);
#if XP5_DIAGNOSTIC_TELEMETRY
        if (setup_sd_request.diagnostic_stop == 3 || setup_sd_request.diagnostic_stop == 4) {
            xp5_setup_lamp(0, 1);
            for (;;) __asm__ volatile("wfi");
        }
#endif
    }
#endif
    boot_setup_initialize();
#if XP5_DIAGNOSTIC_TELEMETRY
    if (setup_sd_request.diagnostic_stop >= 4) xp5_setup_lamp(0, 0);
#endif
    setup_sd_progress.stage = 2;
#if XP5_HAS_DIAGNOSTIC_STOP
    if (setup_sd_request.diagnostic_stop == 1) {
        xp5_setup_lamp(0, 1);
        for (;;) __asm__ volatile("wfi");
    }
    if (setup_sd_request.diagnostic_stop == 2 || setup_sd_request.diagnostic_stop == 5)
        xp5_setup_lamp(1, 1);
#endif
    uint64_t el, sctlr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    setup_sd_progress.current_el = el;
    if (el == 12) __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
    else if (el == 8) __asm__ volatile("mrs %0, sctlr_el2" : "=r"(sctlr));
    else if (el == 4) __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    else FAIL(-101);
    setup_sd_progress.sctlr = sctlr;
    /* This first stage uses physical addresses with MMU and caches off. */
    if (sctlr & ((1u << 12) | (1u << 2) | 1u)) FAIL(-102);
    setup_sd_progress.stock_delay_scale = 1000;
#ifdef XP5_INTERNAL_FLASH
    internal_flash_arm();
#endif
    if (LOAD_GATED) {
#ifdef XP5_INTERNAL_FLASH
        uintptr_t zero_gate = (uintptr_t)a64_boot_zero_gate;
        uint32_t gate[4] = {0x5800005e, 0xd61f03c0, (uint32_t)zero_gate, (uint32_t)(zero_gate >> 32)};
        ram0_entry(gate);
        gate_written = 1;
#else
        uint64_t gate[2] = {UINT64_C(0xd61f03c05800005e), (uintptr_t)a64_boot_zero_gate};
        a64_copy_to_physical(0, (const uint8_t *)gate, sizeof(gate));
        __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb" : : : "memory");
#endif
    }
    int result = initialize_card();
    if (result) FAIL(result);
#if XP5_DIAGNOSTIC_TELEMETRY
    if (setup_sd_request.diagnostic_stop == 4) {
        /* The diagnostic proves a FAT mount, then parks before ffboot.bin. */
        xp5_setup_lamp(0, 1);
        for (;;) __asm__ volatile("wfi");
    }
    if (setup_sd_request.diagnostic_stop == 5) xp5_setup_lamp(1, 1);
#endif
    setup_sd_progress.stage = 3;
    setup_sd_progress.stage = 4;
    setup_sd_progress.stage = 5;
    /* Boot firmware is self-contained. The updater's DAT is an independent
     * input and must never supply startup bytes. */
    result = open_boot(&file);
    if (result) FAIL(-600 + result);
    setup_sd_progress.stage = 6;
#if defined(XP5_INTERNAL_FLASH) || !XP5_EXTENT_ZERO_RUNS
    /* This build copies the whole image through the bounce buffer. */
    const uint64_t through_bounce = setup_sd_request.bytes;
#else
    uint64_t isar0;
    __asm__ volatile("mrs %0, id_aa64isar0_el1" : "=r"(isar0));
    crc_instructions = ((isar0 >> 16) & 15) != 0;
    uint64_t sctlr_before = instruction_cache_on();
    /* Only the first page goes through the bounce buffer; read_image reads
     * the rest straight to its address. */
    const uint64_t through_bounce = sizeof(bounce);
#endif
#ifdef XP5_SPEED
    if (setup_sd_speed.flags & SPEED_LZ4) speed_lz4_load(&file);
    else {
#endif
    /* While RAM 0 is gated, the image's first 16 bytes stay aside until it is
     * complete, since physical 0 holds the secondary cores' gate. */
    while (setup_sd_progress.loaded < setup_sd_request.bytes
            && setup_sd_progress.loaded < through_bounce) {
        UINT received = 0;
        UINT wanted = sizeof(bounce);
#if !defined(XP5_INTERNAL_FLASH) && XP5_EXTENT_ZERO_RUNS
        wanted -= (UINT)setup_sd_progress.loaded;
#endif
        result = f_read(&file, bounce, wanted, &received);
        if (result) FAIL(-700 + result);
        if (!received) FAIL(-710);
        if (received > setup_sd_request.bytes-setup_sd_progress.loaded)
            received = setup_sd_request.bytes-setup_sd_progress.loaded;
        setup_sd_progress.crc32 = x70_crc32_update((uint32_t)setup_sd_progress.crc32, bounce, received);
        size_t skip = 0;
#if defined(XP5_INTERNAL_FLASH) || XP5_CARD_BOOT
        if (LOAD_GATED && setup_sd_progress.loaded < sizeof(reset_entry)) {
            skip = sizeof(reset_entry)-setup_sd_progress.loaded;
            if (skip > received) skip = received;
            for (size_t n = 0; n < skip; ++n)
                reset_entry[setup_sd_progress.loaded+n] = bounce[n];
        }
#endif
        a64_copy_to_physical((uintptr_t)setup_sd_progress.loaded+skip, bounce+skip, received-skip);
        setup_sd_progress.loaded += received;
    }
#if !defined(XP5_INTERNAL_FLASH) && XP5_EXTENT_ZERO_RUNS
    read_image(&file);
#endif
#ifdef XP5_SPEED
    }
#endif
    setup_sd_progress.stage = 7;
    if (setup_sd_progress.crc32 != setup_sd_request.crc32) FAIL(-800);
#if defined(XP5_INTERNAL_FLASH) || XP5_CARD_BOOT
    if (LOAD_GATED) {
#ifdef XP5_INTERNAL_FLASH
        uint32_t entry[4] = {le32(reset_entry), le32(reset_entry+4), le32(reset_entry+8),
                             le32(reset_entry+12)};
        ram0_entry(entry);
#else
        a64_copy_to_physical(0, reset_entry, sizeof(reset_entry));
#endif
    }
#endif
#if !defined(XP5_INTERNAL_FLASH) && XP5_EXTENT_ZERO_RUNS
    instruction_cache_restore(sctlr_before);
#endif
    __asm__ volatile("dsb sy\n\tisb" : : : "memory");
    setup_sd_progress.stage = 8;
#if !defined(XP5_INTERNAL_FLASH) && XP5_HANDOFF_RESULT
    if (setup_sd_request.diagnostic_stop == 5 && setup_sd_handoff_ranges.count)
        finish_handoff_result();
#endif
#if XP5_HAS_DIAGNOSTIC_STOP
    if (setup_sd_request.diagnostic_stop == 2 || setup_sd_request.diagnostic_stop == 5) {
        xp5_setup_lamp(0, 1);
        for (;;) __asm__ volatile("wfi");
    }
#endif
    __atomic_store_n(&a64_boot_ready, 1, __ATOMIC_RELEASE);
    release_secondaries();
    __asm__ volatile("sev" : : : "memory");
}
#endif
