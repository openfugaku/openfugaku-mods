/* X-H2 5.30: WRAP FOCUS POINT (ENABLE / DISABLE).
 *
 * Stock moves the focus area in 0x0132a73c(event, *x, *y, *edge, source), which calls
 * the move routine 0x0131ea80 at 0x0132aa68. When the area would leave the grid, the
 * routine writes the position at the opposite edge and sets *edge = 1 (0x0131ec00,
 * 0x0131ecc4, 0x0131ec34, 0x0131ece4). The handlers of the four straight directions
 * (0x02a959cc and its siblings, events 0x21..0x24) do not test the edge, and the commit
 * handler 0x02bbcdd8 stores the position it is given, so the area wraps to the opposite
 * edge. The diagonal handlers (0x02aaca84 and its siblings, events 0x25..0x28) test the
 * edge through 0x0132aa78 and do not move.
 *
 * X-M5 1.30 makes this a setting, WRAP FOCUS POINT with ENABLE and DISABLE
 * (UI_SETP_FOCUSPOINT_SELECT_CYCLIC, 0x8a3, read at 0x014200b8 in its move routine
 * 0x0141ffb4): with DISABLE, a move that leaves the grid keeps the position the area
 * had and sets the edge flag (0x01420288). X-H2 5.30 has no such setting: its setting
 * names go from UI_SETP_AFPOINTDISP (0x016647d8) straight to UI_SETP_FOCUSPOINT
 * (0x016647f0). DISABLE here does the same once the stock routine has returned. ENABLE
 * is stock.
 *
 * Only the focus area (bAfAreaX/Y, 0x0268045c) is hooked. The move routine's other keyed
 * caller, 0x02bcfa54 at 0x02bcfb7c, moves the custom white balance area
 * (tCWBArea.bAreaX, 0x02680ba0) and stays stock.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef int8_t   s8;
typedef uint32_t u32;
typedef uint64_t u64;

#define SITE_FOCUS_POINT_MOVE   0x0132aa68ul
#define OLD_FOCUS_POINT_MOVE    0x97ffd006u /* bl 0x0131ea80 */
#define XH2_FN_FOCUS_POINT_MOVE 0x0131ea80ul

/* Stock zero padding 0x031961a8..0x03197000; this slot follows the menu's 0x03196e10..0x03196e4f. */
#define FOCUS_POINT_TRAMP_ADDR    0x03196e50ul
#define FOCUS_POINT_TRAMP_SIZE    16ul
#define FOCUS_POINT_TRAMP_LDR_X16 0x58000050u
#define FOCUS_POINT_TRAMP_BR_X16  0xd61f0200u

enum {
    FOCUS_POINT_TRAMP_WRITTEN = 1,
    FOCUS_POINT_TRAMP_NOT_WRITABLE,
    FOCUS_POINT_TRAMP_SLOT_NOT_ZERO,
    FOCUS_POINT_TRAMP_ALREADY_WRITTEN,
    FOCUS_POINT_TRAMP_WRITE_FAILED,
};

/* ---- Exported state (inspectable over USB / tests) ---------------------- */
struct FM_FocusPoint {
    u32 installed;     /* +0x00 */
    u32 stop_at_edge;  /* +0x04: 1 = WRAP FOCUS POINT DISABLE */
    u32 moves;         /* +0x08: stock move calls seen */
    u32 stopped;       /* +0x0c: moves kept at the edge */
    FM_FocusPatchResult hook;
    FM_FocusPatchResult trampoline;
};

struct FM_FocusPoint FM_focusPoint;

int FM_focusPointMoveVeneer(int x, int y, u32 grid_w, u32 grid_h, u32 size_w, u32 size_h,
                            int dx, int dy, s8 *out_x, s8 *out_y, u32 *edge)
{
    typedef int (*move_fn)(int, int, u32, u32, u32, u32, int, int, s8 *, s8 *, u32 *);
    int result = ((move_fn)XH2_FN_FOCUS_POINT_MOVE)(x, y, grid_w, grid_h, size_w, size_h,
                                                    dx, dy, out_x, out_y, edge);
    FM_focusPoint.moves++;
    if (__atomic_load_n(&FM_focusPoint.stop_at_edge, __ATOMIC_ACQUIRE) != 0u &&
        ((dx | dy) & 0xff) != 0 && *edge == 1u) {
        *out_x = (s8)x;
        *out_y = (s8)y;
        FM_focusPoint.stopped++;
    }
    return result;
}

/* ---- Public menu getters / setters (wait-free) -------------------------- */

/* The menu value, in Fujifilm's order: 0 = ENABLE (wrap, stock), 1 = DISABLE (stop at the edge). */
int FM_FocusPoint_currentWrap(u32 context)
{
    (void)context;
    return __atomic_load_n(&FM_focusPoint.stop_at_edge, __ATOMIC_RELAXED) != 0u ? 1 : 0;
}

/* DISABLE takes effect only with the hook in place; without it the setting stays ENABLE. */
int FM_FocusPoint_applyWrap(u32 context, u32 value)
{
    (void)context;
    if (value > 1u)
        return 0;
    u32 stop = (value == 1u && FM_focusPoint.installed) ? 1u : 0u;
    u32 prev = __atomic_load_n(&FM_focusPoint.stop_at_edge, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_focusPoint.stop_at_edge, stop, __ATOMIC_RELEASE);
    return prev != stop;
}

static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == FOCUS_POINT_TRAMP_LDR_X16 && slot[1] == FOCUS_POINT_TRAMP_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

void FM_FocusPoint_start(void)
{
    if (FM_focusPoint.installed)
        return;

    FM_FocusPatchResult *tr = &FM_focusPoint.trampoline;
    const u64 veneer = (u64)(uintptr_t)&FM_focusPointMoveVeneer;
    volatile u32 *slot = (volatile u32 *)FOCUS_POINT_TRAMP_ADDR;
    const u64 page = FOCUS_POINT_TRAMP_ADDR & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = FOCUS_POINT_TRAMP_NOT_WRITABLE;
        return;
    }
    if (trampoline_matches(slot, veneer)) {
        tr->result = FOCUS_POINT_TRAMP_ALREADY_WRITTEN;
    } else {
        for (u32 w = 0u; w < 4u; ++w) {
            if (slot[w] != 0u) {
                tr->result = FOCUS_POINT_TRAMP_SLOT_NOT_ZERO;
                tr->word = slot[w];
                return;
            }
        }
        slot[0] = FOCUS_POINT_TRAMP_LDR_X16;
        slot[1] = FOCUS_POINT_TRAMP_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(FOCUS_POINT_TRAMP_ADDR, FOCUS_POINT_TRAMP_SIZE);
        tr->result = trampoline_matches(slot, veneer) ? FOCUS_POINT_TRAMP_WRITTEN
                                                      : FOCUS_POINT_TRAMP_WRITE_FAILED;
        if (tr->result != FOCUS_POINT_TRAMP_WRITTEN)
            return;
    }

    const FM_FocusPatchHook hook = {
        SITE_FOCUS_POINT_MOVE,
        FOCUS_POINT_TRAMP_ADDR,
        OLD_FOCUS_POINT_MOVE,
        1u, /* bl */
    };
    FM_FocusPatch_apply(&hook, &FM_focusPoint.hook);
    if (FM_focusPoint.hook.result == FM_FOCUS_PATCH_WRITTEN ||
        FM_focusPoint.hook.result == FM_FOCUS_PATCH_ALREADY_WRITTEN)
        FM_focusPoint.installed = 1u;
}
