/* X-Processor 4 DCF filename allocator hook for opt-in 10-aligned grouped bracket filenames.
 *
 * Implements FM_PictureNaming_setBracketGroupedNames / bracketGroupedNamesEnabled on XP4
 * using the pure DCF helpers in lib/grouped-filenames and querying lib/development's
 * RNum-keyed per-shot snapshot (FM_Development_bracketShotInfo):
 *  - Every frame in an in-flight shot follows that shot's snapshotted frame count and
 *    monotonic shot_id (immune to mid-shot setting toggles and RNum=1 reuse after idle drain).
 *  - OFF by default: while disabled, stock DCF naming and counters run 100% untouched.
 *  - End-of-folder shots return 0 from FM_GroupedName_allocBlock and keep stock filenames so
 *    stock safely opens the next folder without manual folder + 1 rollover.
 *  - DATE FOLDERS compatible: preserves stock's 5-character folder suffix verbatim and never
 *    writes SELECT FOLDER setting RAM. */
#include "x70mod.h"
#ifndef FM_HOST_TEST
#include "fm_hook.h"
#endif
#include "fm_development.h"
#include "fm_grouped_names.h"
#include "../include/fm_picture_naming.h"

#ifdef XPP_BKT_HAS_GROUPED_NAMES

extern uint32_t reccf_dcf_set_file(uint32_t file_num);
extern int32_t reccf_dcf_alloc_name(int32_t drive, char *dst, uint32_t arg2, void *arg3);
extern void reccf_dcf_alloc_call(void);

static uint32_t (*volatile fn_dcf_set_file)(uint32_t) = reccf_dcf_set_file;
static int32_t (*volatile fn_dcf_alloc_name)(int32_t, char *, uint32_t, void *) = reccf_dcf_alloc_name;

enum {
    GROUPED_RING_SIZE = 16,
    GROUPED_RING_MASK = GROUPED_RING_SIZE - 1,
};

struct grouped_ring_entry {
    uint32_t shot_id;
    uint8_t valid;
    struct FM_GroupedNameBlock blk;
};

static X70_SHARED unsigned char grouped_enabled;
static struct grouped_ring_entry grouped_ring[GROUPED_RING_SIZE];
static struct FM_GroupedNameCursor grouped_cursor;

void FM_PictureNaming_setBracketGroupedNames(bool enabled)
{
    __atomic_store_n(&grouped_enabled, (unsigned char)(enabled ? 1u : 0u), __ATOMIC_RELAXED);
}

bool FM_PictureNaming_bracketGroupedNamesEnabled(void)
{
    return __atomic_load_n(&grouped_enabled, __ATOMIC_RELAXED) != 0u;
}

static uint16_t read_u16(const unsigned char *p)
{
    uint16_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

static uint32_t read_u32(const unsigned char *p)
{
    uint32_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

/* Syncs trailing DCF metadata fields in the target's destination buffer using target-header offsets. */
static void sync_dst_metadata(char *dst, const struct FM_GroupedNameBlock *blk, uint16_t file_num)
{
    FM_GroupedName_writeDec(dst + XPP_BKT_DCF_DST_FOLDER_NAME_OFF, 3u, blk->folder);
    for (unsigned int i = 0u; i < 5u; ++i)
        dst[XPP_BKT_DCF_DST_FOLDER_NAME_OFF + 3u + i] = blk->suffix5[i];
    __builtin_memcpy(dst + XPP_BKT_DCF_DST_FOLDER_NUM_OFF, &blk->folder, sizeof blk->folder);
    __builtin_memcpy(dst + XPP_BKT_DCF_DST_FILE_NUM_OFF, &file_num, sizeof file_num);
}

int32_t FM_PictureNaming_allocGroupedPath(int32_t drive, char *dst, uint32_t arg2, void *arg3)
{
    unsigned char *req = arg3 ? ((unsigned char *)arg3 - XPP_BKT_REQ_DCF_ARG_OFF) : 0;
    if (!req || !dst || req[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE)
        return fn_dcf_alloc_name(drive, dst, arg2, arg3);

    uint32_t rnum = read_u32(req + XPP_BKT_REQ_RNUM);
    uint32_t shot_id = 0u;
    unsigned int total = FM_Development_bracketShotInfo(rnum, &shot_id);
    /* Single-frame shots (RAW ONLY, active-bank dedup) and stock FILM SIMULATION BKT shots
     * (total == 0) always keep stock filenames. */
    if (total <= 1u || shot_id == 0u)
        return fn_dcf_alloc_name(drive, dst, arg2, arg3);

    uint16_t cnum = read_u16(req + XPP_BKT_REQ_CNUM);
    struct grouped_ring_entry *e = &grouped_ring[rnum & GROUPED_RING_MASK];

    if (cnum == 1u) {
        /* Second call for Frame 1 of the same shot (e.g. JPEG after RAW) reuses its block
         * even if the user toggled the setting mid-shot. */
        if (e->valid && e->shot_id == shot_id) {
            if (FM_GroupedName_formatSlot(dst, FM_GROUPED_NAME_PATH_MAX, &e->blk, drive, 0u)) {
                sync_dst_metadata(dst, &e->blk, e->blk.base_file);
                return 0;
            }
        }
        /* OFF by default: zero modification to stock filenames, metadata, or DCF counters. */
        if (!FM_PictureNaming_bracketGroupedNamesEnabled()) {
            if (e->shot_id != shot_id)
                e->valid = 0u;
            return fn_dcf_alloc_name(drive, dst, arg2, arg3);
        }
        int32_t rc = fn_dcf_alloc_name(drive, dst, arg2, arg3);
        if (rc == 0) {
            struct FM_GroupedNameBlock blk;
            if (FM_GroupedName_allocBlock(dst, FM_GROUPED_NAME_PATH_MAX, total,
                                          &grouped_cursor, &blk)) {
                e->blk = blk;
                e->shot_id = shot_id;
                e->valid = 1u;
                sync_dst_metadata(dst, &blk, blk.base_file);
                /* Advance stock file counter past the reserved block in the current folder. */
                fn_dcf_set_file(blk.end_file);
            } else {
                e->valid = 0u;
                e->shot_id = shot_id;
            }
        }
        return rc;
    }

    if (cnum >= 2u && cnum <= FM_GROUPED_NAME_MAX_SLOTS) {
        unsigned int k = (unsigned int)(cnum - 1u);
        if (e->valid && e->shot_id == shot_id &&
            FM_GroupedName_formatSlot(dst, FM_GROUPED_NAME_PATH_MAX, &e->blk, drive, k)) {
            uint16_t fnum = (uint16_t)(e->blk.base_file + k);
            sync_dst_metadata(dst, &e->blk, fnum);
            return 0;
        }
    }

    return fn_dcf_alloc_name(drive, dst, arg2, arg3);
}

#ifndef FM_HOST_TEST
FM_HOOK_BL(&reccf_dcf_alloc_call, FM_PictureNaming_allocGroupedPath);
#endif

#endif /* XPP_BKT_HAS_GROUPED_NAMES */
