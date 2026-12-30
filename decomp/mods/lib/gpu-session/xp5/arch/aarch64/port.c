/* The kept GLES session on X-Processor 5 (fm_gpu_session.h, fm_gpu_session_port.h).
 *
 * Stock's VGLIB task composes one output at a time, under the display
 * task's lock, with one EGL display, one config and one OpenVG context for
 * the whole camera. Its routine for one output sets the clear color, clears,
 * paints the picture nodes, calls vgFinish, and copies the surface to the
 * output's memory with eglCopyBuffers. This part replaces two calls of that
 * routine, each with a thunk that makes stock's call and ours:
 *
 *   STOCK_COMPOSE_PAINT_SITE  the first call of the routine (the clear
 *       color), before anything is painted: FM_GpuSession_painting;
 *   STOCK_COMPOSE_COPY_SITE   the first call after vgFinish (a register
 *       write that prepares the copy): FM_GpuSession_painted, then the call.
 *
 * At both, stock's routine holds the output's surface in x22, its native
 * pixmap record in x21 and the output's width and height in w23 and w24.
 * The callee of each site is taken from the instruction word the site holds
 * (a BL), so no routine of stock's is named for them.
 *
 * The record's second word is the address of the output's color memory. A
 * surface without storage of its own (the session's pbuffer over an output)
 * takes, at its first make-current, the address the driver holds in one
 * word (STOCK_GRAPHICS_ALIAS_MEMORY_WORD), which stock's VGLIB sets when it
 * creates an output's surface; the session compares the two.
 *
 * Stock destroys its surfaces, its context and its display in one routine,
 * reached only when the camera is switched off. Its first call is replaced
 * too (STOCK_VGLIB_END_SITE): FM_GpuSession_stockEnding, then the call.
 *
 * The first sign of a power off is stock's own record of its keys: stock
 * clears the power switch's entry when it takes the switch's key event,
 * before it starts anything (STOCK_UI_KEY_DOWN(code) answers 1 while the
 * entry of UI_KEY_POWER is set; a read of one word). A record that never
 * showed the switch on tells nothing, so off is only said after on was
 * seen. Stock's display library counts its users (STOCK_DISPLAY_OPEN_COUNT);
 * its end takes the count to 0 under the display lock before it asks the
 * composing task for the routine above. Either sign holds for good.
 *
 * The driver's memory is read, never taken: the graphics pool's block list
 * (nodes of 0x38 bytes in one array: the next node at +0x08, a block's
 * bytes at +0x30, 1 at +0x34 while it is free) and the C heap's break and
 * top piece. Both are read without the driver's locks, from any task: every
 * link is checked to lie in the node array, so a list read while the driver
 * changes it gives a wrong number at worst.
 *
 * The EGL and GL routines are found by name in the firmware's graphics name
 * table (STOCK_GRAPHICS_NAMES: pairs of name and routine), the same table
 * the GLES calls of fm_gles.h are bound from. EGL's binding is one for the
 * whole camera (not per task), so the session's close may run on another
 * task under the same lock. No floating point here; the client's drawing
 * may use it (the kernel keeps the registers of stock's tasks). */
#include <stdint.h>
#include "x70mod.h"
#include "fm_gles.h"
#include "fm_tasks.h"
#include "x70_timer_clock.h"
#include "../../../include/fm_gpu_session_port.h"
#include "gpu_session_xp5_target.generated.h"

#define PAINT_SITE GPU_SESSION_XP5_STOCK_COMPOSE_PAINT_SITE
#define PAINT_WORD GPU_SESSION_XP5_STOCK_COMPOSE_PAINT_WORD
#define COPY_SITE GPU_SESSION_XP5_STOCK_COMPOSE_COPY_SITE
#define COPY_WORD GPU_SESSION_XP5_STOCK_COMPOSE_COPY_WORD
#define STOCK_LOCK GPU_SESSION_XP5_STOCK_IMAGE_LOCK
#define STOCK_UNLOCK GPU_SESSION_XP5_STOCK_IMAGE_UNLOCK
#define HANDLE_OFFSET GPU_SESSION_XP5_STOCK_IMAGE_HANDLE_OFFSET
#define STOCK_EGL_DISPLAY GPU_SESSION_XP5_STOCK_VGLIB_EGL_DISPLAY
#define NAME_TABLE GPU_SESSION_XP5_STOCK_GRAPHICS_NAMES
#define NAME_COUNT GPU_SESSION_XP5_STOCK_GRAPHICS_NAME_COUNT
#define PAGE_COUNT GPU_SESSION_XP5_STOCK_PAGE_COUNT
#define END_SITE GPU_SESSION_XP5_STOCK_VGLIB_END_SITE
#define END_WORD GPU_SESSION_XP5_STOCK_VGLIB_END_WORD
#define ALIAS_WORD GPU_SESSION_XP5_STOCK_GRAPHICS_ALIAS_MEMORY_WORD
#define POOL_LIST GPU_SESSION_XP5_STOCK_GRAPHICS_POOL_LIST
#define POOL_NODES GPU_SESSION_XP5_STOCK_GRAPHICS_POOL_NODES
#define POOL_NODES_END GPU_SESSION_XP5_STOCK_GRAPHICS_POOL_NODES_END
#define HEAP_BREAK_WORD GPU_SESSION_XP5_STOCK_HEAP_BREAK_WORD
#define HEAP_TOP_WORD GPU_SESSION_XP5_STOCK_HEAP_TOP_WORD
#define HEAP_FIRST GPU_SESSION_XP5_STOCK_HEAP_FIRST
#define HEAP_LIMIT GPU_SESSION_XP5_STOCK_HEAP_LIMIT
#define KEY_DOWN GPU_SESSION_XP5_STOCK_UI_KEY_DOWN
#define KEY_POWER GPU_SESSION_XP5_UI_KEY_POWER
#define OPEN_COUNT GPU_SESSION_XP5_STOCK_DISPLAY_OPEN_COUNT
enum { POOL_NODE_BYTES = 0x38, POOL_NODE_NEXT = 0x08, POOL_NODE_SIZE = 0x30, POOL_NODE_FREE = 0x34 };

/* The routine a BL at `site` calls. */
#define BL_TARGET(site, word) \
    ((unsigned long)(site) + (unsigned long)(((long)((word) & 0x03ffffffu) ^ 0x02000000l) - 0x02000000l) * 4ul)
_Static_assert((PAINT_WORD & 0xfc000000u) == 0x94000000u, "the paint site holds a BL");
_Static_assert((COPY_WORD & 0xfc000000u) == 0x94000000u, "the copy site holds a BL");
_Static_assert((END_WORD & 0xfc000000u) == 0x94000000u, "the end site holds a BL");

typedef void *ptr;
enum {
    E_GET_ERROR, E_QUERY_API, E_BIND_API, E_CURRENT_CONTEXT, E_CURRENT_SURFACE, E_CURRENT_DISPLAY,
    E_CHOOSE, E_QUERY_SURFACE, E_CREATE_CONTEXT, E_DESTROY_CONTEXT, E_PBUFFER, E_CLIENT_BUFFER,
    E_DESTROY_SURFACE, E_MAKE_CURRENT, G_FINISH,
    E_COUNT
};
static const char *const names[E_COUNT] = {
    "eglGetError", "eglQueryAPI", "eglBindAPI", "eglGetCurrentContext", "eglGetCurrentSurface",
    "eglGetCurrentDisplay", "eglChooseConfig", "eglQuerySurface", "eglCreateContext",
    "eglDestroyContext", "eglCreatePbufferSurface", "eglCreatePbufferFromClientBuffer",
    "eglDestroySurface", "eglMakeCurrent", "glFinish",
};
static uintptr_t routines[E_COUNT];
/* 0 not looked up, 1 every routine found, 2 one is missing. */
static uint32_t found;
/* What the name walk missed, for a dump: bit j for names[j], and bit 31 for
 * the calls of fm_gles.h. */
uint32_t FM_GpuSessionXp5_missing;

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int FM_GpuSessionPort_available(void)
{
    const uint64_t *table = (const uint64_t *)(uintptr_t)NAME_TABLE;
    unsigned int i, j;
    if (found)
        return found == 1;
    FM_GpuSessionXp5_missing = 0;
    for (j = 0; j < E_COUNT; ++j) {
        routines[j] = 0;
        for (i = 0; i < NAME_COUNT; ++i)
            if (same((const char *)(uintptr_t)table[2 * i], names[j])) {
                routines[j] = (uintptr_t)table[2 * i + 1];
                break;
            }
        if (!routines[j]) FM_GpuSessionXp5_missing |= 1u << j;
    }
    if (!FM_Gles_ready() && FM_Gles_bind((const struct FM_GlesName *)(uintptr_t)NAME_TABLE, NAME_COUNT))
        FM_GpuSessionXp5_missing |= 1u << 31;
    found = FM_GpuSessionXp5_missing ? 2 : 1;
    return found == 1;
}

ptr FM_GpuSessionPort_display(void)
{
    return *(ptr *)(uintptr_t)STOCK_EGL_DISPLAY;
}

uint32_t FM_GpuSessionPort_eglError(void)
{
    return ((uint32_t (*)(void))routines[E_GET_ERROR])();
}

uint32_t FM_GpuSessionPort_queryApi(void)
{
    return ((uint32_t (*)(void))routines[E_QUERY_API])();
}

uint32_t FM_GpuSessionPort_bindApi(uint32_t api)
{
    return ((uint32_t (*)(uint32_t))routines[E_BIND_API])(api);
}

ptr FM_GpuSessionPort_currentContext(void)
{
    return ((ptr (*)(void))routines[E_CURRENT_CONTEXT])();
}

ptr FM_GpuSessionPort_currentSurface(int32_t which)
{
    return ((ptr (*)(int32_t))routines[E_CURRENT_SURFACE])(which);
}

ptr FM_GpuSessionPort_currentDisplay(void)
{
    return ((ptr (*)(void))routines[E_CURRENT_DISPLAY])();
}

uint32_t FM_GpuSessionPort_chooseConfig(ptr display, const int32_t *attributes, ptr *config,
                                        int32_t size, int32_t *count)
{
    return ((uint32_t (*)(ptr, const int32_t *, ptr *, int32_t, int32_t *))routines[E_CHOOSE])(
        display, attributes, config, size, count);
}

uint32_t FM_GpuSessionPort_querySurface(ptr display, ptr surface, int32_t attribute, int32_t *value)
{
    return ((uint32_t (*)(ptr, ptr, int32_t, int32_t *))routines[E_QUERY_SURFACE])(
        display, surface, attribute, value);
}

ptr FM_GpuSessionPort_createContext(ptr display, ptr config, ptr share, const int32_t *attributes)
{
    return ((ptr (*)(ptr, ptr, ptr, const int32_t *))routines[E_CREATE_CONTEXT])(
        display, config, share, attributes);
}

uint32_t FM_GpuSessionPort_destroyContext(ptr display, ptr context)
{
    return ((uint32_t (*)(ptr, ptr))routines[E_DESTROY_CONTEXT])(display, context);
}

ptr FM_GpuSessionPort_createPbuffer(ptr display, ptr config, const int32_t *attributes)
{
    return ((ptr (*)(ptr, ptr, const int32_t *))routines[E_PBUFFER])(display, config, attributes);
}

ptr FM_GpuSessionPort_createPbufferFromClientBuffer(ptr display, uint32_t type, ptr buffer,
                                                    ptr config, const int32_t *attributes)
{
    return ((ptr (*)(ptr, uint32_t, ptr, ptr, const int32_t *))routines[E_CLIENT_BUFFER])(
        display, type, buffer, config, attributes);
}

uint32_t FM_GpuSessionPort_destroySurface(ptr display, ptr surface)
{
    return ((uint32_t (*)(ptr, ptr))routines[E_DESTROY_SURFACE])(display, surface);
}

uint32_t FM_GpuSessionPort_makeCurrent(ptr display, ptr draw, ptr read, ptr context)
{
    return ((uint32_t (*)(ptr, ptr, ptr, ptr))routines[E_MAKE_CURRENT])(display, draw, read, context);
}

uint32_t FM_GpuSessionPort_glError(void)
{
    return gles_get_current_error();
}

void FM_GpuSessionPort_glFinish(void)
{
    ((void (*)(void))routines[G_FINISH])();
}

/* A GLES 1 context with the vendor's command buffer attributes, the values
 * the GL bodies' contexts are made with. */
const int32_t *FM_GpuSessionPort_contextAttributes(void)
{
    static const int32_t attributes[] = {0x3098, 1, 0x3ffc, 1, 0x3ffd, 0x50000, 0x3ffe, 0x20000,
                                         0x3038};
    return attributes;
}

/* The picture is stock's node; its image handle is a 32-bit word of it. */
ptr FM_GpuSessionPort_pictureImage(ptr picture)
{
    return (ptr)(uintptr_t) * (const uint32_t *)((const unsigned char *)picture + HANDLE_OFFSET);
}

void FM_GpuSessionPort_lock(void)
{
    ((int (*)(void))(uintptr_t)STOCK_LOCK)();
}

void FM_GpuSessionPort_unlock(void)
{
    ((int (*)(void))(uintptr_t)STOCK_UNLOCK)();
}

int FM_GpuSessionPort_onStack(void *stack, uint32_t bytes, void (*function)(void *), void *context)
{
    const struct FM_TaskStack lent = {stack, bytes};
    return FM_Tasks_onStack(&lent, function, context) ? 1 : 0;
}

uint64_t FM_GpuSessionPort_ticks(void)
{
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value) : : "memory");
    return value;
}

uint32_t FM_GpuSessionPort_tickHz(void)
{
    uint64_t value;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
    return (uint32_t)value;
}

uint32_t FM_GpuSessionPort_milliseconds(void)
{
    return FM_TimerClock_milliseconds();
}

uint32_t FM_GpuSessionPort_pages(void)
{
    return *(volatile uint32_t *)(uintptr_t)PAGE_COUNT;
}

uintptr_t FM_GpuSessionPort_aliasMemory(void)
{
    return (uintptr_t) * (volatile uint64_t *)(uintptr_t)ALIAS_WORD;
}

int FM_GpuSessionPort_memory(struct FM_GpuDriverMemory *out)
{
    const uintptr_t head = (uintptr_t)POOL_LIST, first = (uintptr_t)POOL_NODES,
                    end = (uintptr_t)POOL_NODES_END;
    const unsigned int most = (unsigned int)((end - first) / POOL_NODE_BYTES);
    uintptr_t node = (uintptr_t) * (volatile uint64_t *)(head + POOL_NODE_NEXT);
    const uintptr_t brk = (uintptr_t) * (volatile uint64_t *)(uintptr_t)HEAP_BREAK_WORD;
    const uintptr_t top = (uintptr_t) * (volatile uint64_t *)(uintptr_t)HEAP_TOP_WORD;
    uint32_t free = 0, largest = 0;
    unsigned int steps;
    for (steps = 0; node != head; ++steps) {
        if (steps == most || node < first || node >= end || (node - first) % POOL_NODE_BYTES)
            return 0;
        if (*(volatile uint32_t *)(node + POOL_NODE_FREE) == 1u) {
            const uint32_t bytes = *(volatile uint32_t *)(node + POOL_NODE_SIZE);
            free += bytes;
            if (bytes > largest) largest = bytes;
        }
        node = (uintptr_t) * (volatile uint64_t *)(node + POOL_NODE_NEXT);
    }
    if (brk < (uintptr_t)HEAP_FIRST || brk > (uintptr_t)HEAP_LIMIT)
        return 0;
    out->pool_free = free;
    out->pool_largest = largest;
    /* What the heap can still grow by, and its top piece when that reads
     * as one inside the heap. */
    out->heap_free = (uint32_t)((uintptr_t)HEAP_LIMIT - brk);
    if (top >= (uintptr_t)HEAP_FIRST && top + 16u <= brk && !(top & 7u)) {
        const uint64_t bytes = *(volatile uint64_t *)(top + 8u) & ~(uint64_t)3;
        if (top + bytes <= brk) out->heap_free += (uint32_t)bytes;
    }
    return 1;
}

/* For a dump: 1 once stock's record showed the power switch on; 1 from the
 * first sign of a power off (1: the switch, 2: the display ended). */
uint32_t FM_GpuSessionXp5_powerSeenOn, FM_GpuSessionXp5_off;

int FM_GpuSessionPort_stockOff(void)
{
    if (FM_GpuSessionXp5_off)
        return 1;
    if (!*(volatile uint32_t *)(uintptr_t)OPEN_COUNT) {
        FM_GpuSessionXp5_off = 2;
        return 1;
    }
    if (((int (*)(uint32_t))(uintptr_t)KEY_DOWN)(KEY_POWER)) {
        FM_GpuSessionXp5_powerSeenOn = 1;
        return 0;
    }
    if (!FM_GpuSessionXp5_powerSeenOn)
        return 0;
    FM_GpuSessionXp5_off = 1;
    return 1;
}

const unsigned long FM_GpuSessionXp5_paintCallee = BL_TARGET(PAINT_SITE, PAINT_WORD);
const unsigned long FM_GpuSessionXp5_paintResume = PAINT_SITE + 4;
const unsigned long FM_GpuSessionXp5_copyCallee = BL_TARGET(COPY_SITE, COPY_WORD);
const unsigned long FM_GpuSessionXp5_copyResume = COPY_SITE + 4;
const unsigned long FM_GpuSessionXp5_endCallee = BL_TARGET(END_SITE, END_WORD);
const unsigned long FM_GpuSessionXp5_endResume = END_SITE + 4;

void FM_GpuSessionXp5_paintThunk(void);
void FM_GpuSessionXp5_copyThunk(void);
void FM_GpuSessionXp5_endThunk(void);
__asm__(
    ".section .text.FM_GpuSessionXp5_paintThunk, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_GpuSessionXp5_paintThunk\n"
    ".type FM_GpuSessionXp5_paintThunk, %function\n"
    "FM_GpuSessionXp5_paintThunk:\n"
    /* Stock's call first, its arguments untouched. */
    "    adrp x16, FM_GpuSessionXp5_paintCallee\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_paintCallee]\n"
    "    blr x16\n"
    "    mov x0, x22\n"
    "    mov w1, w23\n"
    "    mov w2, w24\n"
    "    bl FM_GpuSession_painting\n"
    "    adrp x16, FM_GpuSessionXp5_paintResume\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_paintResume]\n"
    "    br x16\n"
    ".size FM_GpuSessionXp5_paintThunk, . - FM_GpuSessionXp5_paintThunk\n"
    ".section .text.FM_GpuSessionXp5_copyThunk, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_GpuSessionXp5_copyThunk\n"
    ".type FM_GpuSessionXp5_copyThunk, %function\n"
    "FM_GpuSessionXp5_copyThunk:\n"
    /* Ours first, then stock's call with its two arguments. */
    "    stp x0, x1, [sp, #-16]!\n"
    "    mov x0, x22\n"
    "    mov w1, w23\n"
    "    mov w2, w24\n"
    /* The output's color memory, from its native pixmap record. */
    "    ldr x3, [x21, #8]\n"
    "    bl FM_GpuSession_painted\n"
    "    ldp x0, x1, [sp], #16\n"
    "    adrp x16, FM_GpuSessionXp5_copyCallee\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_copyCallee]\n"
    "    blr x16\n"
    "    adrp x16, FM_GpuSessionXp5_copyResume\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_copyResume]\n"
    "    br x16\n"
    ".size FM_GpuSessionXp5_copyThunk, . - FM_GpuSessionXp5_copyThunk\n"
    ".section .text.FM_GpuSessionXp5_endThunk, \"ax\", %progbits\n"
    ".balign 4\n"
    ".global FM_GpuSessionXp5_endThunk\n"
    ".type FM_GpuSessionXp5_endThunk, %function\n"
    "FM_GpuSessionXp5_endThunk:\n"
    /* Ours first, then stock's call with its four arguments. */
    "    stp x0, x1, [sp, #-32]!\n"
    "    stp x2, x3, [sp, #16]\n"
    "    bl FM_GpuSession_stockEnding\n"
    "    ldp x2, x3, [sp, #16]\n"
    "    ldp x0, x1, [sp], #32\n"
    "    adrp x16, FM_GpuSessionXp5_endCallee\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_endCallee]\n"
    "    blr x16\n"
    "    adrp x16, FM_GpuSessionXp5_endResume\n"
    "    ldr x16, [x16, :lo12:FM_GpuSessionXp5_endResume]\n"
    "    br x16\n"
    ".size FM_GpuSessionXp5_endThunk, . - FM_GpuSessionXp5_endThunk\n");

FM_HOOK_INSN(PAINT_SITE, FM_GpuSessionXp5_paintThunk, PAINT_WORD);
FM_HOOK_INSN(COPY_SITE, FM_GpuSessionXp5_copyThunk, COPY_WORD);
FM_HOOK_INSN(END_SITE, FM_GpuSessionXp5_endThunk, END_WORD);
