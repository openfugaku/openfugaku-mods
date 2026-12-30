/* X-H2 5.30 DV720 slot-0 live weight swap and pre-committed custom graph runner.
 *
 * Installs three segment-5 late hooks in aiproc_task (trampolines at
 * 0x03196900..0x0319692f, inside stock zero padding 0x031961a8..0x03197000):
 *   0: 0x02ea37f4 (BL  0x05a2f3e4, stock 0x94ae2efc) -> FM_dv720RunHook
 *   1: 0x02ea3b5c (BLR x25,        stock 0xd63f0320) -> FM_dv720SlotInitVeneer
 *   2: 0x02ea3b70 (BL  0x05a2f384, stock 0x94ae2e05) -> FM_dv720LoadWeightsHook
 *
 * Also reserves two segment-5 trampolines (0x03196930, 0x03196940) for on-demand
 * installation of the stock DV720 region-pool release fix (0x05a3e320, 0x05a3e4b8)
 * from inside the owning aiproc task before tearing down slot 0.
 *
 * Starts in mode 0 (pure stock pass-through with CNTVCT_EL0 microsecond timing).
 * Flip FM_dv720Slot0.target_mode over USB to switch live between:
 *   0 = stock Gen-1 slot 0 (0x05c241b0)
 *   1 = Gen-2 weight hot-swap (calls 0x05a2f384 with gen2_weights_addr; 0x05c241b0 on revert)
 *   2 = custom 16-layer RepVGG-ReLU6-416 (1.276 GMACs) pre-committed into 1 DV720 cmdlist
 */

#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* ---- Runtime modes and flags ---- */
#define FM_DV720_MODE_STOCK         0u
#define FM_DV720_MODE_GEN2_SWAP     1u
#define FM_DV720_MODE_CUSTOM_GRAPH  2u

/* Zero the 0xcff30-byte output buffer after timing custom dummy-weight runs so
 * af_detector_decode receives clean FP16 zeros (0 false boxes) during speed benchmarks. */
#define FM_DV720_FLAG_ZERO_OUTPUT   (1u << 0)
/* Reset min/max/total timing accumulators on the next run. */
#define FM_DV720_FLAG_RESET_STATS   (1u << 1)

/* Error codes reported in FM_dv720Slot0.last_error. */
#define FM_DV720_ERR_NONE           0u
#define FM_DV720_ERR_POOL_HOOK      1u
#define FM_DV720_ERR_CUSTOM_INIT    2u
#define FM_DV720_ERR_CUSTOM_WEIGHTS 3u
#define FM_DV720_ERR_CUSTOM_COMMIT  4u
#define FM_DV720_ERR_STOCK_RESTORE  5u
#define FM_DV720_ERR_GEN2_ADDR      6u
#define FM_DV720_ERR_GEN2_UPLOAD    7u
#define FM_DV720_ERR_SD_BUFFER      8u
#define FM_DV720_ERR_SD_OPEN        9u
#define FM_DV720_ERR_SD_READ        10u
#define FM_DV720_ERR_SD_BUSY        11u

/* ---- Stock xh2-530 addresses (verified against segment-5 / segment-6) ---- */
#define STOCK_SLOT0_MODEL           0x03b0e4b8ul
#define STOCK_SLOT0_WEIGHTS         0x05c241b0ul
#define STOCK_SLOT0_WEIGHTS_SIZE    0x002842c0u
#define STOCK_SLOT0_ARENA_SIZE      0x003da460ul
#define STOCK_SLOT0_OUTPUT_BYTES    0x000cff30ul
#define STOCK_SLOT0_OUTPUT_ELEMS    0x00067f98u

/* Stock blocking SD-card file I/O (symbols.tsv: file_open/file_read/file_close). */
#define STOCK_FILE_OPEN             0x0110299cul /* u32 (const char *path, int mode, void *cb, u32 *h) */
#define STOCK_FILE_READ             0x011029dcul /* u32 (void *buf, u32 sz, u32 h, void *cb, u32 *cnt) */
#define STOCK_FILE_CLOSE            0x01102aecul /* u32 (u32 h, void *cb) */

/* On-demand reusable DRAM window for SD-loaded weights (0 bytes claimed in STOCK mode;
 * placed at xh2-card-loader's verified untouched RUN_START 0x22000000..0x23500000 and
 * checked page-by-page before first claim). */
#define SD_WEIGHTS_BUF_ADDR         0x22000000ul
#define SD_WEIGHTS_BUF_BYTES        0x00285000u  /* 645 x 4 KiB pages >= max(0x2842c0, 0x283ec0) */
#define SD_POWER_UP_ZERO_LIMIT      2048u        /* matches xh2_payload.h XH2_POWER_UP_ZERO_BITS */

#define STOCK_FP16NET_INIT_DEFAULTS 0x05a2efd0ul /* void (void *model) */
#define STOCK_FP16NET_RESET         0x05a2f054ul /* void (void *model) */
#define STOCK_FP16NET_RESERVE_LAY   0x05a2f174ul /* void (void *model, int32_t n) */
#define STOCK_FP16NET_RESERVE_OUT   0x05a2f1c4ul /* void (void *model, int32_t n) */
#define STOCK_FP16NET_GET_LAYER     0x05a2f20cul /* void *(void *model, int32_t idx) */
#define STOCK_FP16NET_RESERVE_MEM   0x05a2f248ul /* u8   (void *model, u64 w_sz, u64 a_sz) */
#define STOCK_FP16NET_LOAD_WEIGHTS  0x05a2f384ul /* u8   (void *model, const void *src) */
#define STOCK_FP16NET_RUN           0x05a2f3e4ul /* u8   (void *model) */
#define STOCK_FP16NET_COMMIT        0x05a306a0ul /* u8   (void *model) */
#define STOCK_SLOT0_CTOR            0x05a34088ul /* u8   (void *model) */

#define STOCK_DV_MEM_MAP            0x05a3e380ul /* void *(void *mem) */
#define STOCK_DV_MEM_UNMAP          0x05a3e460ul /* void  (void *mem) */
#define STOCK_DV_MEMSET             0x05a3f250ul /* void *(void *dst, int c, u64 n) */

/* Stock DV720 pool descriptors and pool free. */
#define STOCK_POOL_MAIN             0x0503a708ul
#define STOCK_POOL_CONTROL          0x0503a728ul
#define STOCK_POOL_REGION           0x0503a748ul
#define STOCK_POOL_FREE             0x05a3eaccul

/* Segment-5 hook sites (all verified writable in aiproc_task). */
#define SITE_RUN_CALL               0x02ea37f4ul
#define ORIG_RUN_CALL               0x94ae2efcu /* bl #0x5a2f3e4 */

#define SITE_SLOT_INIT_CALL         0x02ea3b5cul
#define ORIG_SLOT_INIT_CALL         0xd63f0320u /* blr x25 */

#define SITE_LOAD_WEIGHTS_CALL      0x02ea3b70ul
#define ORIG_LOAD_WEIGHTS_CALL      0x94ae2e05u /* bl #0x5a2f384 */

/* Segment-6 pool-release hook sites (patched on aiproc task only). */
#define SITE_POOL_FREE_OBJ          0x05a3e320ul
#define ORIG_POOL_FREE_OBJ          0xa9bf7bfdu /* stp x29, x30, [sp, #-0x10]! */

#define SITE_POOL_FREE_MAP          0x05a3e4b8ul
#define ORIG_POOL_FREE_MAP          0x94000185u /* bl #0x5a3eacc */

/* Trampoline table in stock zero padding 0x031961a8..0x03197000, clear of all
 * other xh2-530 payloads (af-tune ends at 0x031968af). */
#define TRAMPOLINE_BASE             0x03196900ul
#define TRAMPOLINE_SIZE             16ul
#define TRAMPOLINE_LDR_X16_8        0x58000050u
#define TRAMPOLINE_BR_X16           0xd61f0200u
#define HOOK_COUNT                  3u
#define POOL_TRAMPOLINE_OBJ         (TRAMPOLINE_BASE + TRAMPOLINE_SIZE * 3ul)
#define POOL_TRAMPOLINE_MAP         (TRAMPOLINE_BASE + TRAMPOLINE_SIZE * 4ul)

/* ---- Custom 26-op 3-scale RepVGG-FPN-416 detector spec ----
 * Generated from tools/dv720_custom/model.py (REPVGG_FPN_416_OPS):
 * - 22 hardware-native conv layers (RepVGG 3x3 + 1x1 FPN + 3 linear 1x1 heads)
 * - 2 hardware-native 2x nearest upsample layers (pool_enable=4, pool_size=0x0202)
 * - 2 hardware-native FPN eltwise-add layers (output_mode=1, pool_enable=2, pool_avg=0x3c00)
 * - 1 final output alias layer (type 4, 0xcff30 B @ arena+0)
 * Total: 27 FP16Network layers -> 1 pre-committed DV720 command list.
 * Writes directly to stock af_detector_decode (0x03170c4c) head offsets:
 *   S0 (13x13x120) @ arena+0x00000, S1 (26x26x120) @ arena+0x09e70, S2 (52x52x120) @ arena+0x31830.
 * Total packed FP16 WHC8 weights: 0x283ec0 (2,637,504 B <= stock 0x2842c0).
 * Compute: 1.336 GMACs (~4.4 ms / ~226 FPS projected on X-H2 DV720). */
#define CUSTOM_FPN_HW_OPS           26u
#define CUSTOM_FPN_TOTAL_LAY        (CUSTOM_FPN_HW_OPS + 1u)
#define CUSTOM_FPN_WEIGHTS_SZ       0x00283ec0ul
#define CUSTOM_ARENA_SIZE           STOCK_SLOT0_ARENA_SIZE

typedef struct {
    u16 w, h, c_in;
    u16 ow, oh, c_out;
    u16 conv_enable;
    u16 p;
    u16 conv_stride;
    u32 conv_pad;
    u16 output_mode;
    u16 pool_enable;
    u16 pool_avg;
    u16 pool_size;
    u16 actfunc;
    u32 in_offs;
    u32 eltwise_offs;
    u32 out_offs;
    u32 weight_offs;
} CustomDvOp;

static const CustomDvOp CUSTOM_FPN_OPS[CUSTOM_FPN_HW_OPS] = {
    /*  0 s1_0       */ {416, 416,   3, 208, 208,  24, 1u, 3u, 0x0202u, 0x00010001u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x000000u, 0x000000u, 0x100000u, 0x000000u},
    /*  1 s2_0       */ {208, 208,  24, 104, 104,  48, 1u, 3u, 0x0202u, 0x00010001u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x000000u, 0x000db0u},
    /*  2 s2_1       */ {104, 104,  48, 104, 104,  48, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x000000u, 0x000000u, 0x100000u, 0x005f10u},
    /*  3 s3_0       */ {104, 104,  48,  52,  52,  80, 1u, 3u, 0x0202u, 0x00010001u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x000000u, 0x010170u},
    /*  4 s3_1       */ { 52,  52,  80,  52,  52,  80, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x000000u, 0x000000u, 0x100000u, 0x021010u},
    /*  5 s3_2       */ { 52,  52,  80,  52,  52,  80, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x200000u, 0x03d2b0u},
    /*  6 s4_0       */ { 52,  52,  80,  26,  26, 112, 1u, 3u, 0x0202u, 0x00010001u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x200000u, 0x000000u, 0x100000u, 0x059550u},
    /*  7 s4_1       */ { 26,  26, 112,  26,  26, 112, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x180000u, 0x080c30u},
    /*  8 s4_2       */ { 26,  26, 112,  26,  26, 112, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x180000u, 0x000000u, 0x100000u, 0x0b7f10u},
    /*  9 s4_3       */ { 26,  26, 112,  26,  26, 112, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x270000u, 0x0ef1f0u},
    /* 10 s5_0       */ { 26,  26, 112,  13,  13, 160, 1u, 3u, 0x0202u, 0x00010001u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x270000u, 0x000000u, 0x100000u, 0x1264d0u},
    /* 11 s5_1       */ { 13,  13, 160,  13,  13, 160, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x2a0000u, 0x175210u},
    /* 12 h0_neck    */ { 13,  13, 160,  13,  13,  96, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x2a0000u, 0x000000u, 0x100000u, 0x1e5b50u},
    /* 13 h0_out     */ { 13,  13,  96,  13,  13, 120, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 0u, 0x100000u, 0x000000u, 0x000000u, 0x229410u},
    /* 14 fpn5_lat   */ { 13,  13, 160,  13,  13,  80, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x2a0000u, 0x000000u, 0x100000u, 0x231c00u},
    /* 15 fpn5_up    */ { 13,  13,  80,  26,  26,  80, 0u, 1u, 0x0101u, 0x00000000u, 0u, 4u, 0x0000u, 0x0202u, 0u, 0x100000u, 0x000000u, 0x180000u, 0x23a3a0u},
    /* 16 fpn4_lat   */ { 26,  26, 112,  26,  26,  80, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x270000u, 0x000000u, 0x100000u, 0x23a3a0u},
    /* 17 fpn4_add   */ { 26,  26,  80,  26,  26,  80, 0u, 1u, 0x0101u, 0x00000000u, 1u, 2u, 0x3c00u, 0x0101u, 0u, 0x100000u, 0x180000u, 0x270000u, 0x23fe40u},
    /* 18 h1_neck    */ { 26,  26,  80,  26,  26,  80, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x270000u, 0x000000u, 0x100000u, 0x23fe40u},
    /* 19 h1_out     */ { 26,  26,  80,  26,  26, 120, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 0u, 0x100000u, 0x000000u, 0x009e70u, 0x25c0e0u},
    /* 20 fpn4_down  */ { 26,  26,  80,  26,  26,  64, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x2a0000u, 0x2648d0u},
    /* 21 fpn4_up    */ { 26,  26,  64,  52,  52,  64, 0u, 1u, 0x0101u, 0x00000000u, 0u, 4u, 0x0000u, 0x0202u, 0u, 0x2a0000u, 0x000000u, 0x180000u, 0x269150u},
    /* 22 fpn3_lat   */ { 52,  52,  80,  52,  52,  64, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x200000u, 0x000000u, 0x2c0000u, 0x269150u},
    /* 23 fpn3_add   */ { 52,  52,  64,  52,  52,  64, 0u, 1u, 0x0101u, 0x00000000u, 1u, 2u, 0x3c00u, 0x0101u, 0u, 0x2c0000u, 0x180000u, 0x100000u, 0x26d9d0u},
    /* 24 h2_neck    */ { 52,  52,  64,  52,  52,  64, 1u, 3u, 0x0101u, 0x01010101u, 0u, 0u, 0x0000u, 0x0000u, 6u, 0x100000u, 0x000000u, 0x2c0000u, 0x26d9d0u},
    /* 25 h2_out     */ { 52,  52,  64,  52,  52, 120, 1u, 1u, 0x0101u, 0x00000000u, 0u, 0u, 0x0000u, 0x0000u, 0u, 0x2c0000u, 0x000000u, 0x031830u, 0x27fa50u},
};

/* ---- Live control & telemetry block (inspected / written over USB) ---- */
typedef struct {
    u32 magic;               /* +0x00: 'DV0S' (0x53305644) */
    u32 version;             /* +0x04: 1 */
    u32 installed_mask;      /* +0x08: bitmask of installed segment-5 hooks (0x7) */
    u32 target_mode;         /* +0x0c: host-controlled (0=stock, 1=gen2, 2=custom) */
    u32 active_mode;         /* +0x10: currently active mode on slot 0 */
    u32 flags;               /* +0x14: FM_DV720_FLAG_* */
    u64 gen2_weights_addr;   /* +0x18: RAM address of uploaded 0x2842c0 Gen-2 weights */
    u64 custom_weights_addr; /* +0x20: optional RAM address of 0x280590 custom weights (0=zero-fill) */

    u32 frames;              /* +0x28: total slot-0 run calls timed */
    u32 ok_count;            /* +0x2c: slot-0 runs returning nonzero */
    u32 fail_count;          /* +0x30: slot-0 runs returning zero */
    u32 last_us;             /* +0x34: last slot-0 run duration in microseconds */
    u32 min_us;              /* +0x38: minimum slot-0 run duration in microseconds */
    u32 max_us;              /* +0x3c: maximum slot-0 run duration in microseconds */
    u64 total_us;            /* +0x40: sum of slot-0 run durations in microseconds */

    u32 mode_switches;       /* +0x48: completed mode transitions */
    u32 pool_hooks_ready;    /* +0x4c: 1 once 0x05a3e320/0x05a3e4b8 patched on aiproc */
    u32 last_error;          /* +0x50: FM_DV720_ERR_* */
    u32 last_layers;         /* +0x54: slot0->num_layers observed */
    u32 last_cmdlists;       /* +0x58: slot0->cmdlist_count observed (1 for custom, 3 for stock) */
    u32 last_conv_us;        /* +0x5c: slot0->conv_us (+0x74) reported by DV720 driver */
    u64 last_arena_map;      /* +0x60: slot0->arena_map (+0x60) */
    u64 last_weights_size;   /* +0x68: slot0->weights_size (+0x90) */
    u64 last_arena_size;     /* +0x70: slot0->arena_size (+0x98) */
    u64 cntfrq_hz;           /* +0x78: CNTFRQ_EL0 observed */

    FM_FocusPatchResult hook_results[HOOK_COUNT];  /* +0x80: 3 * 16 = 0x30 */
    FM_FocusPatchResult tramp_results[HOOK_COUNT]; /* +0xb0: 3 * 16 = 0x30 */
    FM_FocusPatchResult pool_results[2];           /* +0xe0: 2 * 16 = 0x20 */
} FmDv720Slot0State; /* total 0x100 bytes */

_Static_assert(sizeof(FmDv720Slot0State) == 0x100u, "FmDv720Slot0State layout");

volatile FmDv720Slot0State FM_dv720Slot0;

/* ---- Function pointer types ---- */
typedef void  (*FnVoidModel)(void *);
typedef void  (*FnReserveCount)(void *, int32_t);
typedef void *(*FnGetLayer)(void *, int32_t);
typedef u8    (*FnReserveMem)(void *, u64, u64);
typedef u8    (*FnLoadWeights)(void *, const void *);
typedef u8    (*FnModelU8)(void *);
typedef void *(*FnDvMap)(void *);
typedef void  (*FnDvUnmap)(void *);
typedef void *(*FnDvMemset)(void *, int, u64);

/* ---- Hardware timer helpers (noinline so AArch64DriverHarness can supply advancing ticks) ---- */
__attribute__((noinline)) u64 FM_dv720ReadCounter(void)
{
    u64 v;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v) :: "memory");
    return v;
}

__attribute__((noinline)) u64 FM_dv720ReadFreq(void)
{
    u64 v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v) :: "memory");
    return v;
}

/* ---- Trampoline writer (matches xh2-af-tune / patching contract) ---- */
static int write_trampoline(u64 address, u64 target, FM_FocusPatchResult *out)
{
    const u64 page = address & ~4095ul;
    volatile u32 *const words = (volatile u32 *)(uintptr_t)address;
    volatile u64 *const dest = (volatile u64 *)(uintptr_t)(address + 8ul);

    out->word = 0u;
    out->par = FM_FocusPatch_translate(page);
    if ((out->par & 1ul) != 0ul || (out->par & 0x0000fffffffff000ul) != page) {
        out->result = FM_FOCUS_PATCH_NOT_WRITABLE;
        return 0;
    }
    out->word = words[0];
    if (words[0] == TRAMPOLINE_LDR_X16_8 && words[1] == TRAMPOLINE_BR_X16 && *dest == target) {
        out->result = FM_FOCUS_PATCH_ALREADY_WRITTEN;
        return 1;
    }
    if (words[0] != 0u || words[1] != 0u || *dest != 0ul) {
        out->result = FM_FOCUS_PATCH_UNEXPECTED_WORD;
        return 0;
    }
    words[0] = TRAMPOLINE_LDR_X16_8;
    words[1] = TRAMPOLINE_BR_X16;
    *dest = target;
    FM_FocusPatch_syncCode(address, TRAMPOLINE_SIZE);
    out->word = words[0];
    if (words[0] != TRAMPOLINE_LDR_X16_8 || words[1] != TRAMPOLINE_BR_X16 || *dest != target) {
        out->result = FM_FOCUS_PATCH_WRITE_FAILED;
        return 0;
    }
    out->result = FM_FOCUS_PATCH_WRITTEN;
    return 1;
}

/* ---- DV720 region-pool release fix (installed on aiproc task only) ---- */
typedef struct {
    u64 base;
    u64 size;
} DvPoolRange;

static int pool_contains(const volatile DvPoolRange *pool, uintptr_t addr)
{
    const u64 base = pool->base;
    const u64 size = pool->size;
    return base != 0ul && size != 0ul && size <= UINT64_MAX - base &&
           addr >= base && (addr - base) < size;
}

static const volatile DvPoolRange *pool_owner(const volatile DvPoolRange *fallback, void *ptr)
{
    const uintptr_t addr = (uintptr_t)ptr;
    const volatile DvPoolRange *const main_p = (const volatile DvPoolRange *)(uintptr_t)STOCK_POOL_MAIN;
    const volatile DvPoolRange *const ctrl_p = (const volatile DvPoolRange *)(uintptr_t)STOCK_POOL_CONTROL;
    const volatile DvPoolRange *const reg_p  = (const volatile DvPoolRange *)(uintptr_t)STOCK_POOL_REGION;
    if (pool_contains(main_p, addr)) return main_p;
    if (pool_contains(ctrl_p, addr)) return ctrl_p;
    if (pool_contains(reg_p, addr))  return reg_p;
    return fallback;
}

static void FM_dv720PoolFreeObject(void *ptr)
{
    void (*stock_free)(const volatile DvPoolRange *, void *) =
        (void (*)(const volatile DvPoolRange *, void *))(uintptr_t)STOCK_POOL_FREE;
    stock_free(pool_owner((const volatile DvPoolRange *)(uintptr_t)STOCK_POOL_CONTROL, ptr), ptr);
}

static void FM_dv720PoolFreeMapping(const volatile DvPoolRange *requested, void *ptr)
{
    void (*stock_free)(const volatile DvPoolRange *, void *) =
        (void (*)(const volatile DvPoolRange *, void *))(uintptr_t)STOCK_POOL_FREE;
    stock_free(pool_owner(requested, ptr), ptr);
}

/* Must run from aiproc task where segment 6 (0x05a3e320/0x05a3e4b8) is writable.
 * Uses segment-5 trampolines (40.6 MB away, inside AArch64 +/-128 MB branch range)
 * so payloads loaded at 0x20f00000 via xh2_reload can patch segment 6 safely. */
static int ensure_pool_release_hooks(void)
{
    FM_FocusPatchResult tramp_res;
    FM_FocusPatchHook h0 = {SITE_POOL_FREE_OBJ, POOL_TRAMPOLINE_OBJ, ORIG_POOL_FREE_OBJ, 0};
    FM_FocusPatchHook h1 = {SITE_POOL_FREE_MAP, POOL_TRAMPOLINE_MAP, ORIG_POOL_FREE_MAP, 1};
    FM_FocusPatchResult r0, r1;

    if (FM_dv720Slot0.pool_hooks_ready)
        return 1;
    if (!write_trampoline(POOL_TRAMPOLINE_OBJ, (u64)(uintptr_t)&FM_dv720PoolFreeObject, &tramp_res))
        return 0;
    if (!write_trampoline(POOL_TRAMPOLINE_MAP, (u64)(uintptr_t)&FM_dv720PoolFreeMapping, &tramp_res))
        return 0;

    FM_FocusPatch_apply(&h0, &r0);
    FM_FocusPatch_apply(&h1, &r1);
    FM_dv720Slot0.pool_results[0] = r0;
    FM_dv720Slot0.pool_results[1] = r1;

    if ((r0.result == FM_FOCUS_PATCH_WRITTEN || r0.result == FM_FOCUS_PATCH_ALREADY_WRITTEN) &&
        (r1.result == FM_FOCUS_PATCH_WRITTEN || r1.result == FM_FOCUS_PATCH_ALREADY_WRITTEN)) {
        FM_dv720Slot0.pool_hooks_ready = 1u;
        return 1;
    }
    return 0;
}

/* ---- Custom 26-op RepVGG-FPN-416 FP16Network builder ---- */
static void fill_dv_op_layer(u8 *model, u8 *layer, const CustomDvOp *s, u32 idx)
{
    u8 *const v0 = layer + 0x28u;
    const u64 weights_mem = *(const u64 *)(const void *)(model + 0x48u);
    const u64 arena_mem   = *(const u64 *)(const void *)(model + 0x50u);
    const u64 out_bytes   = (u64)s->ow * (u64)s->oh * (u64)s->c_out * 2ul;

    /* Layer header + conv_v1 wrapper header (matches stock L0/L49/L50 exactly). */
    *(u32 *)(void *)(layer + 0x00u) = 1u;       /* layer_type = CONV/DV */
    *(u32 *)(void *)(layer + 0x08u) = 0x768u;   /* conv_v1 size */
    *(u8  *)(void *)(layer + 0x0cu) = 1u;       /* device_type = DMP_DV_DEV_CONV */
    *(u8  *)(void *)(layer + 0x0du) = 1u;       /* version = 1 */

    /* Embedded dmp_dv_cmdraw_conv_v0 at layer + 0x28. */
    *(u32 *)(void *)(v0 + 0x00u) = 0x748u;      /* conv_v0 size */
    *(u8  *)(void *)(v0 + 0x04u) = 1u;          /* device_type = CONV */
    *(u8  *)(void *)(v0 + 0x05u) = 0u;          /* version = 0 */
    *(u64 *)(void *)(v0 + 0x08u) = arena_mem;   /* input_buf.mem */
    *(u64 *)(void *)(v0 + 0x10u) = (u64)s->in_offs;
    *(u64 *)(void *)(v0 + 0x18u) = arena_mem;   /* output_buf.mem */
    *(u64 *)(void *)(v0 + 0x20u) = (u64)s->out_offs;
    *(u64 *)(void *)(v0 + 0x28u) = (s->output_mode != 0u) ? arena_mem : 0ul;
    *(u64 *)(void *)(v0 + 0x30u) = (s->output_mode != 0u) ? (u64)s->eltwise_offs : 0ul;
    *(u32 *)(void *)(v0 + 0x38u) = 1u;          /* topo = 1 (EXTMEM) */
    *(u16 *)(void *)(v0 + 0x3cu) = s->w;
    *(u16 *)(void *)(v0 + 0x3eu) = s->h;
    *(u16 *)(void *)(v0 + 0x40u) = 1u;          /* z = 1 */
    *(u16 *)(void *)(v0 + 0x42u) = s->c_in;
    *(u16 *)(void *)(v0 + 0x44u) = 0x8000u;     /* stock transweight WHC8 mode */
    *(u16 *)(void *)(v0 + 0x46u) = s->output_mode;

    /* run[0] at v0 + 0x48. */
    *(u64 *)(void *)(v0 + 0x48u) = weights_mem;
    *(u64 *)(void *)(v0 + 0x50u) = (u64)s->weight_offs;
    *(u32 *)(void *)(v0 + 0x58u) = s->conv_pad;
    *(u32 *)(void *)(v0 + 0x5cu) = 0u;          /* pool_pad */
    *(u16 *)(void *)(v0 + 0x60u) = s->c_out;    /* m */
    *(u16 *)(void *)(v0 + 0x62u) = s->conv_enable;
    *(u16 *)(void *)(v0 + 0x64u) = s->p;        /* stock square encoding: 1 or 3 */
    *(u16 *)(void *)(v0 + 0x66u) = 1u;          /* pz = 1 */
    *(u16 *)(void *)(v0 + 0x68u) = s->conv_stride;
    *(u16 *)(void *)(v0 + 0x6au) = 0u;          /* conv_dilation = 0 */
    *(u16 *)(void *)(v0 + 0x6cu) = (s->conv_enable != 0u) ? 1u : 0u; /* weight_fmt: FP16 or none */
    *(u16 *)(void *)(v0 + 0x6eu) = s->pool_enable;
    *(u16 *)(void *)(v0 + 0x70u) = s->pool_avg;
    *(u16 *)(void *)(v0 + 0x72u) = s->pool_size;
    *(u16 *)(void *)(v0 + 0x74u) = 0x0101u;     /* pool_stride = unit */
    *(u16 *)(void *)(v0 + 0x76u) = s->actfunc;  /* 6 = ReLU6, 0 = None */
    *(u16 *)(void *)(v0 + 0x78u) = 0u;          /* actfunc_param */
    *(u16 *)(void *)(v0 + 0x7au) = 0u;          /* rectifi_en */

    /* LayerDesc metadata tail (+0x770..+0x7b2). */
    *(u64 *)(void *)(layer + 0x770u) = (u64)s->in_offs;
    *(u64 *)(void *)(layer + 0x778u) = (u64)s->out_offs;
    *(u64 *)(void *)(layer + 0x780u) = out_bytes;
    *(u32 *)(void *)(layer + 0x788u) = (u32)s->w;
    *(u32 *)(void *)(layer + 0x78cu) = (u32)s->h;
    *(u32 *)(void *)(layer + 0x790u) = (u32)s->c_in;
    *(u32 *)(void *)(layer + 0x794u) = 3u;
    *(u32 *)(void *)(layer + 0x798u) = (u32)s->ow;
    *(u32 *)(void *)(layer + 0x79cu) = (u32)s->oh;
    *(u32 *)(void *)(layer + 0x7a0u) = (u32)s->c_out;
    *(u32 *)(void *)(layer + 0x7a4u) = 3u;
    *(u8  *)(void *)(layer + 0x7b0u) = 0u;
    *(u8  *)(void *)(layer + 0x7b1u) = 0u;
    *(u8  *)(void *)(layer + 0x7b2u) = (idx > 0u) ? 1u : 0u;
}

/* Drop-in replacement for stock slot-0 constructor 0x05a34088. */
u8 FM_dv720BuildCustomGraph(void *model_void)
{
    u8 *const model = (u8 *)model_void;
    FnVoidModel init_defaults = (FnVoidModel)(uintptr_t)STOCK_FP16NET_INIT_DEFAULTS;
    FnReserveMem reserve_mem  = (FnReserveMem)(uintptr_t)STOCK_FP16NET_RESERVE_MEM;
    FnReserveCount res_layers = (FnReserveCount)(uintptr_t)STOCK_FP16NET_RESERVE_LAY;
    FnReserveCount res_outs   = (FnReserveCount)(uintptr_t)STOCK_FP16NET_RESERVE_OUT;
    FnGetLayer get_layer      = (FnGetLayer)(uintptr_t)STOCK_FP16NET_GET_LAYER;
    u8 *out_layer;
    u8 **outputs;

    init_defaults(model);
    model[0] = 1u; /* is_hw_layout */
    if ((reserve_mem(model, CUSTOM_FPN_WEIGHTS_SZ, CUSTOM_ARENA_SIZE) & 0xffu) == 0u)
        return 0u;

    res_layers(model, (int32_t)CUSTOM_FPN_TOTAL_LAY);
    res_outs(model, 1);

    for (u32 i = 0u; i < CUSTOM_FPN_HW_OPS; ++i) {
        u8 *layer = (u8 *)get_layer(model, (int32_t)i);
        fill_dv_op_layer(model, layer, &CUSTOM_FPN_OPS[i], i);
    }

    /* Final layer: type=4 output alias matching stock 0x05a37274 (0xcff30 bytes @ arena+0). */
    out_layer = (u8 *)get_layer(model, (int32_t)CUSTOM_FPN_HW_OPS);
    *(u32 *)(void *)(out_layer + 0x000u) = 4u;
    *(u64 *)(void *)(out_layer + 0x770u) = 0ul;
    *(u64 *)(void *)(out_layer + 0x778u) = 0ul;
    *(u64 *)(void *)(out_layer + 0x780u) = STOCK_SLOT0_OUTPUT_BYTES;
    *(u32 *)(void *)(out_layer + 0x788u) = STOCK_SLOT0_OUTPUT_ELEMS;
    *(u32 *)(void *)(out_layer + 0x794u) = 1u;
    *(u32 *)(void *)(out_layer + 0x798u) = STOCK_SLOT0_OUTPUT_ELEMS;
    *(u32 *)(void *)(out_layer + 0x7a4u) = 1u;
    *(u8  *)(void *)(out_layer + 0x7b0u) = 1u; /* is_output = 1 */
    *(u8  *)(void *)(out_layer + 0x7b1u) = 0u;
    *(u8  *)(void *)(out_layer + 0x7b2u) = 0u;

    outputs = *(u8 ***)(void *)(model + 0x18u);
    outputs[0] = out_layer;
    return 1u;
}

static u8 load_custom_weights(void *model_void)
{
    u8 *const model = (u8 *)model_void;
    const u64 custom_src = FM_dv720Slot0.custom_weights_addr;
    if (custom_src != 0ul) {
        FnLoadWeights stock_load = (FnLoadWeights)(uintptr_t)STOCK_FP16NET_LOAD_WEIGHTS;
        return stock_load(model, (const void *)(uintptr_t)custom_src);
    }
    /* Zero-fill weights_mem in place so the 60 Hz benchmark runs with no upload. */
    void *w_mem = *(void **)(void *)(model + 0x48u);
    u64 w_sz = *(const u64 *)(const void *)(model + 0x90u);
    FnDvMap dv_map = (FnDvMap)(uintptr_t)STOCK_DV_MEM_MAP;
    FnDvUnmap dv_unmap = (FnDvUnmap)(uintptr_t)STOCK_DV_MEM_UNMAP;
    FnDvMemset dv_memset = (FnDvMemset)(uintptr_t)STOCK_DV_MEMSET;
    void *va;

    if (w_mem == 0)
        return 0u;
    va = dv_map(w_mem);
    if (va == 0)
        return 0u;
    dv_memset(va, 0, w_sz);
    dv_unmap(w_mem);
    model[0x870u] = 1u; /* weights_loaded */
    return 1u;
}

static void reset_timing_stats(void)
{
    FM_dv720Slot0.frames = 0u;
    FM_dv720Slot0.ok_count = 0u;
    FM_dv720Slot0.fail_count = 0u;
    FM_dv720Slot0.last_us = 0u;
    FM_dv720Slot0.min_us = 0xffffffffu;
    FM_dv720Slot0.max_us = 0u;
    FM_dv720Slot0.total_us = 0ul;
}

static void reset_slot0_clean(void *slot0)
{
    FnVoidModel reset_fn = (FnVoidModel)(uintptr_t)STOCK_FP16NET_RESET;
    u8 *const m = (u8 *)slot0;

    reset_fn(slot0);
    /* Stock FP16Network::Reset (0x05a2f054) frees layers/outputs/cmdlists but
     * omits zeroing +0x10, +0x18, +0x58, +0x68, +0x70, +0x870 (at boot,
     * aiproc_slot_init at 0x02ea3b40 ran memset(slot0, 0, sizeof) beforehand).
     * Without zeroing +0x70, Commit (0x05a3035c: cbz [x0+0x70]) returns 0
     * immediately, and any subsequent Reset double-frees +0x68. */
    *(u64 *)(void *)(m + 0x10u) = 0ul;
    *(u64 *)(void *)(m + 0x18u) = 0ul;
    *(u64 *)(void *)(m + 0x58u) = 0ul;
    *(u64 *)(void *)(m + 0x68u) = 0ul;
    *(u32 *)(void *)(m + 0x70u) = 0u;
    m[0x870u] = 0u;
}

/* Live slot-0 mode transition executed exclusively on the owning aiproc task. */
static void apply_mode_transition(void *slot0)
{
    const u32 want = __atomic_load_n(&FM_dv720Slot0.target_mode, __ATOMIC_ACQUIRE);
    const u32 cur  = __atomic_load_n(&FM_dv720Slot0.active_mode, __ATOMIC_RELAXED);
    FnModelU8 stock_ctor      = (FnModelU8)(uintptr_t)STOCK_SLOT0_CTOR;
    FnLoadWeights stock_load  = (FnLoadWeights)(uintptr_t)STOCK_FP16NET_LOAD_WEIGHTS;
    FnModelU8 stock_commit    = (FnModelU8)(uintptr_t)STOCK_FP16NET_COMMIT;

    if (want == cur)
        return;

    /* Fast path: live Gen-1 <-> Gen-2 weight hot-swap without tearing down slot 0. */
    if ((cur == FM_DV720_MODE_STOCK && want == FM_DV720_MODE_GEN2_SWAP) ||
        (cur == FM_DV720_MODE_GEN2_SWAP && want == FM_DV720_MODE_STOCK)) {
        const u64 src = (want == FM_DV720_MODE_GEN2_SWAP)
                            ? FM_dv720Slot0.gen2_weights_addr
                            : STOCK_SLOT0_WEIGHTS;
        if (src == 0ul) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_GEN2_ADDR;
            return;
        }
        if ((stock_load(slot0, (const void *)(uintptr_t)src) & 0xffu) == 0u) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_GEN2_UPLOAD;
            return;
        }
        __atomic_store_n(&FM_dv720Slot0.active_mode, want, __ATOMIC_RELEASE);
        FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
        FM_dv720Slot0.mode_switches += 1u;
        reset_timing_stats();
        return;
    }

    /* Structural transition (entering or leaving CUSTOM_GRAPH): must repair
     * region-pool release hooks on aiproc BEFORE calling 0x05a2f054(slot0). */
    if (!ensure_pool_release_hooks()) {
        FM_dv720Slot0.last_error = FM_DV720_ERR_POOL_HOOK;
        return;
    }

    if (want == FM_DV720_MODE_CUSTOM_GRAPH) {
        reset_slot0_clean(slot0);
        if ((FM_dv720BuildCustomGraph(slot0) & 0xffu) == 0u) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_CUSTOM_INIT;
            goto restore_stock;
        }
        if ((load_custom_weights(slot0) & 0xffu) == 0u) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_CUSTOM_WEIGHTS;
            goto restore_stock;
        }
        if ((stock_commit(slot0) & 0xffu) == 0u) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_CUSTOM_COMMIT;
            goto restore_stock;
        }
        __atomic_store_n(&FM_dv720Slot0.active_mode, FM_DV720_MODE_CUSTOM_GRAPH, __ATOMIC_RELEASE);
        FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
        FM_dv720Slot0.mode_switches += 1u;
        reset_timing_stats();
        return;
    }

restore_stock:
    /* Restore stock slot 0 (with Gen-2 weights if requested and present). */
    reset_slot0_clean(slot0);
    {
        const u64 src = (want == FM_DV720_MODE_GEN2_SWAP && FM_dv720Slot0.gen2_weights_addr != 0ul)
                            ? FM_dv720Slot0.gen2_weights_addr
                            : STOCK_SLOT0_WEIGHTS;
        if ((stock_ctor(slot0) & 0xffu) != 0u &&
            (stock_load(slot0, (const void *)(uintptr_t)src) & 0xffu) != 0u &&
            (stock_commit(slot0) & 0xffu) != 0u) {
            const u32 restored =
                (src == STOCK_SLOT0_WEIGHTS) ? FM_DV720_MODE_STOCK : FM_DV720_MODE_GEN2_SWAP;
            __atomic_store_n(&FM_dv720Slot0.active_mode, restored, __ATOMIC_RELEASE);
            if (want != FM_DV720_MODE_CUSTOM_GRAPH)
                FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
            FM_dv720Slot0.mode_switches += 1u;
            reset_timing_stats();
        } else {
            FM_dv720Slot0.last_error = FM_DV720_ERR_STOCK_RESTORE;
        }
    }
}

/* ---- Hook 0: aiproc_run_model BL 0x05a2f3e4 (0x02ea37f4) ---- */
u8 FM_dv720RunHook(void *model)
{
    FnModelU8 stock_run = (FnModelU8)(uintptr_t)STOCK_FP16NET_RUN;
    u64 t0, t1, freq, dt_us;
    u8 rc;

    if ((uintptr_t)model != STOCK_SLOT0_MODEL)
        return stock_run(model);

    if (FM_dv720Slot0.flags & FM_DV720_FLAG_RESET_STATS) {
        FM_dv720Slot0.flags &= ~FM_DV720_FLAG_RESET_STATS;
        reset_timing_stats();
    }

    if (__atomic_load_n(&FM_dv720Slot0.target_mode, __ATOMIC_ACQUIRE) !=
        __atomic_load_n(&FM_dv720Slot0.active_mode, __ATOMIC_RELAXED))
        apply_mode_transition(model);

    {
        const u8 *const m = (const u8 *)model;
        if (FM_dv720Slot0.last_error == FM_DV720_ERR_STOCK_RESTORE &&
            (*(const u64 *)(const void *)(m + 0x18u) == 0ul ||
             *(const u64 *)(const void *)(m + 0x60u) == 0ul ||
             *(const u32 *)(const void *)(m + 0x70u) == 0u)) {
            FM_dv720Slot0.fail_count += 1u;
            return 0u;
        }
    }

    t0 = FM_dv720ReadCounter();
    rc = stock_run(model);
    t1 = FM_dv720ReadCounter();

    freq = FM_dv720ReadFreq();
    if (freq == 0ul)
        freq = 24000000ul;
    FM_dv720Slot0.cntfrq_hz = freq;
    dt_us = ((t1 - t0) * 1000000ul) / freq;

    FM_dv720Slot0.frames += 1u;
    if ((rc & 0xffu) != 0u)
        FM_dv720Slot0.ok_count += 1u;
    else
        FM_dv720Slot0.fail_count += 1u;
    FM_dv720Slot0.last_us = (u32)dt_us;
    if ((u32)dt_us < FM_dv720Slot0.min_us)
        FM_dv720Slot0.min_us = (u32)dt_us;
    if ((u32)dt_us > FM_dv720Slot0.max_us)
        FM_dv720Slot0.max_us = (u32)dt_us;
    FM_dv720Slot0.total_us += dt_us;

    {
        const u8 *const m = (const u8 *)model;
        FM_dv720Slot0.last_layers       = *(const u32 *)(const void *)(m + 0x04u);
        FM_dv720Slot0.last_cmdlists     = *(const u32 *)(const void *)(m + 0x70u);
        FM_dv720Slot0.last_conv_us      = *(const u32 *)(const void *)(m + 0x74u);
        FM_dv720Slot0.last_arena_map    = *(const u64 *)(const void *)(m + 0x60u);
        FM_dv720Slot0.last_weights_size = *(const u64 *)(const void *)(m + 0x90u);
        FM_dv720Slot0.last_arena_size   = *(const u64 *)(const void *)(m + 0x98u);
    }

    if (FM_dv720Slot0.active_mode == FM_DV720_MODE_CUSTOM_GRAPH &&
        (FM_dv720Slot0.flags & FM_DV720_FLAG_ZERO_OUTPUT) != 0u &&
        (rc & 0xffu) != 0u) {
        void *arena_map = *(void **)(void *)((u8 *)model + 0x60u);
        if (arena_map != 0) {
            FnDvMemset dv_memset = (FnDvMemset)(uintptr_t)STOCK_DV_MEMSET;
            dv_memset(arena_map, 0, STOCK_SLOT0_OUTPUT_BYTES);
        }
    }
    return rc;
}

/* ---- Hook 1: aiproc_load_models BLR x25 (0x02ea3b5c) ---- */
u8 FM_dv720SlotInitHook(void *model, void *stock_init_fn)
{
    FnModelU8 stock_init = (FnModelU8)(uintptr_t)stock_init_fn;
    if ((uintptr_t)model == STOCK_SLOT0_MODEL &&
        FM_dv720Slot0.target_mode == FM_DV720_MODE_CUSTOM_GRAPH) {
        u8 ok = FM_dv720BuildCustomGraph(model);
        if ((ok & 0xffu) != 0u) {
            FM_dv720Slot0.active_mode = FM_DV720_MODE_CUSTOM_GRAPH;
            FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
            return ok;
        }
        FM_dv720Slot0.last_error = FM_DV720_ERR_CUSTOM_INIT;
    }
    if ((uintptr_t)model == STOCK_SLOT0_MODEL)
        FM_dv720Slot0.active_mode = FM_DV720_MODE_STOCK;
    return stock_init(model);
}

__attribute__((naked)) void FM_dv720SlotInitVeneer(void)
{
    __asm__ volatile(
        "mov x1, x25\n"
        "b FM_dv720SlotInitHook\n"
    );
}

/* ---- Hook 2: aiproc_load_models BL 0x05a2f384 (0x02ea3b70) ---- */
u8 FM_dv720LoadWeightsHook(void *model, const void *stock_weights)
{
    FnLoadWeights stock_load = (FnLoadWeights)(uintptr_t)STOCK_FP16NET_LOAD_WEIGHTS;
    if ((uintptr_t)model == STOCK_SLOT0_MODEL) {
        if (FM_dv720Slot0.active_mode == FM_DV720_MODE_CUSTOM_GRAPH)
            return load_custom_weights(model);
        if (FM_dv720Slot0.target_mode == FM_DV720_MODE_GEN2_SWAP &&
            FM_dv720Slot0.gen2_weights_addr != 0ul) {
            u8 ok = stock_load(model, (const void *)(uintptr_t)FM_dv720Slot0.gen2_weights_addr);
            if ((ok & 0xffu) != 0u)
                FM_dv720Slot0.active_mode = FM_DV720_MODE_GEN2_SWAP;
            return ok;
        }
    }
    return stock_load(model, stock_weights);
}

/* ---- Payload entrypoints (USB-startable via xh2_reload) ---- */
int FM_FocusDetector_start(u32 ticks, const void *services)
{
    static const struct {
        u64 site;
        u32 orig;
        void *veneer;
    } hooks[HOOK_COUNT] = {
        {SITE_RUN_CALL,          ORIG_RUN_CALL,          (void *)&FM_dv720RunHook},
        {SITE_SLOT_INIT_CALL,    ORIG_SLOT_INIT_CALL,    (void *)&FM_dv720SlotInitVeneer},
        {SITE_LOAD_WEIGHTS_CALL, ORIG_LOAD_WEIGHTS_CALL, (void *)&FM_dv720LoadWeightsHook},
    };
    u32 mask = 0u;

    (void)ticks;
    (void)services;

    FM_dv720Slot0.magic = 0x53305644u; /* 'DV0S' */
    FM_dv720Slot0.version = 1u;
    FM_dv720Slot0.target_mode = FM_DV720_MODE_STOCK;
    FM_dv720Slot0.active_mode = FM_DV720_MODE_STOCK;
    FM_dv720Slot0.flags = FM_DV720_FLAG_ZERO_OUTPUT;
    FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
    reset_timing_stats();

    for (u32 i = 0u; i < HOOK_COUNT; ++i) {
        const u64 slot = TRAMPOLINE_BASE + TRAMPOLINE_SIZE * (u64)i;
        FM_FocusPatchResult tr;
        FM_FocusPatchHook h = {hooks[i].site, slot, hooks[i].orig, 1};
        FM_FocusPatchResult hr;

        if (!write_trampoline(slot, (u64)(uintptr_t)hooks[i].veneer, &tr)) {
            FM_dv720Slot0.tramp_results[i] = tr;
            FM_dv720Slot0.hook_results[i].result = 0u;
            continue;
        }
        FM_dv720Slot0.tramp_results[i] = tr;
        FM_FocusPatch_apply(&h, &hr);
        FM_dv720Slot0.hook_results[i] = hr;
        if (hr.result == FM_FOCUS_PATCH_WRITTEN || hr.result == FM_FOCUS_PATCH_ALREADY_WRITTEN)
            mask |= (1u << i);
    }

    FM_dv720Slot0.installed_mask = mask;
    return mask == ((1u << HOOK_COUNT) - 1u) ? 0 : -1;
}

int FM_FocusDetector_event(u32 id, u32 param, u32 ticks)
{
    (void)id;
    (void)param;
    (void)ticks;
    return 0;
}

void FM_FocusDetector_idle(u32 ticks)
{
    (void)ticks;
}

/* ---- On-demand SD-card weight loader (UI task 1, FujiMod SUBJECT MODEL menu) ---- */
static u32 sd_buffer_claimed;
static u32 sd_cached_mode;

static int is_power_up_page(const volatile u64 *words)
{
    u32 zeros = 0u;
    for (u32 n = 0u; n < 4096u / 8u; ++n) {
        u64 x = ~words[n];
        x -= (x >> 1) & 0x5555555555555555ul;
        x = (x & 0x3333333333333333ul) + ((x >> 2) & 0x3333333333333333ul);
        x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0ful;
        zeros += (u32)((x * 0x0101010101010101ul) >> 56);
        if (zeros > SD_POWER_UP_ZERO_LIMIT)
            return 0;
    }
    return 1;
}

__attribute__((noinline)) int FM_dv720VerifyUnusedBuffer(u64 base, u32 bytes)
{
    for (u64 off = 0ul; off < (u64)bytes; off += 4096ul) {
        const u64 page = base + off;
        const u64 par = FM_FocusPatch_translate(page);
        if ((par & 1ul) != 0ul || (par & 0x0000fffffffff000ul) != page)
            return 0;
        if (!is_power_up_page((const volatile u64 *)(uintptr_t)page))
            return 0;
    }
    return 1;
}

static int load_sd_weights_file(const char *path, u32 expected_bytes)
{
    typedef u32 (*FnFileOpen)(const char *, int, void *, u32 *);
    typedef u32 (*FnFileRead)(void *, u32, u32, void *, u32 *);
    typedef u32 (*FnFileClose)(u32, void *);
    FnFileOpen f_open   = (FnFileOpen)(uintptr_t)STOCK_FILE_OPEN;
    FnFileRead f_read   = (FnFileRead)(uintptr_t)STOCK_FILE_READ;
    FnFileClose f_close = (FnFileClose)(uintptr_t)STOCK_FILE_CLOSE;
    u32 handle = 0u;
    u32 count = 0u;
    u32 rc;

    if (!sd_buffer_claimed) {
        if (!FM_dv720VerifyUnusedBuffer(SD_WEIGHTS_BUF_ADDR, SD_WEIGHTS_BUF_BYTES)) {
            FM_dv720Slot0.last_error = FM_DV720_ERR_SD_BUFFER;
            return 0;
        }
        sd_buffer_claimed = 1u;
    }

    if (f_open(path, 0, 0, &handle) != 0u) {
        FM_dv720Slot0.last_error = FM_DV720_ERR_SD_OPEN;
        return 0;
    }

    /* Invalidate/clean buffer around blocking DMA SD read (matches xh2-card-loader). */
    sd_cached_mode = 0u;
    FM_FocusPatch_flushData(SD_WEIGHTS_BUF_ADDR, (u64)expected_bytes);
    rc = f_read((void *)(uintptr_t)SD_WEIGHTS_BUF_ADDR, expected_bytes, handle, 0, &count);
    FM_FocusPatch_flushData(SD_WEIGHTS_BUF_ADDR, (u64)expected_bytes);
    (void)f_close(handle, 0);

    if (rc != 0u || count != expected_bytes) {
        FM_dv720Slot0.last_error = FM_DV720_ERR_SD_READ;
        return 0;
    }
    return 1;
}

int FM_FocusDetector_currentMode(u32 context)
{
    (void)context;
    u32 mode = __atomic_load_n(&FM_dv720Slot0.target_mode, __ATOMIC_RELAXED);
    return mode <= FM_DV720_MODE_CUSTOM_GRAPH ? (int)mode : (int)FM_DV720_MODE_STOCK;
}

int FM_FocusDetector_selectFromCard(u32 context, u32 mode)
{
    static const char path_gen2[]   = "B:\\FFDB\\XH2GEN2.BIN";
    static const char path_custom[] = "B:\\FFDB\\XH2DET.BIN";
    (void)context;

    if (mode > FM_DV720_MODE_CUSTOM_GRAPH)
        return 0;

    if (mode == FM_DV720_MODE_STOCK) {
        /* UI task 1 is the sole menu writer; avoid ldxr/stlxr exclusive loops on
         * the FM_dv720Slot0 cache line shared with aiproc telemetry updates. */
        u32 prev = __atomic_load_n(&FM_dv720Slot0.target_mode, __ATOMIC_RELAXED);
        __atomic_store_n(&FM_dv720Slot0.target_mode, FM_DV720_MODE_STOCK, __ATOMIC_RELEASE);
        return prev != FM_DV720_MODE_STOCK;
    }

    if (FM_dv720Slot0.installed_mask != ((1u << HOOK_COUNT) - 1u)) {
        if (FM_FocusDetector_start(0u, 0) != 0)
            return 0;
    }

    /* Never overwrite the shared SD weight buffer while aiproc has a swap in flight. */
    if (__atomic_load_n(&FM_dv720Slot0.target_mode, __ATOMIC_ACQUIRE) !=
        __atomic_load_n(&FM_dv720Slot0.active_mode, __ATOMIC_ACQUIRE)) {
        FM_dv720Slot0.last_error = FM_DV720_ERR_SD_BUSY;
        return 0;
    }

    if (sd_cached_mode != mode) {
        const char *path = (mode == FM_DV720_MODE_GEN2_SWAP) ? path_gen2 : path_custom;
        const u32 want_bytes = (mode == FM_DV720_MODE_GEN2_SWAP)
                                   ? STOCK_SLOT0_WEIGHTS_SIZE
                                   : (u32)CUSTOM_FPN_WEIGHTS_SZ;
        if (!load_sd_weights_file(path, want_bytes))
            return 0;
        sd_cached_mode = mode;
    }

    if (mode == FM_DV720_MODE_GEN2_SWAP) {
        FM_dv720Slot0.gen2_weights_addr = SD_WEIGHTS_BUF_ADDR;
    } else {
        FM_dv720Slot0.custom_weights_addr = SD_WEIGHTS_BUF_ADDR;
        FM_dv720Slot0.flags &= ~FM_DV720_FLAG_ZERO_OUTPUT;
    }
    FM_dv720Slot0.last_error = FM_DV720_ERR_NONE;
    __atomic_store_n(&FM_dv720Slot0.target_mode, mode, __ATOMIC_RELEASE);
    return 1;
}
