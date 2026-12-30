/* Host tests for shared XP4 dynamic-frame, WB/WB-shift, active-bank deduplication,
 * safe 1-frame fallback, and automatic single-RAF logic in bracket.c using gfx100s-213.h. */
#define FM_HOST_TEST 1
#include "../../../../../targets/gfx100s-213.h"
#include "../bracket.c"
#include <assert.h>
#include <string.h>

enum {
    REQ_SIZE = 0x6000,
    PROPERTIES = 0x500,
    MAX_SLOTS = 8,
};

static unsigned int saved[PROPERTIES][CUSTOM_SETTINGS + 1];
static unsigned int signed_rows[64][4];
static unsigned int direct_rows[32][4];
static unsigned int wb_shift_rows[20][4];

const unsigned int *const setp_conv_tables[PROPERTIES] = {
    [XPP_BKT_PROP_RAW_MODE] = direct_rows[0],
    [XPP_BKT_FILM_PROPERTY] = direct_rows[0],
    [XPP_BKT_PROP_WB_MODE] = direct_rows[0],
    [XPP_BKT_PROP_WB_SHIFT_R_CONV] = wb_shift_rows[0],
    [XPP_BKT_PROP_WB_SHIFT_B_CONV] = wb_shift_rows[0],
    [0x0476u] = direct_rows[0],
    [0x0478u] = direct_rows[0],
    [0x03e5u] = direct_rows[0],
    [0x047cu] = direct_rows[0],
    [0x047eu] = direct_rows[0],
    [0x00fau] = direct_rows[0],
    [0x00fbu] = direct_rows[0],
    [0x00fdu] = direct_rows[0],
    [0x00feu] = direct_rows[0],
    [0x00ffu] = direct_rows[0],
    [0x03e7u] = signed_rows[0], /* CLARITY (-5..+5) */
    [0x0465u] = signed_rows[0], /* MONO_WC (-18..+18) */
    [0x0467u] = signed_rows[0], /* MONO_MG (-18..+18) */
};

static uint32_t stub_active_bank = 6u; /* M/A/S/P */
static unsigned char slot_reqs[MAX_SLOTS][REQ_SIZE];
static uint32_t cur_slot_idx = 0u;
static uint32_t clone_calls = 0u;
static uint32_t rnum_count_val = 4u;
static uint32_t free_slots_val = 11u;
static int32_t pool_free_val = 128;

/* Handle allocator stubs */
volatile uint32_t reccf_prealloc_handles[3] = { 100u, 101u, 102u };
static uint32_t h_sub4[128];
static uint32_t h_copy_count = 0u;

/* Media write / skip-notify stubs */
static uint32_t media_write_calls = 0u;
static uint32_t media_skip_calls = 0u;
static void *media_skip_last_ctx = 0;

/* WB stubs */
static int32_t last_preset_code = -1;
static uint16_t last_kelvin = 0u;
static uint16_t custom_wb_r = 400u, custom_wb_g = 256u, custom_wb_b = 500u;

int backup_get(unsigned int property, unsigned int bank, unsigned int kind, unsigned int context)
{
    assert(property < PROPERTIES && !bank && !kind && context <= CUSTOM_SETTINGS);
    return (int)saved[property][context];
}

uint32_t setp_get_active_bank(void) { return stub_active_bank; }
uint32_t reccf_cur_slot(uint32_t which) { (void)which; return cur_slot_idx; }
unsigned char *reccf_frame_req(uint32_t slot) { return slot < MAX_SLOTS ? slot_reqs[slot] : 0; }
uint32_t reccf_rnum_count(uint32_t slot) { (void)slot; return rnum_count_val; }
uint32_t reccf_free_still_slots(void) { return free_slots_val; }
int32_t reccf_pool_free_count(uint32_t pool, uint32_t kind, uint32_t arg) { (void)pool; (void)kind; (void)arg; return pool_free_val; }

void reccf_clone_frame(void)
{
    ++clone_calls;
    uint32_t next = cur_slot_idx + 1u;
    assert(next < MAX_SLOTS);
    memcpy(slot_reqs[next], slot_reqs[0], REQ_SIZE);
    uint16_t cnum = (uint16_t)(next + 1u);
    memcpy(slot_reqs[next] + XPP_BKT_REQ_CNUM, &cnum, sizeof cnum);
    cur_slot_idx = next;
}

static void reset_shot_state(void)
{
    memset(&pending_plan, 0, sizeof pending_plan);
    memset(shot_ring, 0, sizeof shot_ring);
    next_shot_id = 0u;
    clone_handled_custom = 0u;
    memset(slot_reqs, 0, sizeof slot_reqs);
    cur_slot_idx = 0u;
    clone_calls = 0u;
    media_write_calls = 0u;
    media_skip_calls = 0u;
    media_skip_last_ctx = 0;
}

static void init_frame_req(unsigned char *req, uint8_t drive, uint8_t raw_mode, uint16_t cnum, uint32_t rnum)
{
    memset(req, 0, REQ_SIZE);
    req[XPP_BKT_REQUEST_DRIVE] = drive;
    req[XPP_BKT_REQ_RAW_MODE] = raw_mode;
    memcpy(req + XPP_BKT_REQ_CNUM, &cnum, sizeof cnum);
    memcpy(req + XPP_BKT_REQ_RNUM, &rnum, sizeof rnum);
}

uint32_t reccf_handle_alloc(uint32_t kind) { (void)kind; return 110u; }
void reccf_handle_copy_header(uint32_t dst, uint32_t src, uint32_t move_18) { (void)dst; (void)src; (void)move_18; ++h_copy_count; }
uint32_t reccf_handle_init_1(uint32_t h) { return h; }
void *reccf_handle_get_1(uint32_t h) { return &h_sub4[h]; }
void reccf_handle_copy_1(void *dst, void *src) { (void)dst; (void)src; ++h_copy_count; }
uint32_t reccf_handle_init_2(uint32_t h) { return h; }
void *reccf_handle_get_2(uint32_t h) { return &h_sub4[h]; }
void reccf_handle_copy_2(void *dst, void *src) { (void)dst; (void)src; ++h_copy_count; }
uint32_t reccf_handle_init_3(uint32_t h) { return h; }
void *reccf_handle_get_3(uint32_t h) { return &h_sub4[h]; }
void reccf_handle_copy_3(void *dst, void *src) { (void)dst; (void)src; ++h_copy_count; }
uint32_t reccf_handle_init_4(uint32_t h) { return h; }
uint32_t *reccf_handle_get_4(uint32_t h) { return &h_sub4[h]; }

void reccf_wb_preset_gains(int32_t wb_code, int32_t iso_gain, uint16_t rgb[3])
{
    (void)iso_gain;
    last_preset_code = wb_code;
    rgb[0] = (uint16_t)(300 + wb_code * 10);
    rgb[1] = 256u;
    rgb[2] = (uint16_t)(400 - wb_code * 5);
}

void reccf_wb_custom_gains(int32_t slot, int32_t movie, uint16_t *g, uint16_t *r,
                           uint16_t *b, uint32_t *out6, uint32_t *out7)
{
    (void)slot; (void)movie; (void)out6; (void)out7;
    *r = custom_wb_r;
    *g = custom_wb_g;
    *b = custom_wb_b;
}

void reccf_wb_kelvin_gains(uint16_t kelvin, int32_t iso_gain, uint16_t rgb[3], const void *table)
{
    (void)iso_gain; (void)table;
    last_kelvin = kelvin;
    rgb[0] = (uint16_t)(kelvin / 10u);
    rgb[1] = 256u;
    rgb[2] = (uint16_t)(1000u - kelvin / 20u);
}

uint32_t reccf_media_write(unsigned char *req, uint32_t kind, void *ctx, char *err_out)
{
    (void)req; (void)kind; (void)ctx;
    ++media_write_calls;
    if (err_out) *err_out = 0;
    return 1u;
}

void reccf_media_skip_notify(void *bk_param, uint32_t err_code)
{
    (void)err_code;
    ++media_skip_calls;
    media_skip_last_ctx = bk_param;
}

static void init_tables(void)
{
    for (unsigned int i = 0; i < 31; ++i)
        direct_rows[i][0] = direct_rows[i][2] = i;
    direct_rows[31][0] = 0xffffu;

    /* Signed table covering -18..+18 at stored indices 0..36 */
    for (unsigned int i = 0; i < 37; ++i) {
        signed_rows[i][0] = i;
        signed_rows[i][2] = (unsigned int)((int)i - 18);
    }
    signed_rows[37][0] = 0xffffu;

    /* WB shift table: stored 0..18 -> -9..+9 */
    for (unsigned int i = 0; i < 19; ++i) {
        wb_shift_rows[i][0] = i;
        wb_shift_rows[i][2] = (unsigned int)((int)i - 9);
    }
    wb_shift_rows[19][0] = 0xffffu;
}

static void set_plan(bool on, uint8_t count, const int8_t later[5])
{
    struct FM_BracketSettings s = { .on = on, .count = count };
    for (unsigned int i = 0; i < 5; ++i) s.later[i] = later[i];
    FM_Development_setBracketSettings(s);
}

static void bind_frame1(unsigned char *req, uint8_t drive, uint8_t raw_mode, uint32_t rnum)
{
    init_frame_req(req, drive, raw_mode, 1u, rnum);
    FM_Development_bracketBindShot(req, rnum);
}

static void test_dedup_and_1frame_fallback(void)
{
    const int8_t c1_c2_c3[5] = { 0, 1, 2, -1, -1 };
    const int8_t five[5]     = { 0, 1, 2, 3, 4 };
    const int8_t only_c1[5]  = { 0, -1, -1, -1, -1 };
    const int8_t dupes[5]    = { 1, 1, 2, 1, -1 };
    unsigned char req[REQ_SIZE];
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    saved[XPP_BKT_PROP_RAW_MODE][0] = 2u;

    /* OFF -> stock 3-frame */
    reset_shot_state();
    stub_active_bank = 6u;
    set_plan(false, 5, five);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 3u);
    assert(FM_Development_bracketTotalFrames() == 3u);
    bind_frame1(req, XPP_BKT_FILM_DRIVE, 2u, 1u);
    assert(FM_Development_bracketIsSingleRawBkt(req) == 1u);

    /* M mode + 5 profiles -> 6 frames max, prealloc capped at 3 */
    reset_shot_state();
    set_plan(true, 5, five);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 6u);
    assert(FM_Development_bracketTotalFrames() == 6u);
    bind_frame1(req, XPP_BKT_FILM_DRIVE, 2u, 2u);
    assert(FM_Development_bracketIsSingleRawBkt(req) == 1u);

    /* C1 mode + {C1, C2, C3} -> active-bank dedup -> 3 frames (C1 + C2 + C3) */
    reset_shot_state();
    stub_active_bank = 0u;
    set_plan(true, 5, c1_c2_c3);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketTotalFrames() == 3u);

    /* Duplicate slots {C2, C2, C3, C2} in M mode -> 3 frames (M + C2 + C3) */
    reset_shot_state();
    stub_active_bank = 6u;
    set_plan(true, 5, dupes);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketTotalFrames() == 3u);

    /* Safe 1-frame fallback: C1 + only C1 -> 1 frame, IsSingleRawBkt == 0, REQ_DRIVE stays 6! */
    reset_shot_state();
    stub_active_bank = 0u;
    set_plan(true, 5, only_c1);
    assert(FM_Development_bracketRfrCount(0u) == 1u);
    assert(FM_Development_bracketShotCount(6u) == 1u);
    assert(FM_Development_bracketTotalFrames() == 1u);
    bind_frame1(req, XPP_BKT_FILM_DRIVE, 2u, 3u);
    assert(FM_Development_bracketIsSingleRawBkt(req) == 0u);
    assert(req[XPP_BKT_REQUEST_DRIVE] == XPP_BKT_FILM_DRIVE);

    /* Safe 1-frame fallback: RAW ONLY with 5 profiles -> 1 frame, IsSingleRawBkt == 0, REQ_DRIVE stays 6! */
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 1u;
    set_plan(true, 5, five);
    assert(FM_Development_bracketRfrCount(0u) == 1u);
    assert(FM_Development_bracketTotalFrames() == 1u);
    bind_frame1(req, XPP_BKT_FILM_DRIVE, 1u, 4u);
    assert(FM_Development_bracketIsSingleRawBkt(req) == 0u);
    assert(req[XPP_BKT_REQUEST_DRIVE] == XPP_BKT_FILM_DRIVE);
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
}

static void test_clone_iq_wb_and_signed_fields(void)
{
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;

    const int8_t four[5] = { 0, 1, 2, 3, -1 };
    set_plan(true, 5, four);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 5u);

    /* Prepare & bind Frame 1 at RNum assignment (0x022d8224) */
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 7u);
    /* AWB Ambience triplet (mode 2) */
    uint16_t awb2[3] = { 311u, 256u, 422u };
    memcpy(slot_reqs[0] + XPP_BKT_REQ_AWB_GAINS + 12u, awb2, sizeof awb2);

    /* Bank 0 (C1): Kelvin 6200K, WB shift R=+4 (13), B=-3 (6), CLARITY=-5 (13), MONO_WC=-12 (6), MONO_MG=+10 (28) */
    saved[XPP_BKT_FILM_PROPERTY][0] = 14u;
    saved[0x03e7u][0] = 13u; /* -5 */
    saved[0x0465u][0] = 6u;  /* -12 */
    saved[0x0467u][0] = 28u; /* +10 */
    saved[XPP_BKT_PROP_WB_MODE][0] = 13u;
    saved[XPP_BKT_PROP_WB_KELVIN][0] = 6200u;
    saved[0x489u][0] = 13u; /* +4 */
    saved[0x4a7u][0] = 6u;  /* -3 */

    /* Bank 1 (C2): AWB Ambience (mode 2), shift R=-9 (0), B=+9 (18) */
    saved[XPP_BKT_FILM_PROPERTY][1] = 8u;
    saved[XPP_BKT_PROP_WB_MODE][1] = 2u;
    saved[0x485u][1] = 0u;  /* -9 */
    saved[0x4a3u][1] = 18u; /* +9 */

    /* Bank 2 (C3): Daylight preset (mode 3 -> wb_code 5) */
    saved[XPP_BKT_FILM_PROPERTY][2] = 3u;
    saved[XPP_BKT_PROP_WB_MODE][2] = 3u;

    /* Bank 3 (C4): Custom 1 (mode 10 -> wb_code 0xb) */
    saved[XPP_BKT_FILM_PROPERTY][3] = 5u;
    saved[XPP_BKT_PROP_WB_MODE][3] = 10u;

    assert(FM_Development_bracketFrame1FilmCheck(slot_reqs[0]) == 1);

    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 4u);
    uint32_t sid = 0u;
    assert(FM_Development_bracketShotInfo(7u, &sid) == 5u && sid != 0u);

    /* Frame 2 = C1 */
    assert(slot_reqs[1][XPP_BKT_REQUEST_FILM] == 14u);
    assert((int8_t)slot_reqs[1][0x5e6au] == -5);
    assert((int8_t)slot_reqs[1][0x0cdfu] == -12);
    assert((int8_t)slot_reqs[1][0x5e69u] == 10);
    assert(slot_reqs[1][XPP_BKT_REQ_WB_MODE] == 13u);
    assert(slot_reqs[1][XPP_BKT_REQ_WB_CODE] == 0x22u);
    assert(read_u16(slot_reqs[1] + XPP_BKT_REQ_WB_KELVIN) == 6200u);
    assert(last_kelvin == 6200u);
    assert((int8_t)slot_reqs[1][XPP_BKT_REQ_WB_SHIFT_R] == 4);
    assert((int8_t)slot_reqs[1][XPP_BKT_REQ_WB_SHIFT_B] == -3);
    assert(slot_reqs[1][XPP_BKT_REQ_APPLY_WB_SHIFT] == 1u);

    /* Frame 3 = C2 (AWB Ambience) */
    assert(slot_reqs[2][XPP_BKT_REQ_WB_MODE] == 2u);
    assert(slot_reqs[2][XPP_BKT_REQ_WB_CODE] == 0u);
    assert(read_u16(slot_reqs[2] + XPP_BKT_REQ_WB_R) == 311u);
    assert(read_u16(slot_reqs[2] + XPP_BKT_REQ_WB_B) == 422u);
    assert((int8_t)slot_reqs[2][XPP_BKT_REQ_WB_SHIFT_R] == -9);
    assert((int8_t)slot_reqs[2][XPP_BKT_REQ_WB_SHIFT_B] == 9);

    /* Frame 4 = C3 (Daylight preset) */
    assert(slot_reqs[3][XPP_BKT_REQ_WB_MODE] == 3u);
    assert(slot_reqs[3][XPP_BKT_REQ_WB_CODE] == 5u);
    assert(last_preset_code == 5);

    /* Frame 5 = C4 (Custom 1) */
    assert(slot_reqs[4][XPP_BKT_REQ_WB_MODE] == 10u);
    assert(slot_reqs[4][XPP_BKT_REQ_WB_CODE] == 0xbu);
    assert(read_u16(slot_reqs[4] + XPP_BKT_REQ_WB_R) == 400u);
}

static void test_automatic_single_raf_and_handles(void)
{
    char fake_bk[64];
    char err = 9;
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    const int8_t slots[5] = { 0, 1, -1, -1, -1 };
    set_plan(true, 5, slots);

    assert(FM_Development_bracketRfrCount(0u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    bkt_clone_first();
    bkt_clone_rest();

    /* Frame 1 writes .RAF normally and reports raw_mode == 2 */
    assert(FM_Development_bracketJpgRawMode(slot_reqs[0]) == 2u);
    assert(bkt_media_write(slot_reqs[0], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_write_calls == 1u && media_skip_calls == 0u);

    /* Frame 2 automatically skips .RAF via skip_notify(ctx - OFFSET, 0) and reports jpgRawMode == 0 */
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    assert(slot_reqs[1][XPP_BKT_REQ_RAW_MODE] == 2u); /* Never mutates req[REQ_RAW_MODE] */
    assert(bkt_media_write(slot_reqs[1], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_write_calls == 1u && media_skip_calls == 1u);
    assert(media_skip_last_ctx == fake_bk && err == 0);
    /* JPEG write (kind 0/1) still goes through to media_write */
    assert(bkt_media_write(slot_reqs[1], 0u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_write_calls == 2u);

    /* Extra handle allocation clones header + sub-blocks 1..4 */
    h_sub4[100] = 0x12345678u;
    h_copy_count = 0u;
    assert(FM_Development_bracketAllocExtraHandle() == 110u);
    assert(h_copy_count == 4u && h_sub4[110] == 0x12345678u);

    /* Loop bounds */
    rnum_count_val = 6u;
    assert(FM_Development_bracketRawInfoLoopBound(0u, 3u) == 6u);
    assert(FM_Development_bracketReccDoneLoopBound(0u, 3u) == 6u);
    rnum_count_val = 0u;
    assert(FM_Development_bracketRawInfoLoopBound(0u, 1u) == 1u);

    /* Admission free-slots check when > 3 frames (reads bound shot_ring when bound!) */
    reset_shot_state();
    const int8_t five[5] = { 0, 1, 2, 3, 4 };
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(true, 5, five);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    /* Even if user switches BKT OFF before free_slots_check, check still sees need == 6! */
    set_plan(false, 5, five);
    free_slots_val = 11u; pool_free_val = 128;
    assert(bkt_free_slots_check() == 11u);
    free_slots_val = 5u; pool_free_val = 128;
    assert(bkt_free_slots_check() == 0u);
    free_slots_val = 11u; pool_free_val = 4;
    assert(bkt_free_slots_check() == 0u);
}

/* Mid-flight race (1): clone's .RAF is skipped while BKT is ON, then user turns BKT OFF
 * before clone's JPEG writes -> JpgRawMode MUST stay 0 (never return 2 and copy unwritten
 * req+0x5141)! */
static void test_race_bkt_off_between_raf_skip_and_jpg_write(void)
{
    char fake_bk[64];
    char err = 9;
    const int8_t two[5] = { 0, 1, -1, -1, -1 };
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(true, 5, two);

    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 2u);

    /* Frame 2 .RAF is skipped while BKT is ON. */
    assert(bkt_media_write(slot_reqs[1], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_skip_calls == 1u && media_write_calls == 0u);

    /* User switches BKT type OFF before Frame 2 & Frame 3 JPEGs write! */
    set_plan(false, 5, two);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[2]) == 0u);
    /* Frame 3 .RAF is also still skipped consistently for this shot, and ShotInfo stays 3. */
    assert(bkt_media_write(slot_reqs[2], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_skip_calls == 2u && media_write_calls == 0u);
    assert(FM_Development_bracketShotInfo(1u, 0) == 3u);
}

/* Mid-flight race (2): start on M (6 frames queued), turn mode dial to a listed C-mode or
 * RAW-only C-mode while frames are cloning/writing -> IsSingleRawBkt stays 1, all 6 frames
 * clone and write consistently without collapsing into a single shot! */
static void test_race_dial_to_listed_or_raw_only_cmode_midshot(void)
{
    char fake_bk[64];
    char err = 9;
    const int8_t five[5] = { 0, 1, 2, 3, 4 };
    reset_shot_state();
    stub_active_bank = 6u; /* M */
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u; /* M = RAW+JPEG */
    saved[XPP_BKT_PROP_RAW_MODE][0] = 1u; /* C1 = RAW ONLY! */
    set_plan(true, 5, five);

    /* Admission allocates 3 prealloc handles and 6 shots. */
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 6u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 2u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);

    /* User turns mode dial to C1 (listed AND RAW-only!) BEFORE clone and media write! */
    stub_active_bank = 0u;
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 5u);

    /* Every queued frame 1..6 keeps IsSingleRawBkt == 1 and consistent single-RAF/JPEG modes. */
    for (unsigned int i = 0; i < 6u; ++i)
        assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[i]) == 1u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[0]) == 2u);
    for (unsigned int i = 1; i < 6u; ++i) {
        assert(FM_Development_bracketJpgRawMode(slot_reqs[i]) == 0u);
        assert(bkt_media_write(slot_reqs[i], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    }
    assert(media_skip_calls == 5u && media_write_calls == 0u);
    assert(FM_Development_bracketShotInfo(2u, 0) == 6u);
    saved[XPP_BKT_PROP_RAW_MODE][0] = 2u;
}

/* Mid-flight race (3): start on C1 with only C1 listed (RfrCount prepares ONLY 1 capture
 * handle!), then user turns mode dial to M before exposure ends -> ShotCount stays 1,
 * IsSingleRawBkt stays 0, and bkt_clone_first MUST NOT clone frame 2 without a handle! */
static void test_race_start_1handle_dial_to_m_before_clone(void)
{
    const int8_t only_c1[5] = { 0, -1, -1, -1, -1 };
    reset_shot_state();
    stub_active_bank = 0u; /* C1 */
    saved[XPP_BKT_PROP_RAW_MODE][0] = 2u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(true, 5, only_c1);

    /* Handle allocation prepares ONLY 1 handle! */
    assert(FM_Development_bracketRfrCount(0u) == 1u);

    /* User turns mode dial from C1 to M before ShotCount / Frame-1 bind / clone! */
    stub_active_bank = 6u;
    assert(FM_Development_bracketShotCount(6u) == 1u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 3u);
    assert(FM_Development_bracketFrame1FilmCheck(slot_reqs[0]) == 1);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 0u);

    /* Even if clone were invoked, it must stay 1 frame and NEVER clone without a handle. */
    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 0u);
    assert(FM_Development_bracketShotInfo(3u, 0) == 1u);
}

/* Mid-flight race (4): stock FILM SIMULATION BKT shot starts while Custom BKT is OFF, then
 * user turns Custom BKT ON while the stock shot is in flight -> stock shot keeps stock
 * frame 1 film, stock 3 clones, ALL 3 .RAFs, stock JpgRawMode == 2, and ShotInfo == 0! */
static void test_race_bkt_on_during_stock_film_bkt_shot(void)
{
    char fake_bk[64];
    char err = 9;
    const int8_t five[5] = { 0, 1, 2, 3, 4 };
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(false, 5, five);

    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 4u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);

    /* User turns Custom Settings BKT ON while stock FILM SIMULATION BKT shot is in flight! */
    set_plan(true, 5, five);
    assert(FM_Development_bracketFrame1FilmCheck(slot_reqs[0]) == 0);
    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 2u); /* Stock 2 calls (3 frames total), NOT 5 custom clones! */

    /* All 3 stock frames keep their .RAFs and JpgRawMode == 2, and ShotInfo returns 0. */
    for (unsigned int i = 0; i < 3u; ++i) {
        assert(FM_Development_bracketJpgRawMode(slot_reqs[i]) == 2u);
        assert(bkt_media_write(slot_reqs[i], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    }
    assert(media_skip_calls == 0u && media_write_calls == 3u);
    assert(FM_Development_bracketShotInfo(4u, 0) == 0u);
}

/* Back-to-back race (a): same settings with grouping ON. Shot 1 reaches RECC-done, Shot 2
 * allocates handles (pending_plan armed), then Shot 1 runs late post-processing (IsSingleRawBkt,
 * JpgRawMode, ShotInfo for grouped naming). Shot 1 MUST keep its original shot_id & plan and
 * NOT steal Shot 2's pending_plan; Shot 2 binds cleanly at 0x022d8224 with a new shot_id. */
static void test_back_to_back_same_settings_after_recc_done(void)
{
    const int8_t three[5] = { 0, 1, 2, -1, -1 };
    unsigned char s2_f1[REQ_SIZE];
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(true, 5, three);

    /* Shot 1 (RNum=1, 4 frames) admits, binds at 0x022d8224, clones, and hits RECC-done! */
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 4u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    bkt_clone_first();
    bkt_clone_rest();
    uint32_t sid1 = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1) == 4u && sid1 != 0u);

    rnum_count_val = 4u;
    assert(FM_Development_bracketReccDoneLoopBound(0u, 4u) == 4u);

    /* Shot 2 admits (arms pending_plan) BEFORE Shot 1 finishes late post-processing! */
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 4u);
    assert(pending_plan.valid == 1u);

    /* Shot 1 runs late IsSingleRawBkt, JpgRawMode, and grouped-filename ShotInfo:
     * MUST NOT steal Shot 2's pending_plan and MUST keep original sid1! */
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    uint32_t sid1_late = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1_late) == 4u && sid1_late == sid1);
    assert(pending_plan.valid == 1u);

    /* Shot 2 binds cleanly at 0x022d8224 (RNum=2) and gets a brand-new shot_id! */
    bind_frame1(s2_f1, XPP_BKT_FILM_DRIVE, 2u, 2u);
    assert(pending_plan.valid == 0u);
    uint32_t sid2 = 0u;
    assert(FM_Development_bracketShotInfo(2u, &sid2) == 4u && sid2 != 0u && sid2 != sid1);
    assert(FM_Development_bracketShotInfo(1u, &sid1_late) == 4u && sid1_late == sid1);

    /* Shot 3 reuses RNum=1 after queue drains -> overwrites slot 1 with a fresh shot_id! */
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    uint32_t sid3 = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid3) == 4u && sid3 != sid1 && sid3 != sid2);
}

/* Back-to-back race (b): Shot 1 is Custom BKT (RAF skipped on frame 2), then Shot 2 switches
 * to stock FILM SIMULATION BKT and allocates handles BEFORE Shot 1's frame 2 JPEG writes.
 * Shot 1's frame 2 JPEG MUST still see JpgRawMode == 0, and Shot 2 MUST bind as stock! */
static void test_back_to_back_custom_then_stock_film_bkt(void)
{
    char fake_bk[64];
    char err = 9;
    const int8_t two[5] = { 0, 1, -1, -1, -1 };
    unsigned char s2_f1[REQ_SIZE];
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;

    /* Shot 1: Custom BKT (RNum=1, 3 frames), skips .RAF on frame 2 */
    set_plan(true, 5, two);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    bkt_clone_first();
    bkt_clone_rest();
    assert(bkt_media_write(slot_reqs[1], 2u, fake_bk + XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, &err) == 1u);
    assert(media_skip_calls == 1u && media_write_calls == 0u);

    /* Shot 2: user switches to stock FILM SIMULATION BKT and allocates handles BEFORE
     * Shot 1's frame 2 JPEG writes! */
    set_plan(false, 5, two);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 3u);
    assert(pending_plan.valid == 1u && pending_plan.on == 0u);

    /* Shot 1's frame 2 JPEG still sees JpgRawMode == 0 (never copies unwritten RAF name)! */
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    assert(FM_Development_bracketShotInfo(1u, 0) == 3u);

    /* Shot 2 binds at 0x022d8224 (RNum=2) as stock (on == 0, shot_id == 0):
     * keeps stock frame 1 film and writes all .RAFs normally, while Shot 1 stays intact! */
    bind_frame1(s2_f1, XPP_BKT_FILM_DRIVE, 2u, 2u);
    assert(FM_Development_bracketFrame1FilmCheck(s2_f1) == 0);
    assert(FM_Development_bracketShotInfo(2u, 0) == 0u);
    assert(FM_Development_bracketJpgRawMode(s2_f1) == 2u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);

    /* Even if a later non-BKT single shot reuses RNum=1, 0x022d8224 clears slot 1 cleanly! */
    bind_frame1(slot_reqs[0], 0u, 2u, 1u);
    assert(FM_Development_bracketShotInfo(1u, 0) == 0u);
}

/* Back-to-back race (c): Shot 1 is C1+only-C1 (1 frame), then Shot 2 turns mode dial to M
 * (multi-frame, 6 frames) and allocates handles BEFORE Shot 1 finishes post-processing.
 * Shot 1 MUST stay 1 frame (IsSingleRawBkt == 0, ShotInfo == 1) through completion, and
 * Shot 2 MUST bind cleanly as 6-frame multi-frame! */
static void test_back_to_back_c1_single_then_m_multiframe(void)
{
    const int8_t only_c1[5] = { 0, -1, -1, -1, -1 };
    const int8_t five[5]    = { 0, 1, 2, 3, 4 };
    reset_shot_state();
    saved[XPP_BKT_PROP_RAW_MODE][0] = 2u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;

    /* Shot 1: C1 + [C1] -> 1 frame (RNum=1) */
    stub_active_bank = 0u;
    set_plan(true, 5, only_c1);
    assert(FM_Development_bracketRfrCount(0u) == 1u);
    assert(FM_Development_bracketShotCount(6u) == 1u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 0u);
    uint32_t sid1 = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1) == 1u && sid1 != 0u);

    /* User switches to M with 5 profiles and Shot 2 allocates handles BEFORE Shot 1 finishes! */
    stub_active_bank = 6u;
    set_plan(true, 5, five);
    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 6u);
    assert(pending_plan.valid == 1u && pending_plan.total_frames == 6u);

    /* Shot 1's late post-processing still sees 1 frame (IsSingleRawBkt == 0, ShotInfo == 1)! */
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 0u);
    uint32_t sid1_check = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1_check) == 1u && sid1_check == sid1);
    assert(pending_plan.valid == 1u);

    /* Shot 2 binds at 0x022d8224 (RNum=2) and runs cleanly as a 6-frame shot! */
    cur_slot_idx = 0u;
    clone_calls = 0u;
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 2u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    bkt_clone_first();
    bkt_clone_rest();
    assert(clone_calls == 5u);
    uint32_t sid2 = 0u;
    assert(FM_Development_bracketShotInfo(2u, &sid2) == 6u && sid2 != sid1);
}

/* Non-bracket ring collision hardening: bracket shot rnum=1 is still saving when an ordinary
 * non-bracket shot arrives at rnum=17 (17 & 15 == 1). rnum=17 MUST NOT evict rnum=1; a later
 * non-bracket shot with recycled rnum=1 (e->rnum == 1) MUST clear slot 1 cleanly. */
static void test_non_bracket_ring_collision_preserves_active_shot(void)
{
    const int8_t two[5] = { 0, 1, -1, -1, -1 };
    unsigned char other[REQ_SIZE];
    reset_shot_state();
    stub_active_bank = 6u;
    saved[XPP_BKT_PROP_RAW_MODE][6] = 2u;
    set_plan(true, 5, two);

    assert(FM_Development_bracketRfrCount(0u) == 3u);
    assert(FM_Development_bracketShotCount(6u) == 3u);
    bind_frame1(slot_reqs[0], XPP_BKT_FILM_DRIVE, 2u, 1u);
    bkt_clone_first();
    bkt_clone_rest();
    uint32_t sid1 = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1) == 3u && sid1 != 0u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);

    /* Ordinary non-bracket shot rnum=17 shares slot 1 (17 & 15 == 1): must NOT evict rnum=1! */
    bind_frame1(other, 0u, 2u, 17u);
    uint32_t sid1_after = 0u;
    assert(FM_Development_bracketShotInfo(1u, &sid1_after) == 3u && sid1_after == sid1);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 0u);
    assert(FM_Development_bracketIsSingleRawBkt(slot_reqs[0]) == 1u);
    assert(FM_Development_bracketShotInfo(17u, 0) == 0u);

    /* Later ordinary non-bracket shot with recycled rnum=1 (e->rnum == 1): clears slot 1! */
    bind_frame1(other, 0u, 2u, 1u);
    uint32_t sid_cleared = 99u;
    assert(FM_Development_bracketShotInfo(1u, &sid_cleared) == 0u && sid_cleared == 0u);
    assert(FM_Development_bracketJpgRawMode(slot_reqs[1]) == 2u);
}

int main(void)
{
    init_tables();
    test_dedup_and_1frame_fallback();
    test_clone_iq_wb_and_signed_fields();
    test_automatic_single_raf_and_handles();
    test_race_bkt_off_between_raf_skip_and_jpg_write();
    test_race_dial_to_listed_or_raw_only_cmode_midshot();
    test_race_start_1handle_dial_to_m_before_clone();
    test_race_bkt_on_during_stock_film_bkt_shot();
    test_back_to_back_same_settings_after_recc_done();
    test_back_to_back_custom_then_stock_film_bkt();
    test_back_to_back_c1_single_then_m_multiframe();
    test_non_bracket_ring_collision_preserves_active_shot();
    return 0;
}
