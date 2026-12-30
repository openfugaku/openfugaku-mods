/* FM_Development_setBracketSettings on the X-Processor 4 (../../include/fm_development.h).
 *
 * Shared XP4 development-bracketing engine driven purely by target capability macros
 * (no body-name checks):
 *  - Base (fixed 3-frame bodies): intercepts frame 1..3 film stores and applies each selected
 *    C-bank's film + IQ fields (+ DR100..DR400 when XPP_BKT_DRANGE_PROPERTY is declared).
 *  - XPP_BKT_HAS_WB: applies each C-bank's White Balance mode, calibrated RGB gains (AWB /
 *    preset / underwater / Custom 1..3 / Kelvin) and per-mode WB Shift R/B.
 *  - XPP_BKT_HAS_DYNAMIC_FRAMES: immutable per-shot plan snapshotted once at handle
 *    allocation (RfrCount / ShotCount) and bound by RNum on Frame 1; dynamic
 *    1..(1 + XPP_BKT_MAX_LATER) frame counts, active C-bank and duplicate-slot deduplication,
 *    dynamic extra metadata handle allocation past the 3-slot prealloc array, dynamic RNum
 *    broadcast loop bounds, and safe 1-frame fallback (RAW ONLY and active-only via
 *    single-RAW-bkt predicate returning 0 without mutating REQ_DRIVE).
 *  - XPP_BKT_HAS_SINGLE_RAF: automatically skips duplicate .RAF media writes on cloned frames
 *    (CNum >= 2) in RAW+JPEG mode via stock's no-write completion notifier (no user toggle),
 *    driven strictly from the shot's RNum snapshot. */
#include "x70mod.h"
#include "../../include/fm_development.h"
#if (defined(XPP_BKT_HAS_DYNAMIC_FRAMES) || defined(XPP_BKT_HAS_SINGLE_RAF)) && !defined(FM_HOST_TEST)
#include "fm_hook.h"
#endif

#ifndef XPP_BKT_CUSTOM_SLOTS
#define XPP_BKT_CUSTOM_SLOTS 7u
#endif
#ifndef XPP_BKT_MAX_LATER
#define XPP_BKT_MAX_LATER 2u
#endif

enum {
    SAVED_BANK = 0,
    CUSTOM_SETTINGS = XPP_BKT_CUSTOM_SLOTS,
    CONVERSION_ROWS = 64,
    STORED_CODE = 0,
    DEVELOPER_CODE = 2,
    CONV_HOLE = 0x7ffffffeu,
    NO_DEVELOPER_CODE = (-2147483647 - 1),
    FILM_AUTO = 0xff,
    DR100 = 1,
    DR400 = 3,
    PLAN_ON_BIT = 1u << 0,
    PLAN_COUNT_SHIFT = 1u,
    PLAN_COUNT_MASK = 0x7u,
};

struct bracket_field {
    unsigned short property, offset;
};

#define BRACKET_FIELD(property, offset) {property, offset},
static const struct bracket_field fields[] = {XPP_BKT_FIELDS(BRACKET_FIELD)};
#undef BRACKET_FIELD

#ifdef XPP_BACKUP_GET_COPY_ARGUMENT
/* The body's backup_get takes a fifth argument, the copy C1..CN are read from (AUTO UPDATE SETTING keeps two);
 * stock's four-argument entry passes the one in use. */
#define backup_get backup_get_by_profile
#endif
extern int backup_get(unsigned int property, unsigned int bank, unsigned int kind,
                      unsigned int context);
extern const unsigned int *const setp_conv_tables[];
/* Indirect call: the region the card's layout gives this code may be out of BL reach. */
static int (*volatile read_setting)(unsigned int, unsigned int, unsigned int, unsigned int) = backup_get;

/* The settings packed as one 64-bit word:
 *   bit 0     : on
 *   bits 1..3 : count (0..FM_BRACKET_MAX_LATER)
 *   bits 8..47: 5 x int8_t later[0..4] (0..CUSTOM_SETTINGS-1 or FM_BRACKET_SHOT_SETTINGS)
 * The UI task writes `planned`; each shot snapshots it once at admission/frame 1. */
static X70_SHARED uint64_t planned;
#ifndef XPP_BKT_HAS_DYNAMIC_FRAMES
static X70_SHARED uint64_t shot;
#endif

/* Diagnostics:
 *   Fixed-frame bodies: [0]=film stores, [1]=frames developed with settings,
 *                       [2]=last such frame, [3]=custom setting + 1 (0: shot settings).
 *   Dynamic-frame bodies: [0]=shots, [1]=clones applied, [2]=extra handles alloc'd,
 *                         [3]=last total frames. */
X70_SHARED volatile unsigned int FM_Development_bracketProbe[4];

static uint64_t pack_plan(struct FM_BracketSettings settings)
{
    unsigned int count = settings.count;
    if (count > FM_BRACKET_MAX_LATER)
        count = FM_BRACKET_MAX_LATER;
    uint64_t word = (settings.on ? (uint64_t)PLAN_ON_BIT : 0ull) |
                    ((uint64_t)(count & PLAN_COUNT_MASK) << PLAN_COUNT_SHIFT);
    for (unsigned int i = 0; i < FM_BRACKET_MAX_LATER; ++i) {
        int8_t v = i < count ? settings.later[i] : (int8_t)FM_BRACKET_SHOT_SETTINGS;
        word |= ((uint64_t)(uint8_t)v) << (8u + i * 8u);
    }
    return word;
}

static inline int8_t plan_later(uint64_t word, unsigned int index)
{
    return (int8_t)(uint8_t)((word >> (8u + index * 8u)) & 0xffu);
}

static inline unsigned int plan_count(uint64_t word)
{
    unsigned int c = (unsigned int)((word >> PLAN_COUNT_SHIFT) & PLAN_COUNT_MASK);
    return c > XPP_BKT_MAX_LATER ? XPP_BKT_MAX_LATER : c;
}

void FM_Development_setBracketSettings(struct FM_BracketSettings settings)
{
    __atomic_store_n(&planned, pack_plan(settings), __ATOMIC_RELAXED);
}

/* Pure shared policy helper (also host-tested directly): given a packed plan, the camera's
 * active C-bank (0..CUSTOM_SETTINGS-1, or >= CUSTOM_SETTINGS for M/A/S/P/Auto), and live
 * raw_mode (1 = RAW ONLY), collects deduplicated extra C-banks into `out_banks`.
 * Returns 1 when Custom BKT is active (even if *out_count == 0 for RAW ONLY or active-bank
 * deduplication -> safe 1-frame shot); returns 0 when Custom BKT is OFF (stock 3-frame BKT). */
int FM_Development_bracketCollectPlan(uint64_t word, unsigned int active_bank, int raw_mode,
                                      unsigned char *out_banks, unsigned int *out_count)
{
    unsigned int n = 0;
    if (!(word & PLAN_ON_BIT)) {
        if (out_count) *out_count = 0;
        return 0;
    }
    if (raw_mode == 1) {
        if (out_count) *out_count = 0;
        return 1;
    }
    unsigned int seen_mask = active_bank < CUSTOM_SETTINGS ? (1u << active_bank) : 0u;
    unsigned int count = plan_count(word);
    for (unsigned int i = 0; i < count; ++i) {
        int8_t slot = plan_later(word, i);
        if (slot >= 0 && (unsigned int)slot < CUSTOM_SETTINGS) {
            unsigned int bank = (unsigned int)slot;
            if (!(seen_mask & (1u << bank))) {
                seen_mask |= (1u << bank);
                if (out_banks) out_banks[n] = (unsigned char)bank;
                ++n;
            }
        }
    }
    if (out_count) *out_count = n;
    return 1;
}

int FM_Development_bracketActive(void)
{
    return (__atomic_load_n(&planned, __ATOMIC_RELAXED) & PLAN_ON_BIT) != 0;
}

static unsigned int stored(unsigned int property, unsigned int setting)
{
    return (unsigned int)read_setting(property, 0, SAVED_BANK, setting);
}

static int convert_code(unsigned int property, unsigned int code)
{
    const unsigned int *row = setp_conv_tables[property];
    if (!row) return NO_DEVELOPER_CODE;
    for (unsigned int i = 0; i < CONVERSION_ROWS && row[STORED_CODE] != 0xffffu; ++i, row += 4) {
        if (row[STORED_CODE] == code) {
            if (row[DEVELOPER_CODE] == CONV_HOLE) return NO_DEVELOPER_CODE;
            return (int)row[DEVELOPER_CODE];
        }
    }
    return NO_DEVELOPER_CODE;
}

static int developer_code(unsigned int property, unsigned int setting)
{
    return convert_code(property, stored(property, setting));
}

static void put(unsigned char *request, unsigned int offset, int value)
{
    if (value >= -128 && value <= 255)
        request[offset] = (unsigned char)(value & 0xff);
}

#if defined(XPP_BKT_HAS_WB) || defined(XPP_BKT_HAS_DYNAMIC_FRAMES) || defined(XPP_BKT_HAS_SINGLE_RAF)
static uint16_t read_u16(const unsigned char *p)
{
    uint16_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}
#endif

#ifdef XPP_BKT_HAS_WB
static int16_t read_s16(const unsigned char *p)
{
    int16_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

static void write_u16(unsigned char *p, uint16_t v)
{
    __builtin_memcpy(p, &v, sizeof v);
}

extern void reccf_wb_preset_gains(int32_t wb_code, int32_t iso_gain, uint16_t rgb[3]);
extern void reccf_wb_custom_gains(int32_t slot, int32_t movie, uint16_t *g, uint16_t *r,
                                  uint16_t *b, uint32_t *out6, uint32_t *out7);
extern void reccf_wb_kelvin_gains(uint16_t kelvin, int32_t iso_gain, uint16_t rgb[3],
                                  const void *table);

static void (*volatile fn_wb_preset)(int32_t, int32_t, uint16_t[3]) = reccf_wb_preset_gains;
static void (*volatile fn_wb_custom)(int32_t, int32_t, uint16_t *, uint16_t *, uint16_t *,
                                     uint32_t *, uint32_t *) = reccf_wb_custom_gains;
static void (*volatile fn_wb_kelvin)(uint16_t, int32_t, uint16_t[3], const void *) = reccf_wb_kelvin_gains;

static const uint16_t wb_shift_r_prop[14] = { XPP_BKT_WB_SHIFT_R_PROPS };
static const uint16_t wb_shift_b_prop[14] = { XPP_BKT_WB_SHIFT_B_PROPS };

static void apply_wb(unsigned char *request, unsigned int setting)
{
    int wb_mode = developer_code(XPP_BKT_PROP_WB_MODE, setting);
    if (wb_mode < 0 || wb_mode > 13)
        return;

    uint16_t rgb[3] = {
        read_u16(request + XPP_BKT_REQ_WB_R),
        read_u16(request + XPP_BKT_REQ_WB_G),
        read_u16(request + XPP_BKT_REQ_WB_B),
    };
    int32_t iso_gain = (int32_t)read_s16(request + XPP_BKT_REQ_WB_ISO_GAIN);
    unsigned char wb_code = 0;

    if (wb_mode <= 2) {
        unsigned int awb_idx = (unsigned int)wb_mode;
        const unsigned char *awb = request + XPP_BKT_REQ_AWB_GAINS + awb_idx * 6u;
        rgb[0] = read_u16(awb + 0);
        rgb[1] = read_u16(awb + 2);
        rgb[2] = read_u16(awb + 4);
        wb_code = 0;
    } else if (wb_mode <= 8) {
        wb_code = (unsigned char)(wb_mode + 2); /* 3..8 -> 5..10 */
        fn_wb_preset(wb_code, iso_gain, rgb);
    } else if (wb_mode == 9) {
        rgb[0] = read_u16(request + XPP_BKT_REQ_WB_UNDERWATER + 0);
        rgb[1] = read_u16(request + XPP_BKT_REQ_WB_UNDERWATER + 2);
        rgb[2] = read_u16(request + XPP_BKT_REQ_WB_UNDERWATER + 4);
        wb_code = 0x19;
    } else if (wb_mode <= 12) {
        uint16_t r = 0, g = 0, b = 0;
        fn_wb_custom(wb_mode, 0, &g, &r, &b, 0, 0);
        if (!r || !g || !b) {
            fn_wb_preset(5, iso_gain, rgb);
        } else {
            rgb[0] = r;
            rgb[1] = g;
            rgb[2] = b;
        }
        wb_code = (unsigned char)(wb_mode + 1); /* 10..12 -> 0xb..0xd */
    } else {
        unsigned int kelvin = stored(XPP_BKT_PROP_WB_KELVIN, setting);
        if (kelvin < 2500u || kelvin > 10000u)
            kelvin = 5500u;
        fn_wb_kelvin((uint16_t)kelvin, iso_gain, rgb, 0);
        write_u16(request + XPP_BKT_REQ_WB_KELVIN, (uint16_t)kelvin);
        wb_code = 0x22;
    }

    write_u16(request + XPP_BKT_REQ_WB_R, rgb[0]);
    write_u16(request + XPP_BKT_REQ_WB_G, rgb[1]);
    write_u16(request + XPP_BKT_REQ_WB_B, rgb[2]);
    request[XPP_BKT_REQ_WB_CODE] = wb_code;
    request[XPP_BKT_REQ_WB_MODE] = (unsigned char)wb_mode;

    int shift_r = convert_code(XPP_BKT_PROP_WB_SHIFT_R_CONV, stored(wb_shift_r_prop[wb_mode], setting));
    int shift_b = convert_code(XPP_BKT_PROP_WB_SHIFT_B_CONV, stored(wb_shift_b_prop[wb_mode], setting));
    if (shift_r != NO_DEVELOPER_CODE && shift_b != NO_DEVELOPER_CODE) {
        if (shift_r < -9) shift_r = -9;
        if (shift_r > 9) shift_r = 9;
        if (shift_b < -9) shift_b = -9;
        if (shift_b > 9) shift_b = 9;
        request[XPP_BKT_REQ_WB_SHIFT_R] = (unsigned char)(int8_t)shift_r;
        request[XPP_BKT_REQ_WB_SHIFT_B] = (unsigned char)(int8_t)shift_b;
    }
    request[XPP_BKT_REQ_APPLY_WB_SHIFT] = 1;
}
#endif

static void apply_setting(unsigned char *request, unsigned int setting)
{
    if (!request || setting >= CUSTOM_SETTINGS)
        return;
#ifdef XPP_BKT_FILM_CONVERT
    /* A setting stored with the film AUTO (the X-S10's mode dial position AUTO) names none: keep the shot's. */
    int film = developer_code(XPP_BKT_FILM_PROPERTY, setting);
    if (film != FILM_AUTO) put(request, XPP_BKT_REQUEST_FILM, film);
#else
    unsigned int film = stored(XPP_BKT_FILM_PROPERTY, setting);
    if (film <= XPP_BKT_FILM_LAST) request[XPP_BKT_REQUEST_FILM] = (unsigned char)film;
#endif
    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i)
        put(request, fields[i].offset, developer_code(fields[i].property, setting));
#ifdef XPP_BKT_DRANGE_PROPERTY
    /* AUTO keeps the shot's value: the frames share one exposure. */
    int dr = developer_code(XPP_BKT_DRANGE_PROPERTY, setting);
    if (dr >= DR100 && dr <= DR400) put(request, XPP_BKT_DRANGE_OFFSET, dr);
#endif
#ifdef XPP_BKT_HAS_WB
    apply_wb(request, setting);
#endif
}

#ifdef XPP_BKT_OTHER_FILM_MODES
/* Stock's UI makes the film PROVIA while the drive is FILM SIMULATION BKT, so the shot's request does not hold the
 * film the user chose. Read it where stock's own refresh of the film does; the record modes that keep their film in
 * another property keep the request's. */
extern unsigned int setp_get(unsigned int property, unsigned int index);
extern volatile unsigned char input_record_mode[];
static unsigned int (*volatile read_current)(unsigned int, unsigned int) = setp_get;

static void apply_current_film(unsigned char *request)
{
    unsigned int mode = input_record_mode[0];
    int film;
#define OTHER_FILM_MODES(first, last) if (mode >= (first) && mode <= (last)) return;
    XPP_BKT_OTHER_FILM_MODES(OTHER_FILM_MODES)
#undef OTHER_FILM_MODES
    film = convert_code(XPP_BKT_FILM_PROPERTY, read_current(XPP_BKT_FILM_PROPERTY, 0));
    if (film != FILM_AUTO) put(request, XPP_BKT_REQUEST_FILM, film);
}
#endif

#ifndef XPP_BKT_HAS_DYNAMIC_FRAMES
/* Fixed 3-frame path (e.g. X-T3 5.11): stock store `request film = film` of frame `frame` (1..3). */
void FM_Development_bracketFilm(unsigned char *record, unsigned int frame, unsigned int film)
{
    unsigned char *request = record + XPP_BKT_RECORD_REQUEST;
    uint64_t settings;
    int8_t slot;
    ++FM_Development_bracketProbe[0];
    if (frame == 1)
        __atomic_store_n(&shot, request[XPP_BKT_REQUEST_DRIVE] == XPP_BKT_FILM_DRIVE ?
                         __atomic_load_n(&planned, __ATOMIC_RELAXED) : 0ull, __ATOMIC_RELAXED);
    settings = __atomic_load_n(&shot, __ATOMIC_RELAXED);
    if (frame < 1 || frame > 3 || !(settings & PLAN_ON_BIT)) {
        request[XPP_BKT_REQUEST_FILM] = (unsigned char)film;
        return;
    }
    ++FM_Development_bracketProbe[1];
    FM_Development_bracketProbe[2] = frame;
    if (frame == 1) {
#ifdef XPP_BKT_OTHER_FILM_MODES
        apply_current_film(request);
#endif
        return;
    }
    slot = plan_later(settings, frame - 2u);
    FM_Development_bracketProbe[3] = slot >= 0 && (unsigned int)slot < CUSTOM_SETTINGS ? (unsigned int)slot + 1u : 0u;
    if (slot >= 0 && (unsigned int)slot < CUSTOM_SETTINGS) apply_setting(request, (unsigned int)slot);
}

unsigned int FM_Development_bracketShotInfo(uint32_t rnum, uint32_t *shot_id)
{
    (void)rnum;
    if (shot_id) *shot_id = 0u;
    return 0u;
}
#endif

#ifdef XPP_BKT_HAS_DYNAMIC_FRAMES
extern uint32_t setp_get_active_bank(void);
extern void reccf_clone_frame(void);
extern void reccf_clone_call_1(void);
extern void reccf_clone_call_2(void);
extern uint32_t reccf_rnum_count(uint32_t slot);
extern uint32_t reccf_cur_slot(uint32_t which);
extern uint32_t reccf_free_still_slots(void);
extern int32_t reccf_pool_free_count(uint32_t pool, uint32_t kind, uint32_t arg);
extern unsigned char *reccf_frame_req(uint32_t slot);
extern void reccf_bkt_free_slots_call(void);
extern uint32_t reccf_handle_alloc(uint32_t kind);
extern void reccf_handle_copy_header(uint32_t dst, uint32_t src, uint32_t move_18);
extern uint32_t reccf_handle_init_1(uint32_t h);
extern void *reccf_handle_get_1(uint32_t h);
extern void reccf_handle_copy_1(void *dst, void *src);
extern uint32_t reccf_handle_init_2(uint32_t h);
extern void *reccf_handle_get_2(uint32_t h);
extern void reccf_handle_copy_2(void *dst, void *src);
extern uint32_t reccf_handle_init_3(uint32_t h);
extern void *reccf_handle_get_3(uint32_t h);
extern void reccf_handle_copy_3(void *dst, void *src);
extern uint32_t reccf_handle_init_4(uint32_t h);
extern uint32_t *reccf_handle_get_4(uint32_t h);
extern volatile uint32_t reccf_prealloc_handles[3];

static uint32_t (*volatile fn_active_bank)(void) = setp_get_active_bank;
static void (*volatile fn_clone_frame)(void) = reccf_clone_frame;
static uint32_t (*volatile fn_rnum_count)(uint32_t) = reccf_rnum_count;
static uint32_t (*volatile fn_cur_slot)(uint32_t) = reccf_cur_slot;
static uint32_t (*volatile fn_free_still_slots)(void) = reccf_free_still_slots;
static int32_t (*volatile fn_pool_free)(uint32_t, uint32_t, uint32_t) = reccf_pool_free_count;
static unsigned char *(*volatile fn_frame_req)(uint32_t) = reccf_frame_req;
static uint32_t (*volatile fn_handle_alloc)(uint32_t) = reccf_handle_alloc;
static void (*volatile fn_handle_copy_header)(uint32_t, uint32_t, uint32_t) = reccf_handle_copy_header;
static uint32_t (*volatile fn_h_init_1)(uint32_t) = reccf_handle_init_1;
static void *(*volatile fn_h_get_1)(uint32_t) = reccf_handle_get_1;
static void (*volatile fn_h_copy_1)(void *, void *) = reccf_handle_copy_1;
static uint32_t (*volatile fn_h_init_2)(uint32_t) = reccf_handle_init_2;
static void *(*volatile fn_h_get_2)(uint32_t) = reccf_handle_get_2;
static void (*volatile fn_h_copy_2)(void *, void *) = reccf_handle_copy_2;
static uint32_t (*volatile fn_h_init_3)(uint32_t) = reccf_handle_init_3;
static void *(*volatile fn_h_get_3)(uint32_t) = reccf_handle_get_3;
static void (*volatile fn_h_copy_3)(void *, void *) = reccf_handle_copy_3;
static uint32_t (*volatile fn_h_init_4)(uint32_t) = reccf_handle_init_4;
static uint32_t *(*volatile fn_h_get_4)(uint32_t) = reccf_handle_get_4;

enum {
    SHOT_RING_SIZE = 16,
    SHOT_RING_MASK = SHOT_RING_SIZE - 1,
};

struct bracket_shot_plan {
    uint32_t rnum;
    uint32_t shot_id;
    uint8_t valid;
    uint8_t on;           /* 1 = Custom Settings BKT, 0 = stock FILM SIMULATION BKT / non-BKT */
    uint8_t count;        /* 0..XPP_BKT_MAX_LATER extra frames */
    uint8_t total_frames; /* on ? (1 + count) : (drive == 6 ? 3 : 0) */
    uint8_t raw_only;     /* 1 if RAW ONLY at admission or Frame 1 */
    uint8_t banks[XPP_BKT_MAX_LATER];
};

static struct bracket_shot_plan pending_plan;
static struct bracket_shot_plan shot_ring[SHOT_RING_SIZE];
static uint32_t next_shot_id;
static unsigned char clone_handled_custom;

static uint32_t read_u32(const unsigned char *p)
{
    uint32_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

static int live_raw_mode(void)
{
    unsigned int bank = fn_active_bank();
    return developer_code(XPP_BKT_PROP_RAW_MODE, bank);
}

static struct bracket_shot_plan snapshot_live_plan(void)
{
    struct bracket_shot_plan plan;
    unsigned int count = 0u;
    int raw_mode = live_raw_mode();
    uint64_t word = __atomic_load_n(&planned, __ATOMIC_RELAXED);
    for (unsigned int i = 0; i < XPP_BKT_MAX_LATER; ++i)
        plan.banks[i] = 0u;
    int on = FM_Development_bracketCollectPlan(word, fn_active_bank(), raw_mode,
                                               plan.banks, &count);
    plan.rnum = 0u;
    plan.shot_id = 0u;
    plan.valid = 1u;
    plan.on = (uint8_t)(on ? 1u : 0u);
    plan.count = (uint8_t)(on ? count : 0u);
    plan.total_frames = (uint8_t)(on ? (1u + count) : 3u);
    plan.raw_only = (uint8_t)(raw_mode == 1 ? 1u : 0u);
    return plan;
}

static const struct bracket_shot_plan *shot_lookup(uint32_t rnum)
{
    const struct bracket_shot_plan *e = &shot_ring[rnum & SHOT_RING_MASK];
    return (e->valid && e->rnum == rnum) ? e : 0;
}

static const struct bracket_shot_plan *shot_lookup_req(const unsigned char *req)
{
    return req ? shot_lookup(read_u32(req + XPP_BKT_REQ_RNUM)) : 0;
}

static uint32_t alloc_shot_id(void)
{
    ++next_shot_id;
    if (!next_shot_id)
        ++next_shot_id;
    return next_shot_id;
}

/* Single bind point for every shot (called from Frame 1's RNum assignment at 0x022d8224):
 * consumes pending_plan (captured at handle allocation) into shot_ring[rnum & 15] with a
 * fresh monotonic shot_id. A non-bracket shot clears slot `rnum & 15` only when `e->rnum == rnum`
 * so an ordinary shot with a colliding ring index (e.g. rnum 17 vs 1) never evicts an active
 * bracket shot that is still saving, while a recycled rnum clears cleanly. Stock FILM SIMULATION
 * BKT overwrites the slot with on = 0. Every other hook is strictly read-only. */
void FM_Development_bracketBindShot(const unsigned char *req, uint32_t rnum)
{
    struct bracket_shot_plan *e = &shot_ring[rnum & SHOT_RING_MASK];
    if (!req || req[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE) {
        if (e->valid && e->rnum == rnum) {
            e->shot_id = 0u;
            e->valid = 0u;
            e->on = 0u;
            e->count = 0u;
            e->total_frames = 0u;
            e->raw_only = 0u;
        }
        pending_plan.valid = 0u;
        return;
    }
    if (pending_plan.valid) {
        *e = pending_plan;
        pending_plan.valid = 0u;
    } else {
        *e = snapshot_live_plan();
    }
    e->rnum = rnum;
    e->valid = 1u;
    if (e->on) {
        e->shot_id = alloc_shot_id();
        if (req[XPP_BKT_REQ_RAW_MODE] == 1u) {
            e->count = 0u;
            e->total_frames = 1u;
            e->raw_only = 1u;
        }
    } else {
        e->shot_id = 0u;
        e->count = 0u;
        e->total_frames = 3u;
        e->raw_only = 0u;
    }
}

unsigned int FM_Development_bracketShotInfo(uint32_t rnum, uint32_t *shot_id)
{
    const struct bracket_shot_plan *e = shot_lookup(rnum);
    if (!e || !e->on) {
        if (shot_id) *shot_id = 0u;
        return 0u;
    }
    if (shot_id) *shot_id = e->shot_id;
    return e->total_frames;
}

unsigned int FM_Development_bracketTotalFrames(void)
{
    return pending_plan.valid ? pending_plan.total_frames : snapshot_live_plan().total_frames;
}

int FM_Development_bracketFrame1FilmCheck(const unsigned char *req)
{
    if (!req || req[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE)
        return 0;
    const struct bracket_shot_plan *e = shot_lookup_req(req);
    return e && e->on ? 1 : 0;
}

uint32_t FM_Development_bracketShotCount(uint32_t drive)
{
    if (drive == XPP_BKT_FILM_DRIVE) {
        if (!pending_plan.valid)
            pending_plan = snapshot_live_plan();
        FM_Development_bracketProbe[3] = pending_plan.total_frames;
        return pending_plan.total_frames;
    }
    return 3u;
}

uint32_t FM_Development_bracketRfrCount(uint32_t sub_kind)
{
    if (sub_kind == 0u) {
        /* Handle allocation (RFR_GET) is the earliest per-shot admission point:
         * snapshot the shot's immutable plan once right here. */
        pending_plan = snapshot_live_plan();
        return pending_plan.total_frames < 3u ? pending_plan.total_frames : 3u;
    }
    return 3u;
}

uint32_t FM_Development_bracketAllocExtraHandle(void)
{
    uint32_t h0 = reccf_prealloc_handles[0];
    uint32_t h = fn_handle_alloc(1u);
    fn_handle_copy_header(h, h0, 0u);
    fn_h_init_1(h);
    fn_h_copy_1(fn_h_get_1(h), fn_h_get_1(h0));
    fn_h_init_2(h);
    fn_h_copy_2(fn_h_get_2(h), fn_h_get_2(h0));
    fn_h_init_3(h);
    fn_h_copy_3(fn_h_get_3(h), fn_h_get_3(h0));
    fn_h_init_4(h);
    *fn_h_get_4(h) = *fn_h_get_4(h0);
    ++FM_Development_bracketProbe[2];
    return h;
}

uint32_t FM_Development_bracketRawInfoLoopBound(uint32_t slot, uint32_t idx)
{
    (void)idx;
    uint32_t n = fn_rnum_count(slot);
    return n < 1u ? 1u : n;
}

uint32_t FM_Development_bracketReccDoneLoopBound(uint32_t slot, uint32_t idx)
{
    (void)idx;
    uint32_t n = fn_rnum_count(slot);
    return n < 1u ? 1u : n;
}

/* Safe 1-frame fallback: pure read-only lookup of this shot's bound snapshot. Returns 0 when
 * the shot collapsed to 1 frame (RAW ONLY, active-bank dedup, or all-empty slots) while
 * keeping request[REQ_DRIVE] == 6 intact (NEVER mutate REQ_DRIVE). */
uint32_t FM_Development_bracketIsSingleRawBkt(const unsigned char *req)
{
    if (!req || req[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE)
        return 1u;
    const struct bracket_shot_plan *e = shot_lookup_req(req);
    if (e && e->on && (e->raw_only || e->total_frames <= 1u))
        return 0u;
    return 1u;
}

static uint32_t bkt_free_slots_check(void)
{
    uint32_t free_slots = fn_free_still_slots();
    unsigned char *req = fn_frame_req(fn_cur_slot(0u));
    const struct bracket_shot_plan *e = (req && req[XPP_BKT_REQUEST_DRIVE] == XPP_BKT_FILM_DRIVE)
        ? shot_lookup_req(req) : 0;
    uint32_t need = e ? e->total_frames : FM_Development_bracketTotalFrames();
    if (need > 3u) {
        int32_t pool0 = fn_pool_free(0u, 4u, 0u);
        if (free_slots < need || pool0 < (int32_t)need)
            return 0u;
    }
    return free_slots;
}

static void bkt_clone_first(void)
{
    uint32_t f1_slot = fn_cur_slot(0u);
    unsigned char *f1 = fn_frame_req(f1_slot);

    if (!f1 || f1[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE) {
        clone_handled_custom = 0;
        fn_clone_frame();
        return;
    }

    const struct bracket_shot_plan *e = shot_lookup_req(f1);
    if (!e || !e->on) {
        clone_handled_custom = 0;
        fn_clone_frame();
        return;
    }

    clone_handled_custom = 1;
    ++FM_Development_bracketProbe[0];

    unsigned int count = e->raw_only ? 0u : e->count;
    if (count == 0u)
        return;

    /* Clone all extra frames first while Frame 1..k remain unmutated stock copies. */
    uint32_t clone_slots[XPP_BKT_MAX_LATER];
    for (unsigned int k = 0; k < count; ++k) {
        fn_clone_frame();
        clone_slots[k] = fn_cur_slot(0u);
    }
    for (unsigned int k = 0; k < count; ++k) {
        unsigned char *req = fn_frame_req(clone_slots[k]);
        if (req) {
            apply_setting(req, e->banks[k]);
            ++FM_Development_bracketProbe[1];
        }
    }
}

static void bkt_clone_rest(void)
{
    if (clone_handled_custom) {
        clone_handled_custom = 0;
        return;
    }
    fn_clone_frame();
}

#ifndef FM_HOST_TEST
FM_HOOK_BL(&reccf_bkt_free_slots_call, bkt_free_slots_check);
FM_HOOK_BL(&reccf_clone_call_1, bkt_clone_first);
FM_HOOK_BL(&reccf_clone_call_2, bkt_clone_rest);
#endif
#endif /* XPP_BKT_HAS_DYNAMIC_FRAMES */

#ifdef XPP_BKT_HAS_SINGLE_RAF
/* Automatic single-.RAF (no user toggle): skip duplicate .RAF media writes on cloned frames
 * (CNum >= 2) in RAW+JPEG mode via stock's no-write completion notifier without mutating FLAG 0x0f.
 * Pure read-only lookup of the shot's RNum snapshot so mid-shot changes never tear RAF vs JPEG. */
extern uint32_t reccf_media_write(unsigned char *req, uint32_t kind, void *ctx, char *err_out);
extern void reccf_media_skip_notify(void *bk_param, uint32_t err_code);
extern void reccf_media_write_call(void);

static uint32_t (*volatile fn_media_write)(unsigned char *, uint32_t, void *, char *) = reccf_media_write;
static void (*volatile fn_media_skip_notify)(void *, uint32_t) = reccf_media_skip_notify;

static int shot_skips_clone_raf(const unsigned char *req)
{
    if (!req || req[XPP_BKT_REQUEST_DRIVE] != XPP_BKT_FILM_DRIVE ||
        req[XPP_BKT_REQ_RAW_MODE] != 2u || read_u16(req + XPP_BKT_REQ_CNUM) < 2u)
        return 0;
    const struct bracket_shot_plan *e = shot_lookup_req(req);
    return e && e->on && !e->raw_only;
}

uint32_t FM_Development_bracketJpgRawMode(const unsigned char *req)
{
    if (!req)
        return 0u;
    if (shot_skips_clone_raf(req))
        return 0u;
    return req[XPP_BKT_REQ_RAW_MODE];
}

static uint32_t bkt_media_write(unsigned char *req, uint32_t kind, void *ctx, char *err_out)
{
    if (kind == 2u && shot_skips_clone_raf(req)) {
        if (ctx)
            fn_media_skip_notify((char *)ctx - XPP_BKT_MEDIA_CTX_TO_PARAM_OFF, 0u);
        if (err_out)
            *err_out = 0;
        return 1u;
    }
    return fn_media_write(req, kind, ctx, err_out);
}

#ifndef FM_HOST_TEST
FM_HOOK_BL(&reccf_media_write_call, bkt_media_write);
#endif
#endif /* XPP_BKT_HAS_SINGLE_RAF */
