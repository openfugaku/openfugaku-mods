/* X-H2 5.30: keep FujiMod's RAM config overrides out of the camera's config flash.
 *
 * Several settings change bytes of the RAM config block *(u8 **)0x020c1458 while they
 * are on (FOCUS SEARCH, DV720 BURST, BIF PREDICT, PRE-SHOT ROLL, AUTO ISO MIN SS). Stock
 * saves that block to flash through one routine, 0x0149b480(offset, bytes), which
 * passes block + offset to the flash programmer 0x0149e63c. It is reached from
 * config_save_all 0x0149b4a8 (the whole 0x7e0000 bytes; six callers) and from
 * 0x014ff5f0 (two partial ranges). A save while an override is on would store the
 * override as the camera's own configuration.
 *
 * The guard takes the programmer call at 0x0149b49c: it puts the stock bytes back
 * for the range being saved, runs the stock programmer, then has each owner apply
 * its current setting again. The camera runs on stock values for those keys while
 * the save is in progress.
 * The other callers of 0x0149e63c save 0x29000.. and 0x1c0000.., which hold no
 * override (0x013f0a04, 0x013f0a9c, 0x02d4430c, 0x02de8d34).
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

#define SITE_CFG_SAVE_PROGRAM   0x0149b49cul
#define OLD_CFG_SAVE_PROGRAM    0x94000c68u /* bl 0x0149e63c (flash program) */
#define XH2_FN_FLASH_PROGRAM    0x0149e63cul

/* Stock zero padding 0x031961a8..0x03197000; this slot follows af_tune's 0x031968c0..0x031968ef. */
#define CFG_GUARD_TRAMP_ADDR    0x031968f0ul
#define CFG_GUARD_TRAMP_SIZE    16ul
#define CFG_GUARD_TRAMP_LDR_X16 0x58000050u
#define CFG_GUARD_TRAMP_BR_X16  0xd61f0200u

#define CFG_GUARD_MAX_RANGES    8u

enum {
    CFG_GUARD_TRAMP_WRITTEN = 1,
    CFG_GUARD_TRAMP_NOT_WRITABLE,
    CFG_GUARD_TRAMP_SLOT_NOT_ZERO,
    CFG_GUARD_TRAMP_ALREADY_WRITTEN,
    CFG_GUARD_TRAMP_WRITE_FAILED,
};

/* ---- Exported state (inspectable over USB / tests) ---------------------- */
struct FM_CfgGuard {
    u32 installed;        /* +0x00 */
    u32 ranges;           /* +0x04 */
    u32 protected_bytes;  /* +0x08 */
    u32 rejected;         /* +0x0c: ranges refused because the table was full */
    u32 saves;            /* +0x10: guarded flash program calls */
    u32 bytes_withheld;   /* +0x14: override bytes replaced by stock bytes across all saves */
    FM_FocusPatchResult hook;
    FM_FocusPatchResult trampoline;
};

struct FM_CfgGuard FM_cfgGuard;

static const FM_CfgGuardRange *guardRanges[CFG_GUARD_MAX_RANGES];

/* An owner calls this before it writes an override. Returns 1 when the save hook is in
 * place and `range` is registered with it, and 0 when the override must not be written. */
int FM_CfgGuard_protect(const FM_CfgGuardRange *range)
{
    if (!FM_cfgGuard.installed)
        return 0;
    for (u32 i = 0u; i < FM_cfgGuard.ranges; ++i) {
        if (guardRanges[i] == range)
            return 1;
    }
    if (FM_cfgGuard.ranges >= CFG_GUARD_MAX_RANGES) {
        FM_cfgGuard.rejected++;
        return 0;
    }
    guardRanges[FM_cfgGuard.ranges] = range;
    FM_cfgGuard.protected_bytes += range->count;
    __atomic_store_n(&FM_cfgGuard.ranges, FM_cfgGuard.ranges + 1u, __ATOMIC_RELEASE);
    return 1;
}

static inline u32 range_key(const FM_CfgGuardRange *range, u32 index)
{
    return range->keys ? range->keys[index] : range->base + index;
}

/* Put the stock byte back for every overridden key of `range` in [offset, offset + bytes). */
static u32 withhold(const FM_CfgGuardRange *range, volatile u8 *block, u32 offset, u32 bytes)
{
    u32 withheld = 0u;
    if (!*range->stock_valid)
        return 0u;
    for (u32 i = 0u; i < range->count; ++i) {
        u32 key = range_key(range, i);
        if (key < offset || key - offset >= bytes)
            continue;
        if (block[key] != range->stock[i]) {
            block[key] = range->stock[i];
            withheld++;
        }
    }
    return withheld;
}

int FM_cfgGuardSaveVeneer(const u8 *source, u32 offset, u32 bytes)
{
    typedef int (*program_fn)(const u8 *, u32, u32);
    volatile u8 *block = (volatile u8 *)(uintptr_t)(source - offset);
    u32 count = __atomic_load_n(&FM_cfgGuard.ranges, __ATOMIC_ACQUIRE);
    u32 changed = 0u;
    u32 withheld = 0u;

    for (u32 r = 0u; r < count; ++r) {
        u32 n = withhold(guardRanges[r], block, offset, bytes);
        if (n != 0u)
            changed |= 1u << r;
        withheld += n;
    }
    int result = ((program_fn)XH2_FN_FLASH_PROGRAM)(source, offset, bytes);
    for (u32 r = 0u; r < count; ++r) {
        if ((changed & (1u << r)) != 0u)
            guardRanges[r]->reapply();
    }

    FM_cfgGuard.saves++;
    FM_cfgGuard.bytes_withheld += withheld;
    return result;
}

static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == CFG_GUARD_TRAMP_LDR_X16 && slot[1] == CFG_GUARD_TRAMP_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

void FM_CfgGuard_start(void)
{
    if (FM_cfgGuard.installed)
        return;

    FM_FocusPatchResult *tr = &FM_cfgGuard.trampoline;
    const u64 veneer = (u64)(uintptr_t)&FM_cfgGuardSaveVeneer;
    volatile u32 *slot = (volatile u32 *)CFG_GUARD_TRAMP_ADDR;
    const u64 page = CFG_GUARD_TRAMP_ADDR & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = CFG_GUARD_TRAMP_NOT_WRITABLE;
        return;
    }
    if (trampoline_matches(slot, veneer)) {
        tr->result = CFG_GUARD_TRAMP_ALREADY_WRITTEN;
    } else {
        for (u32 w = 0u; w < 4u; ++w) {
            if (slot[w] != 0u) {
                tr->result = CFG_GUARD_TRAMP_SLOT_NOT_ZERO;
                tr->word = slot[w];
                return;
            }
        }
        slot[0] = CFG_GUARD_TRAMP_LDR_X16;
        slot[1] = CFG_GUARD_TRAMP_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(CFG_GUARD_TRAMP_ADDR, CFG_GUARD_TRAMP_SIZE);
        tr->result = trampoline_matches(slot, veneer) ? CFG_GUARD_TRAMP_WRITTEN
                                                      : CFG_GUARD_TRAMP_WRITE_FAILED;
        if (tr->result != CFG_GUARD_TRAMP_WRITTEN)
            return;
    }

    const FM_FocusPatchHook hook = {
        SITE_CFG_SAVE_PROGRAM,
        CFG_GUARD_TRAMP_ADDR,
        OLD_CFG_SAVE_PROGRAM,
        1u, /* bl */
    };
    FM_FocusPatch_apply(&hook, &FM_cfgGuard.hook);
    if (FM_cfgGuard.hook.result == FM_FOCUS_PATCH_WRITTEN ||
        FM_cfgGuard.hook.result == FM_FOCUS_PATCH_ALREADY_WRITTEN)
        FM_cfgGuard.installed = 1u;
}
