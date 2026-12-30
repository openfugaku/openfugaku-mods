#include "fm_uilib_text.h"
#include "fm_late_hooks.h"
#include "x70_lifetime.h"
#include "resources_xp5_text_target.generated.h"

extern void FM_UilibText_width(void);
extern void FM_UilibText_height(void);
extern void FM_UilibText_pitch(void);
extern void FM_UilibText_utf16(void);

#define TEXT_FIELD(field) RESOURCES_XP5_TEXT_UILIB_TEXT_ ## field

const uintptr_t FM_UilibText_resume[] = {
    TEXT_FIELD(WIDTH) + 4, TEXT_FIELD(HEIGHT) + 4,
    TEXT_FIELD(PITCH) + 4, TEXT_FIELD(UTF16) + 4,
};
const unsigned int FM_UilibText_first = TEXT_FIELD(FIRST);
const uintptr_t FM_UilibText_layoutId = TEXT_FIELD(LAYOUT_ID);
#if RESOURCES_XP5_TEXT_UILIB_TEXT_BOUND_SITES_COUNT
/* Each bound site is `mov xN, #stock_last` (MOVZ, any register N) feeding a
 * compare that stock reads as "this ID is dynamic text". The window moves the
 * bound to the last reserved ID: the immediate is rewritten, the register kept. */
enum {
    MOVZ_X = 0xd2800000u, REGISTER_MASK = 0x1fu, IMMEDIATE_SHIFT = 5, IMMEDIATE_MASK = 0xffffu << IMMEDIATE_SHIFT,
};
_Static_assert(TEXT_FIELD(STOCK_LAST) <= 0xffffu && TEXT_FIELD(LAST) <= 0xffffu, "MOVZ immediate");
_Static_assert(TEXT_FIELD(LAST) >= TEXT_FIELD(STOCK_LAST), "the window only widens the stock bound");

static FM_LateWord boundSite(unsigned int i)
{
    const FM_LateWord edit = {
        TEXT_FIELD(BOUND_SITES)[i],
        MOVZ_X | TEXT_FIELD(STOCK_LAST) << IMMEDIATE_SHIFT, ~REGISTER_MASK,
        TEXT_FIELD(LAST) << IMMEDIATE_SHIFT, IMMEDIATE_MASK,
    };
    return edit;
}

static int widenBoundSites(void)
{
    for (unsigned int i = 0; i < TEXT_FIELD(BOUND_SITES_COUNT); ++i) {
        const FM_LateWord edit = boundSite(i);
        FM_LateHookResult result;
        FM_LateHook_applyWord(&edit, &result);
        if (result.result != FM_LateHookStatus_WRITTEN && result.result != FM_LateHookStatus_ALREADY_WRITTEN)
            return 0;
    }
    return 1;
}

/* Puts each bound back; 0 when one still holds the widened bound. */
static int restoreBoundSites(void)
{
    int restored = 1;
    for (unsigned int i = 0; i < TEXT_FIELD(BOUND_SITES_COUNT); ++i) {
        const FM_LateWord edit = boundSite(i);
        FM_LateHookResult result;
        FM_LateHook_restoreWord(&edit, &result);
        if (result.result == FM_LateHookStatus_NOT_WRITABLE || result.result == FM_LateHookStatus_WRITE_FAILED)
            restored = 0;
    }
    return restored;
}
#else
/* The body's stock bound already is its last reserved ID. */
_Static_assert(TEXT_FIELD(LAST) == TEXT_FIELD(STOCK_LAST), "a wider window names its bound sites");
static int widenBoundSites(void)
{
    return 1;
}

static int restoreBoundSites(void)
{
    return 1;
}
#endif

enum { CAPACITY = TEXT_FIELD(LAST) - TEXT_FIELD(FIRST) + 1 };
const uint16_t *FM_UilibText_table[CAPACITY];
unsigned int FM_UilibText_count;
enum { RESERVED = 1, SELECTS_LIST = 2, SELECTS_DETAIL = 4 };
static unsigned char flags[CAPACITY];
/* A reserved ID's list string is in the table, its detail string here. */
static const uint16_t *detail_table[CAPACITY];
static unsigned char selected; /* enum FM_UilibTextSet */
static const uint16_t empty[] = u"";

/* Linked records are also the SD card loader's restore list. */
const FM_LateHook FM_LateHook_deferred_text[] = {
    {TEXT_FIELD(WIDTH), (uintptr_t)FM_UilibText_width, 0xaa0003e1u, 0},
    {TEXT_FIELD(HEIGHT), (uintptr_t)FM_UilibText_height, 0xaa0003e1u, 0},
    {TEXT_FIELD(PITCH), (uintptr_t)FM_UilibText_pitch, 0xaa0003e1u, 0},
    {TEXT_FIELD(UTF16), (uintptr_t)FM_UilibText_utf16, 0xa9be7bfdu, 0},
};

enum { DEFERRED_COUNT = sizeof FM_LateHook_deferred_text / sizeof *FM_LateHook_deferred_text };

/* TEARDOWN: stock must not reach the region once it is freed. The getter
 * stubs resume stock through FM_UilibText_resume and answer from the table,
 * so every getter branch and every widened bound goes back to stock. A site
 * that holds neither the mod's word nor stock's is left alone. */
static int restoreText(void *context)
{
    (void)context;
    const int restored = restoreBoundSites();
    if (!FM_LateHook_restoreAll(FM_LateHook_deferred_text, DEFERRED_COUNT) || !restored)
        return X70_LIFETIME_BUSY;
    __atomic_store_n(&FM_UilibText_count, 0, __ATOMIC_RELEASE);
    return 0;
}

static int FM_UilibText_held;

/* The mods' menu code still runs between restoreText and the end of TEARDOWN,
 * and nothing would undo what it installs then. */
static int ready(void)
{
    return *(const volatile uint8_t *)(uintptr_t)TEXT_FIELD(READY) == 1 && !x70_lifetime_stopping();
}

/* Install the getters before the first ID becomes visible. Stock draw code treats an ID
 * above its own bound as no text: a body that reserves IDs above that bound widens the
 * checks here too, before any caption uses them. */
static int install(void)
{
    /* The undo is held before the first word changes, so TEARDOWN covers a
     * partial install too. */
    if (!FM_UilibText_held) {
        const int handle = x70_lifetime_hold(restoreText, 0);
        if (handle < 0)
            return -1;
        FM_UilibText_held = handle;
    }
    for (size_t i = 0; i < DEFERRED_COUNT; ++i) {
        FM_LateHookResult result;
        FM_LateHook_apply(&FM_LateHook_deferred_text[i], &result);
        if (result.result != FM_LateHookStatus_WRITTEN && result.result != FM_LateHookStatus_ALREADY_WRITTEN)
            return -1;
    }
    return widenBoundSites() ? 0 : -1;
}

unsigned int FM_UilibText_publish(const uint16_t *const *text, size_t count)
{
    if (!text || !count || count > CAPACITY || !ready())
        return 0;
    unsigned int used = __atomic_load_n(&FM_UilibText_count, __ATOMIC_ACQUIRE);
    for (unsigned int start = 0; start + count <= used; ++start) {
        size_t i = 0;
        while (i < count && !(flags[start + i] & RESERVED) && FM_UilibText_table[start + i] == text[i])
            ++i;
        if (i == count)
            return FM_UilibText_first + start;
    }
    if (count > CAPACITY - used || (!used && install()))
        return 0;
    for (size_t i = 0; i < count; ++i)
        FM_UilibText_table[used + i] = text[i];
    __atomic_store_n(&FM_UilibText_count, used + (unsigned int)count, __ATOMIC_RELEASE);
    return FM_UilibText_first + used;
}

unsigned int FM_UilibText_reserve(size_t count)
{
    if (!count || !ready())
        return 0;
    unsigned int used = __atomic_load_n(&FM_UilibText_count, __ATOMIC_ACQUIRE);
    if (count > CAPACITY - used || (!used && install()))
        return 0;
    for (size_t i = 0; i < count; ++i) {
        flags[used + i] = RESERVED;
        FM_UilibText_table[used + i] = detail_table[used + i] = empty;
    }
    __atomic_store_n(&FM_UilibText_count, used + (unsigned int)count, __ATOMIC_RELEASE);
    return FM_UilibText_first + used;
}

/* The slot of a handed-out ID, or CAPACITY. */
static unsigned int slot_of(uint64_t id)
{
    const uint64_t slot = id - FM_UilibText_first;
    return slot < __atomic_load_n(&FM_UilibText_count, __ATOMIC_ACQUIRE) ? (unsigned int)slot : CAPACITY;
}

void FM_UilibText_set(enum FM_UilibTextSet set, unsigned int id, const uint16_t *text)
{
    const unsigned int slot = slot_of(id);
    if (slot == CAPACITY || !(flags[slot] & RESERVED) || !text)
        return;
    /* The getter runs on another task: it must see the words first. */
    __atomic_store_n(set == FM_UilibTextSet_DETAIL ? &detail_table[slot] : &FM_UilibText_table[slot],
                     text, __ATOMIC_RELEASE);
}

void FM_UilibText_selects(unsigned int id, enum FM_UilibTextSet set)
{
    const unsigned int slot = slot_of(id);
    if (slot != CAPACITY)
        flags[slot] |= set == FM_UilibTextSet_DETAIL ? SELECTS_DETAIL : SELECTS_LIST;
}

const uint16_t *FM_UilibText_get(uint64_t id, unsigned int line)
{
    const unsigned int slot = slot_of(id);
    if (slot == CAPACITY || line)
        return 0;
    if (flags[slot] & (SELECTS_LIST | SELECTS_DETAIL))
        __atomic_store_n(&selected, flags[slot] & SELECTS_DETAIL ? FM_UilibTextSet_DETAIL
                                                                 : FM_UilibTextSet_LIST, __ATOMIC_RELAXED);
    const int detail = (flags[slot] & RESERVED) &&
        __atomic_load_n(&selected, __ATOMIC_RELAXED) == FM_UilibTextSet_DETAIL;
    return __atomic_load_n(detail ? &detail_table[slot] : &FM_UilibText_table[slot], __ATOMIC_ACQUIRE);
}

unsigned int FM_UilibText_find(const uint16_t *text)
{
    const unsigned int used = __atomic_load_n(&FM_UilibText_count, __ATOMIC_ACQUIRE);
    for (unsigned int i = 0; i < used; ++i)
        if (!(flags[i] & RESERVED) && FM_UilibText_table[i] == text)
            return FM_UilibText_first + i;
    return 0;
}

unsigned int FM_UilibText_available(void)
{
    return ready() ? CAPACITY - __atomic_load_n(&FM_UilibText_count, __ATOMIC_ACQUIRE) : 0;
}
