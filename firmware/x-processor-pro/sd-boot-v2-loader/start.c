#include "loader.h"
#include "rom_file.h"
#include "fm_boot_patch_resident.h"
#include "loader_bindings.generated.h"
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
#include "shared_loader.h"
typedef const struct v2_body_record *(*v2_identify_fn)(void);
#endif

#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
#include "fm_xpp_loader_stamp.h"
#include "release_card.h"
#include "x70_ota_stage2.h"

/* Declared here, not in the shared fm_boot_patch.h: the deployed loader's
 * boot-file CRC uses the same tables, and the shared header's hash is part of
 * every SD boot v2 patch manifest. */
extern uint32_t fm_boot_patch_crc_bytes(const void *data, uint32_t length);

#ifndef XPP_SD_BOOT_V2_SHARED_LOADER
static const char release_identity[FM_STAGE2_RECORD_FIRMWARE] = V2_FIRMWARE_ID;
#endif
extern unsigned char __ffboot_file_bytes[];

static uint32_t boot_file_crc(uint32_t bytes)
{
    const unsigned char *image;
    /* There is code at the physical zero address. Obtain the pointer at
     * run time so the compiler does not treat it as a C null dereference. */
    __asm__ volatile("mov %0, #0" : "=r"(image));
    return fm_boot_patch_crc_bytes(image, bytes);
}
#endif

extern uint32_t __bss_start, __bss_end;

#define SCTLR_I (1u << 12)

static void invalidate_instruction_side(void)
{
    const uint32_t zero = 0;
    __asm__ volatile("dsb sy\n"
                     "mcr p15, 0, %0, c7, c5, 0\n" /* ICIALLU */
                     "mcr p15, 0, %0, c7, c5, 6\n" /* BPIALL */
                     "dsb sy\n"
                     "isb sy\n" : : "r"(zero) : "memory");
}

static void write_sctlr(uint32_t sctlr)
{
    __asm__ volatile("dsb sy\n"
                     "mcr p15, 0, %0, c1, c0, 0\n"
                     "isb sy\n" : : "r"(sctlr) : "memory");
}

#ifndef XPP_SD_BOOT_V2_SHARED_LOADER
static void clear_staging(uint32_t bytes)
{
    /* Stock unit-5 BSS must hold no file bytes, including dirty cache lines
     * that could be written back after stock clears the same range. */
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
    _Static_assert((V2_STAGING | V2_CAPACITY) % 128u == 0,
                   "release staging must contain whole 128-byte blocks");
    uintptr_t cursor = V2_STAGING;
    uintptr_t end = V2_STAGING + bytes;
    /* The DRAM stack has already been released. Batch four 32-byte stores
     * without changing SCTLR or requiring VFP/NEON to be enabled. */
    __asm__ volatile(
        "mov r0, #0\n"
        "mov r1, #0\n"
        "mov r2, #0\n"
        "mov r3, #0\n"
        "mov r4, #0\n"
        "mov r5, #0\n"
        "mov r6, #0\n"
        "mov r7, #0\n"
        "1: stmia %[cursor]!, {r0-r7}\n"
        "stmia %[cursor]!, {r0-r7}\n"
        "stmia %[cursor]!, {r0-r7}\n"
        "stmia %[cursor]!, {r0-r7}\n"
        "cmp %[cursor], %[end]\n"
        "blo 1b\n"
        : [cursor] "+&r"(cursor)
        : [end] "r"(end)
        : "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "cc", "memory");
    /* Staging includes the release driver's BSS, so maintenance must not
     * call anything that repopulates it. Clean and invalidate the A7's
     * 64-byte data lines, then invalidate the instruction side at handoff. */
    for (uintptr_t line = V2_STAGING; line < end; line += 64u)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
#else
    for (uint32_t *word = (uint32_t *)(uintptr_t)V2_STAGING;
         word < (uint32_t *)(uintptr_t)(V2_STAGING + bytes); ++word)
        *word = 0;
    fm_boot_patch_cache_maintain(V2_STAGING, bytes);
#endif
}

#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
/* Runs after returning to the SRAM stack, outside the staging range. */
__attribute__((used, noinline)) static void clear_release_staging(uint32_t rom_sctlr)
{
    clear_staging(V2_CAPACITY);
    write_sctlr(rom_sctlr);
    invalidate_instruction_side();
}
#endif
#else
static void clear_staging_range(uintptr_t start, uint32_t size)
{
    uintptr_t end = start + size;
    for (uint32_t *word = (uint32_t *)start;
         word < (uint32_t *)end; ++word)
        *word = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t line = start; line < end; line += 64u)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}

#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
__attribute__((used, noinline)) static void clear_release_staging(uint32_t rom_sctlr)
{
    clear_staging_range((uintptr_t)V2_RELEASE_WORKSPACE, V2_RELEASE_WORKSPACE_SIZE);
    write_sctlr(rom_sctlr);
    invalidate_instruction_side();
}
#endif
#endif

/* The ROM's SRAM path uses bounded scratch copies; a DRAM stack would select
 * whole-sector DMA into mount's small local buffers. The release-store path
 * uses the polled driver without calling the ROM file API. */
uint32_t xpp_sd_boot_v2_main(void)
{
    uint32_t *word;
    struct fm_boot_patch_crc crc;
    uint32_t length = 0, apply = 0;
    uint32_t rom_sctlr;
    int32_t status;
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
    const struct v2_body_record *body = 0;
    struct v2_shared_state *state = (struct v2_shared_state *)(uintptr_t)V2_STATE;
    uint8_t *staging = 0;
    uint32_t staging_capacity = 0;
#else
    uint8_t *staging = (uint8_t *)(uintptr_t)V2_STAGING;
#endif
    volatile uint32_t *result = (volatile uint32_t *)(uintptr_t)V2_RESULT;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(rom_sctlr) : : "memory");
    for (word = &__bss_start; word < &__bss_end; ++word)
        *word = 0;
    result[0] = 0x32564653u; /* SFV2, beside the unchanged SFR1 record. */
    result[1] = 0;
    result[2] = 0;
    result[3] = 0;
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
    for (word = (uint32_t *)state; word < (uint32_t *)(state + 1); ++word)
        *word = 0;
    body = ((v2_identify_fn)(uintptr_t)V2_SHARED_IDENTIFY_ADDR)();
    if (body) {
        state->record = (uint32_t)(uintptr_t)body;
        state->hook_payload = body->hook_payload;
        state->hook6_site = body->hook6_site;
        state->hook6_stock_word = body->hook6_stock_word;
        state->hook7_site = body->hook7_site;
        state->hook7_stock_word = body->hook7_stock_word;
        state->hook7_mapper = body->hook7_mapper;
        state->boot_source_flag_addr = body->boot_source_flag_addr;
        state->boot_source_flag_stock_word = body->boot_source_flag_stock_word;
        state->stage2_size = body->stage2_size;
        state->gpio0_value = body->gpio0_value;
        state->gpio5_value = body->gpio5_value;
        staging = (uint8_t *)(uintptr_t)body->staging_addr;
        staging_capacity = body->staging_size;
    }
#endif
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
    volatile struct fm_stage2_boot_record *record =
        (volatile struct fm_stage2_boot_record *)(uintptr_t)V2_RELEASE_RECORD;
    volatile struct fm_xpp_loader_stamp *stamp =
        (volatile struct fm_xpp_loader_stamp *)(uintptr_t)(V2_RELEASE_RECORD + FM_XPP_LOADER_STAMP_OFFSET);
    uint32_t boot_bytes = (uintptr_t)__ffboot_file_bytes;
    struct x70_ota_boot_plan plan = {.gen = -1, .slot = -1};
    const char *release_error = 0;
    fm_stage2_record_clear(record);
    stamp->magic = 0;
    /* This path owns SD0 and calls no Agate file routines. Enable only the
     * instruction cache so the read callback can hash completed DMA blocks
     * without changing the existing DMA/data-cache contract. */
    invalidate_instruction_side();
    write_sctlr(rom_sctlr | SCTLR_I);
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
    if (body)
        status = xpp_release_card_read_patch(
            body->firmware_id, staging, staging_capacity, &length, &plan, &crc,
            body->device_selector);
    else
        status = XPP_ROM_FILE_MISSING;
#else
    status = xpp_release_card_read_patch(V2_FIRMWARE_ID, staging, V2_RELEASE_CAPACITY, &length, &plan, &crc, 0u);
#endif
    if (status != 0 && plan.gen >= 0)
        release_error = "could not read release patch";
    if (status == 0 && plan.gen < 0)
        status = XPP_ROM_FILE_MISSING;
#else
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
    if (body)
        status = xpp_rom_file_read_patch(
            body->device_selector == 1u ? "FMPATCH1.BIN" :
            body->device_selector == 2u ? "FMPATCH2.BIN" : V2_PATCH_NAME,
            staging, staging_capacity, &length);
    else
        status = XPP_ROM_FILE_MISSING;
#else
    status = xpp_rom_file_read_patch(V2_PATCH_NAME, staging, V2_CAPACITY, &length);
#endif
    /* The ROM owns the CPU setup through the last SD read. On Cortex-A7,
     * SCTLR.Z is read-as-one/write-ignored, so only SCTLR.I changes here. */
    invalidate_instruction_side();
    write_sctlr(rom_sctlr | SCTLR_I);
#endif
    if (status == XPP_ROM_FILE_OK) {
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
        status = xpp_rom_file_finish_patch_crc(staging, length, &crc);
#else
        status = xpp_rom_file_validate_patch(staging, length, &crc);
#endif
        if (status != XPP_ROM_FILE_OK) {
            length = 0;
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
            release_error = status == XPP_ROM_FILE_ERROR_CRC ?
                "release patch CRC mismatch" : "invalid release patch file";
#endif
        }
    }
    if (status == XPP_ROM_FILE_OK) {
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
        status = xpp_sd_boot_v2_install_shared(body, staging, length, &crc, &apply);
#else
        status = xpp_sd_boot_v2_install(staging, length, &crc, &apply);
#endif
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
        if (status != XPP_ROM_FILE_OK)
            release_error = "release patch refused by loader";
#endif
    }
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
    if (status == XPP_ROM_FILE_OK) {
        uint32_t boot_crc = boot_file_crc(boot_bytes);
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
        fm_stage2_record_publish(record, body->firmware_id, plan.gen, plan.slot, 0);
#else
        fm_stage2_record_publish(record, release_identity, plan.gen, plan.slot, 0);
#endif
        stamp->bytes = boot_bytes;
        stamp->crc32 = boot_crc;
        stamp->release_check = record->check;
        stamp->check = fm_xpp_loader_stamp_check(boot_bytes, boot_crc, stamp->release_check);
        stamp->magic = FM_XPP_LOADER_STAMP_MAGIC;
    }
    fm_boot_patch_cache_maintain(V2_RELEASE_RECORD, 64u);
#else
#ifndef XPP_SD_BOOT_V2_SHARED_LOADER
    /* Only the file's sectors hold file bytes after a complete, valid read. */
    if (status != XPP_ROM_FILE_MISSING)
        clear_staging(length ? (length + 511u) & ~511u : V2_CAPACITY);
#endif
#endif
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
    if (status != XPP_ROM_FILE_MISSING && body)
        clear_staging_range(body->staging_addr, body->staging_size);
#endif
    result[1] = (uint32_t)status;
    result[2] = apply; /* Publish only after every validation and immediate write. */
    result[3] = length;
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
    xpp_release_card_close(&plan, release_error);
#else
    write_sctlr(rom_sctlr);
    invalidate_instruction_side();
#endif
    return rom_sctlr;
}

#define STRING_VALUE_(x) #x
#define STRING_VALUE(x) STRING_VALUE_(x)
__attribute__((naked, section(".entry"))) void xpp_sd_boot_v2_entry(void)
{
    __asm__ volatile("cpsid if\n"
#ifdef XPP_SD_BOOT_V2_RELEASE_STORE
                     "ldr sp, =" STRING_VALUE(V2_RELEASE_STACK) "\n"
                     "bl xpp_sd_boot_v2_main\n"
                     "ldr sp, =" STRING_VALUE(V2_ROM_STACK) "\n"
                     "bl clear_release_staging\n"
#else
                     "ldr sp, =" STRING_VALUE(V2_ROM_STACK) "\n"
                     "bl xpp_sd_boot_v2_main\n"
#endif
                     "mov r12, #4\n"
                     "bx r12\n");
}
