/* The display commit hook, the frame interrupt observer and the frame-end callback run in
 * interrupt context, where the interrupted task's NEON registers are not preserved
 *. */
#pragma GCC target("general-regs-only")
#include "window.h"
#include "window_policy.h"
#include "playback_cover.h"
#include "xpp_gl.h"
#include "fm_hook.h"
#include "vglib.h"
#include "fm_screen_overlay_opacity.h"
#include "x70_menu.h"
#include "gen/xpp_gl_target.generated.h"
#include <stddef.h>

extern volatile unsigned char ui_mode;
extern volatile unsigned char ui_mode_pending;
extern volatile unsigned char menu_open;
extern volatile unsigned short osd_current_screen;
extern volatile const unsigned char *volatile vglib_current_output_descriptor;
extern unsigned char disp_output_descriptor_first_byte(const volatile unsigned char *);
extern int xpp_display_commit_request(const volatile unsigned char *, void (*)(void));
extern const volatile unsigned int report_lcd_output_registers[];
extern void disp_osd_present_request(void);

#ifndef XPP_GL_EVF_DOUBLE_BUFFER
#define XPP_GL_EVF_DOUBLE_BUFFER 0
#endif

/* Native LCD frame notification record (the same one-shot layout VGLIB uses). */
struct FM_DisplayCallback {
    unsigned char output;
    void (*entry)(void);
    unsigned char persistent, priority, event, reserved;
};
_Static_assert(sizeof(struct FM_DisplayCallback) == 12 &&
    offsetof(struct FM_DisplayCallback, entry) == 4 &&
    offsetof(struct FM_DisplayCallback, event) == 10, "XPP display callback ABI");
extern int disp_register_frame_callback(const struct FM_DisplayCallback *, unsigned int *);

enum {
    LCD_OUTPUT = 1,
    FRAME_END = 0,
    MODE_REC = 3,
    MODE_PLAY = 4,
    MODE_SETUP_REC = 5,
    MODE_SETUP_PLAY = 6,
    OUTPUT_CONTROL = 0x000,
    OUTPUT_EXTENT = 0x014,
    GROUP_FORMAT = 0x200,
    WINDOW_FLAGS = 0x20c,
    /* Stock's OSD window is group 1 window 0 and the page takes over that
     * same window. Windows 1..3 sit beneath it: on the camera a lower window
     * covers a higher one within a group, and stock's own full-screen window
     * 0 would hide a Focal frame in window 3 wherever it is not clear. The
     * enable nibble, group format and the high halfword of the enable word
     * (the hardware's window map) stay stock's. */
    WINDOW_ORIGIN = 0x210,
    WINDOW_EXTENT = 0x220,
    WINDOW_BASE = 0x230,
    WINDOW_ROW_SKIP = 0x320,
    WINDOW_OPACITY = 0x340,
    VIDEO_ENABLED = 1 << 0,
    OSD_ENABLED = 1 << 2,
    STOCK_WINDOW = 1,
    LCD_PANEL = 0,
    EVF_PANEL = 1,
    OPACITY_SHIFT = 0,
    FULL_OPACITY = 0x80,
};

#ifndef XPP_GL_EVF_PANEL
#error "The XPP GL target must supply the scanout panel geometry"
#endif

/* The target's UILIB_SUB_SCR bounds come from the stock screen-name table: the
 * menu screens, and the Q screens (RECQMENU..Q_CUSTOM_MAIN), which some bodies
 * list after their OSD-off screens. */
_Static_assert(XPP_GL_STOCK_REC_ACTIVE_FIRST < XPP_GL_STOCK_MENU_COVER_FIRST &&
               XPP_GL_STOCK_MENU_COVER_FIRST <= XPP_GL_STOCK_MENU_COVER_LAST &&
               XPP_GL_STOCK_MENU_COVER_LAST <= 0xffffu &&
               XPP_GL_STOCK_REC_ACTIVE_FIRST < XPP_GL_STOCK_QUICK_MENU_FIRST &&
               XPP_GL_STOCK_QUICK_MENU_FIRST <= XPP_GL_STOCK_QUICK_MENU_LAST &&
               XPP_GL_STOCK_QUICK_MENU_LAST <= 0xffffu, "stock screen bounds must be ordered halfwords");

#define LCD_EXTENT (((XPP_GL_LCD_WIDTH - 1u) << 16) | (XPP_GL_LCD_HEIGHT - 1u))
/* The stock frame programs this one controller block for both panels; only
 * the timing (output extent) and the OSD window geometry differ. Measured on
 * the X-T20 2.11 graph board (target header). */
static const struct FM_Panel {
    unsigned int output_extent, origin_y, window_extent, row_skip;
} FM_panels[] = {
    [LCD_PANEL] = {LCD_EXTENT, 0u, LCD_EXTENT, XPP_GL_BACKING_WIDTH - XPP_GL_LCD_WIDTH},
    [EVF_PANEL] = {XPP_GL_EVF_OUTPUT_EXTENT, XPP_GL_EVF_PAGE_ORIGIN_Y,
                   ((XPP_GL_EVF_PAGE_WIDTH - 1u) << 16) | (XPP_GL_EVF_PAGE_HEIGHT - 1u), 0u},
};

struct FM_StockWindow {
    unsigned int origin, extent, address, row_skip, opacity;
};

static struct FM_StockWindow FM_stock;
/* One transparent pixel, with room for an aligned display fetch. The loader
 * initializes it with the rest of the mod image before stock starts output. */
static const unsigned char FM_setup_blank[64] __attribute__((aligned(64))) = {0};
extern int FM_XppFocal_setupEntryCover(void) __attribute__((weak));
static unsigned int FM_lock;
/* Low bit: visible. A hide advances to the next even generation. */
static unsigned int FM_visibility;
/* The hide (FM_visibility value) a native redraw was last requested for. */
static unsigned int FM_native_requested_hide;
/* The hide whose page stood over a stock menu screen: its cover is transparent. */
static unsigned int FM_clear_cover_hide;
/* Debug (ff80): hides that requested a redraw, hides that only asked for a
 * commit, redraws requested later while the cover held a lease. */
volatile unsigned int xpp_gl_hide_requests_record[3];
/* The page hides for a stock screen that stock has not drawn yet. */
static unsigned int FM_await_stock_scene;
static unsigned int FM_retiring;
static unsigned int FM_requested;
static int FM_requested_panel = -1;
static unsigned int FM_programmed;
static int FM_programmed_panel = -1;
static unsigned int FM_front;
static unsigned int FM_requested_opacity = FULL_OPACITY;
static unsigned int FM_programmed_opacity = FULL_OPACITY;
static int FM_requested_opaque;
static int FM_front_opaque;
/* A queued frame must reach its boundary even when the scanout buffer did not
 * change (the EVF page is single-buffered inside the LCD lease). */
static unsigned int FM_notify_pending;
/* Commits left in which a view-mode switch may have stock's scene in a
 * transient state (OSD group off, timing changed): keep our request instead
 * of tearing the page down, as the same window returns a frame later. */
static unsigned int FM_settle;
static int FM_last_panel = -1;
/* The base stock committed last. The event-2 writer can update it before
 * the commit takes the window lock, so the VGLIB reader loads it atomically. */
static unsigned int FM_stock_base;
/* Odd epochs mark stale native content. Each omitted draw or handoff
 * advances the panel's epoch so an older in-flight draw cannot clear it. */
static unsigned int FM_stock_epoch[sizeof FM_panels / sizeof FM_panels[0]];

/* Set at the first stock output-1 commit. VGLIB initialises the output block
 * before that commit (X-T20 2.11: 0xca2dc0 onwards), and VGLIB receives earlier
 * messages before it. Reading the block before initialisation stopped the
 * camera at start-up while the emulator continued. */
static unsigned int FM_controller_started;

/* Output 1 as stock's latest commit left it, read in the commit interrupt,
 * where stock itself accesses the block. Code on stock's VGLIB and UI task
 * paths reads this copy, never the registers: those tasks keep running
 * while stock shuts the display down at power-off, and a read of a stopped
 * block can stall the bus as the read before start-up did. */
static struct {
    int panel;
    unsigned int window_extent, row_skip, base;
} FM_committed = {.panel = -1};

static unsigned int FM_native_epoch(int panel)
{
    return panel >= 0 ? __atomic_load_n(&FM_stock_epoch[panel], __ATOMIC_ACQUIRE) : 0u;
}

static void FM_invalidate_native(int panel)
{
    if (panel < 0) return;
    unsigned int epoch = FM_native_epoch(panel);
    while (!__atomic_compare_exchange_n(&FM_stock_epoch[panel], &epoch, (epoch + 2u) | 1u,
                                        0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
}
/* VGLIB captures the generation at dispatch, before drawing. The output
 * publisher is the sole writer. The interrupt can reject a publication in
 * progress and let the commit for that output try again. */
static unsigned int FM_native_generation, FM_native_request_epoch, FM_native_request_screen;
static int FM_native_request_panel;
static struct {
    unsigned int sequence, generation, epoch, base, mode, screen;
    int panel;
} FM_native_output;
/* 0 when idle, 1 while waiting for a stock playback output, then its base. */
static unsigned int FM_playback_output;
static unsigned int FM_playback_blank, FM_exit_base;
/* A page provider covers stock's PLAY entry: the shared OSD window stays on
 * the one-pixel blank until the page's own first frame is up. */
static struct FM_XppPlaybackCover FM_playback_cover;
static unsigned int FM_wait_boundary;
static unsigned int FM_boundary_armed;
/* A stock screen owns the panel while the page is handed off (window.h). */
static unsigned int FM_stock_display;
/* The stock screen that must not show while stock owns the panel (xpp_gl.h). */
static struct { unsigned int screen, value; const volatile unsigned int *word; } FM_stock_withheld;
static FM_XppWindowBoundary FM_boundary;
volatile struct FM_XppWindowFlight FM_xpp_window_flight;

/* Stock's frame ISR calls it directly, possibly at sp 4 mod 8 (fm_hook.h). */
void FM_window_frame_end(void);

static void FM_arm_boundary(void)
{
    if (__atomic_load_n(&FM_boundary_armed, __ATOMIC_RELAXED)) return;
    const struct FM_DisplayCallback request = {
        .output = LCD_OUTPUT, .entry = FM_window_frame_end, .priority = 2, .event = FRAME_END,
    };
    unsigned int handle;
    __atomic_store_n(&FM_boundary_armed, 1u, __ATOMIC_RELEASE);
    ++FM_xpp_window_flight.arms;
    if (disp_register_frame_callback(&request, &handle)) {
        ++FM_xpp_window_flight.arm_failures;
        __atomic_store_n(&FM_boundary_armed, 0u, __ATOMIC_RELEASE);
    }
}

/* The block reads as zero (no panel, no window) until stock has started it. */
static unsigned int FM_read(unsigned int offset)
{
    if (!__atomic_load_n(&FM_controller_started, __ATOMIC_ACQUIRE)) return 0u;
    return report_lcd_output_registers[offset / sizeof(unsigned int)];
}

static void FM_write(unsigned int offset, unsigned int value)
{
    if (!__atomic_load_n(&FM_controller_started, __ATOMIC_ACQUIRE)) return;
    volatile unsigned int *word = (volatile unsigned int *)report_lcd_output_registers;
    word[offset / sizeof(unsigned int)] = value;
}

static int FM_is_visible(void)
{
    return (__atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE) & 1u) != 0;
}

static int FM_take(void)
{
    return __atomic_exchange_n(&FM_lock, 1u, __ATOMIC_ACQUIRE) == 0;
}

static void FM_drop(void)
{
    __atomic_store_n(&FM_lock, 0u, __ATOMIC_RELEASE);
}

/* The display commit and frame-end callbacks run in interrupt context. When
 * the lock is held there (by a task, or by the other callback on the other
 * core) they only record that a commit is owed: posting to the UI queue from
 * an interrupt has no stock precedent. The next task-side release requests it
 * (export_ready runs on every frame the page draws). */
static unsigned int FM_commit_owed;
static int FM_request_commit(void);

static void FM_owe_commit(void)
{
    __atomic_store_n(&FM_commit_owed, 1u, __ATOMIC_RELEASE);
}

static void FM_drop_task(void)
{
    FM_drop();
    if (__atomic_exchange_n(&FM_commit_owed, 0u, __ATOMIC_ACQ_REL)) (void)FM_request_commit();
}

/* Set once a page provider owns the PLAY screen (the playback mod). Without
 * one, PLAY stays as it was: no lease, no window, only retirement. */
static unsigned int FM_playback_page;

void FM_XppGL_playbackPage(unsigned int enabled)
{
    __atomic_store_n(&FM_playback_page, enabled != 0, __ATOMIC_RELEASE);
}

void FM_XppGL_stockWithhold(unsigned int screen, const volatile unsigned int *word, unsigned int value)
{
    /* The commit interrupt reads the screen first: it is set last. */
    __atomic_store_n(&FM_stock_withheld.screen, 0u, __ATOMIC_SEQ_CST);
    FM_stock_withheld.word = word;
    FM_stock_withheld.value = value;
    __atomic_store_n(&FM_stock_withheld.screen, screen, __ATOMIC_RELEASE);
}

static int FM_withholds_stock(void)
{
    const unsigned int screen = __atomic_load_n(&FM_stock_withheld.screen, __ATOMIC_ACQUIRE);
    return screen && screen == osd_current_screen && ui_mode == MODE_PLAY && !ui_mode_pending &&
        (!FM_stock_withheld.word || *FM_stock_withheld.word == FM_stock_withheld.value);
}

void FM_XppGL_stockDisplay(unsigned int on)
{
    FM_XppGL_stockWithhold(0, 0, 0);
    FM_xpp_window_stockDisplay(on);
    /* A stock screen owns the panel: nothing of the page may stand over it,
     * so the entry cover ends with it (the host re-arms it on the return). */
    if (on) FM_xpp_playback_cover_taken(&FM_playback_cover);
}

/* A page provider arms this at PLAY entry and drops it when its own first
 * frame is up. The commit path then keeps the shared OSD window on the
 * one-pixel blank, so stock's playback entry (spinner, text, the complete
 * single-frame page) presents nothing, without a clear per pass. The first
 * commit that can program the page's requested frame does so and ends the
 * cover, so it can never outlive the page's frame. */
void FM_XppGL_playbackEntryCover(int enabled)
{
    const int play = ui_mode == MODE_PLAY &&
        __atomic_load_n(&FM_playback_page, __ATOMIC_ACQUIRE);
    FM_xpp_playback_cover_set(&FM_playback_cover, play, enabled);
    /* A page that departed REC into PLAY left a playback blank armed until
     * stock's first playback output. The entry cover replaces it: the page's
     * first frame, not stock's staged one, ends this interval. */
    if (play && enabled && __atomic_load_n(&FM_playback_output, __ATOMIC_ACQUIRE))
        FM_xpp_window_playback_return();
}

int FM_XppGL_playbackExitCover(void)
{
    return __atomic_load_n(&FM_playback_cover.armed, __ATOMIC_ACQUIRE) ==
        FM_XPP_PLAYBACK_COVER_EXIT;
}

int FM_XppGL_playbackEntryCovered(void)
{
    return FM_xpp_playback_cover_armed(&FM_playback_cover);
}

int FM_xpp_window_mode_allows_lease(unsigned int mode)
{
    return mode == MODE_REC || mode == MODE_SETUP_REC || mode == MODE_SETUP_PLAY ||
        (mode == MODE_PLAY && __atomic_load_n(&FM_playback_page, __ATOMIC_ACQUIRE));
}

static int FM_mode_allowed(void)
{
    const unsigned int mode = ui_mode;
    return FM_xpp_window_mode_allows_lease(mode) || mode == MODE_PLAY;
}

/* Stock's shooting screen, rather than a menu's or the one between them. */
static int FM_screen_shoots(unsigned int screen)
{
    return screen >= XPP_GL_STOCK_REC_ACTIVE_FIRST &&
        !(screen >= XPP_GL_STOCK_MENU_COVER_FIRST && screen <= XPP_GL_STOCK_MENU_COVER_LAST) &&
        !(screen >= XPP_GL_STOCK_QUICK_MENU_FIRST && screen <= XPP_GL_STOCK_QUICK_MENU_LAST);
}

/* After a menu closes, stock can stay on its start screen (the shooting display
 * with a date line) until that line times out, about 3 s. Its passes there draw
 * the whole display, but the first can still be the menu's: stock switches the
 * screen word while that pass is queued. Only a pass that began on the start
 * screen counts. */
static int FM_start_screen_drawn(unsigned int screen)
{
    return XPP_GL_STOCK_REC_START_SCREEN != 0u && screen == XPP_GL_STOCK_REC_START_SCREEN &&
        FM_native_request_screen == screen;
}

static int FM_mode_covers_menu(void)
{
    const unsigned int mode = ui_mode;
    const unsigned int pending = ui_mode_pending;
    /* A PLAY page covers stock's playback screen only while PLAY stays. */
    if (mode == MODE_PLAY)
        return __atomic_load_n(&FM_playback_page, __ATOMIC_ACQUIRE) &&
            (!pending || pending == MODE_PLAY);
    return (mode == MODE_REC || mode == MODE_SETUP_REC) &&
        (!pending || pending == MODE_REC || pending == MODE_SETUP_REC);
}

/* The stock frame programs output extent 720x480 for the rear LCD and
 * 1024x768 for the EVF on the same block. */
static int FM_panel_now(void)
{
    const unsigned int extent = FM_read(OUTPUT_EXTENT);
    if (extent == FM_panels[EVF_PANEL].output_extent) return EVF_PANEL;
    if (extent == FM_panels[LCD_PANEL].output_extent) return LCD_PANEL;
    return -1;
}

/* Commit interrupt only. Returns the panel it recorded. */
static int FM_note_commit(void)
{
    const int panel = FM_panel_now();
    __atomic_store_n(&FM_committed.window_extent, FM_read(WINDOW_EXTENT), __ATOMIC_RELAXED);
    __atomic_store_n(&FM_committed.row_skip, FM_read(WINDOW_ROW_SKIP), __ATOMIC_RELAXED);
    __atomic_store_n(&FM_committed.base, FM_read(WINDOW_BASE), __ATOMIC_RELAXED);
    __atomic_store_n(&FM_committed.panel, panel, __ATOMIC_RELEASE);
    return panel;
}

static int FM_committed_panel(void)
{
    return __atomic_load_n(&FM_committed.panel, __ATOMIC_ACQUIRE);
}

_Static_assert((int)FM_WINDOW_POLICY_RETIRING == (int)FM_XPP_WINDOW_RETIRING &&
    (int)FM_WINDOW_POLICY_MODE == (int)FM_XPP_WINDOW_MODE &&
    (int)FM_WINDOW_POLICY_EXTENT == (int)FM_XPP_WINDOW_EXTENT &&
    (int)FM_WINDOW_POLICY_OSD_OFF == (int)FM_XPP_WINDOW_OSD_OFF &&
    (int)FM_WINDOW_POLICY_FORMAT == (int)FM_XPP_WINDOW_FORMAT &&
    (int)FM_WINDOW_POLICY_NO_STOCK == (int)FM_XPP_WINDOW_NO_STOCK, "window policy bits");

/* The strict gate: a recognized panel timing, stock's OSD group enabled,
 * group format 1 and stock's own window 0 enabled. The settle exception only
 * keeps the page's request while a view-mode switch clears them; it never
 * programs the window and never claims cover (window_policy.h). */
static struct FM_XppWindowPolicy FM_policy_from(unsigned int flags)
{
    return (struct FM_XppWindowPolicy){
        .recognized = FM_panel_now() >= 0,
        .mode_covers = FM_mode_covers_menu(),
        .osd_enabled = (FM_read(OUTPUT_CONTROL) & OSD_ENABLED) != 0,
        .stock_window = (flags & STOCK_WINDOW) != 0,
        .retiring = FM_xpp_window_retiring(),
        .settling = FM_settle != 0,
        .stock_display = FM_stock_display != 0,
        .format = FM_read(GROUP_FORMAT),
    };
}

/* Stock must have enabled the shared OSD window on recognized timing.
 * Keeping a Focal frame also requires the panel to match its geometry. */
static int FM_stock_scan_ready(unsigned int flags, int panel)
{
    return panel >= 0 &&
        (FM_read(OUTPUT_CONTROL) & OSD_ENABLED) && (FM_read(GROUP_FORMAT) & 7u) == 1u &&
        (flags & STOCK_WINDOW);
}

/* A same-panel hide can keep the last frame while exports are stopped.
 * Stock may briefly turn its window off on the way back to REC. A stock screen
 * that owns the panel never gets the page's stale frame over it. */
static int FM_has_hidden_cover(int panel)
{
    return !__atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE) &&
        (FM_native_epoch(panel) & 1u) &&
        !FM_is_visible() && !FM_xpp_window_retiring() &&
        FM_programmed && panel == FM_programmed_panel && FM_mode_covers_menu();
}

static int FM_begin_hide(void)
{
    unsigned int visible = __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE);
    if (!(visible & 1u)) return 0;
    /* The VGLIB task and the display interrupt may observe one hide.
     * Only the first transition invalidates dispatched passes. */
    return __atomic_compare_exchange_n(&FM_visibility, &visible, visible + 1u, 0,
                                       __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

static int FM_panel_geometry_active(unsigned int flags)
{
    const struct FM_XppWindowPolicy policy = FM_policy_from(flags);
    return FM_window_policy_reason(&policy) == 0;
}

static int FM_request_commit(void)
{
    const volatile unsigned char *handle = vglib_current_output_descriptor;
    if (!FM_mode_allowed() || !handle || disp_output_descriptor_first_byte(handle) == 2u)
        return 0;
    return xpp_display_commit_request(handle, 0) == 0;
}

/* Ownership follows the address even when stock changes the timing without
 * replacing the window words. */
static int FM_owned(void)
{
    return FM_programmed && FM_read(WINDOW_BASE) == FM_programmed;
}

/* FM_owned as of stock's latest commit, without a register read. */
static int FM_committed_owned(void)
{
    const unsigned int programmed = __atomic_load_n(&FM_programmed, __ATOMIC_ACQUIRE);
    return programmed && __atomic_load_n(&FM_committed.base, __ATOMIC_RELAXED) == programmed;
}

static int FM_commits_native_output(int panel)
{
    const unsigned int sequence = __atomic_load_n(&FM_native_output.sequence, __ATOMIC_ACQUIRE);
    if (sequence & 1u) return 0;
    const unsigned int generation = __atomic_load_n(&FM_native_output.generation, __ATOMIC_RELAXED);
    unsigned int epoch = __atomic_load_n(&FM_native_output.epoch, __ATOMIC_RELAXED);
    const unsigned int base = __atomic_load_n(&FM_native_output.base, __ATOMIC_RELAXED);
    const unsigned int mode = __atomic_load_n(&FM_native_output.mode, __ATOMIC_RELAXED);
    const unsigned int screen = __atomic_load_n(&FM_native_output.screen, __ATOMIC_RELAXED);
    const int output_panel = __atomic_load_n(&FM_native_output.panel, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    const unsigned int stock_base = __atomic_load_n(&FM_stock_base, __ATOMIC_RELAXED);
    return sequence == __atomic_load_n(&FM_native_output.sequence, __ATOMIC_RELAXED) &&
        generation == __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE) &&
        base == stock_base && mode == ui_mode && screen == osd_current_screen &&
        output_panel == panel && !FM_owned() &&
        __atomic_compare_exchange_n(&FM_stock_epoch[panel], &epoch, epoch & ~1u, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

static void FM_capture_stock(void);

static void FM_write_blank(unsigned int address)
{
    FM_write(WINDOW_ORIGIN, 0u);
    FM_write(WINDOW_EXTENT, 0u);
    FM_write(WINDOW_ROW_SKIP, 0u);
    __asm__ volatile("dmb sy" ::: "memory");
    FM_write(WINDOW_BASE, address);
}

static int FM_setup_blank_requested(void)
{
    return FM_XppFocal_setupEntryCover && FM_XppFocal_setupEntryCover() &&
        !FM_xpp_window_retiring() &&
        FM_stock_scan_ready(FM_read(WINDOW_FLAGS), FM_panel_now());
}

static int FM_cover_setup_entry(void)
{
    const unsigned int base = FM_read(WINDOW_BASE);
    if (base == (unsigned int)FM_setup_blank) return 1;
    if (!base || base == FM_programmed) return 0;
    FM_capture_stock();
    FM_write_blank((unsigned int)FM_setup_blank);
    return 1;
}

/* Stock commits opacity before the four window records, after it has set
 * timing and group enables. Keep a same-panel Focal window intact through
 * those stores. Remember stock's incoming values for the eventual handoff. */
unsigned int FM_xpp_window_stock_word(unsigned int offset, unsigned int value)
{
    static int preserve;
    const unsigned int opacity_mask = 0xffu << OPACITY_SHIFT;
    if (offset == OUTPUT_CONTROL) {
        /* Remove the HUD before the same commit disables the live image.
         * The plane stays enabled for Focal's first frame. */
        if ((value & (VIDEO_ENABLED | OSD_ENABLED)) == OSD_ENABLED &&
            FM_setup_blank_requested())
            (void)FM_cover_setup_entry();
        return value;
    }
    if (offset == WINDOW_OPACITY) {
        const int panel = FM_programmed_panel;
        preserve = !__atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE) &&
            FM_programmed && FM_is_visible() && menu_open &&
            FM_mode_covers_menu() && !FM_xpp_window_retiring() &&
            panel == FM_panel_now() && FM_stock_scan_ready(FM_read(WINDOW_FLAGS), panel) &&
            FM_owned();
        if (!preserve) {
            preserve = FM_setup_blank_requested() &&
                !(FM_read(OUTPUT_CONTROL) & VIDEO_ENABLED) && FM_cover_setup_entry();
            if (!preserve) {
                /* Leave the one-pixel source before stock expands its window. */
                if (FM_read(WINDOW_BASE) == (unsigned int)FM_setup_blank)
                    FM_write(WINDOW_BASE, FM_stock.address);
                return value;
            }
            FM_stock.opacity = value & opacity_mask;
            return value;
        }
        FM_stock.opacity = value & opacity_mask;
        return (value & ~opacity_mask) | (FM_programmed_opacity << OPACITY_SHIFT);
    }
    if (!preserve) return value;
    switch (offset) {
    case WINDOW_ORIGIN: FM_stock.origin = value; break;
    case WINDOW_EXTENT: FM_stock.extent = value; break;
    case WINDOW_BASE:
        FM_stock.address = value;
        __atomic_store_n(&FM_stock_base, value, __ATOMIC_RELAXED);
        break;
    case WINDOW_ROW_SKIP: FM_stock.row_skip = value; break;
    default: return value;
    }
    return FM_read(offset);
}

static void FM_capture_stock(void)
{
    const unsigned int base = FM_read(WINDOW_BASE);
    if (base == (unsigned int)FM_setup_blank) return;
    const unsigned int opacity_mask = 0xffu << OPACITY_SHIFT;
    FM_stock = (struct FM_StockWindow){
        FM_read(WINDOW_ORIGIN), FM_read(WINDOW_EXTENT), base,
        FM_read(WINDOW_ROW_SKIP), FM_read(WINDOW_OPACITY) & opacity_mask,
    };
    __atomic_store_n(&FM_stock_base, FM_stock.address, __ATOMIC_RELAXED);
}

static void FM_restore(void)
{
    FM_write(WINDOW_ORIGIN, FM_stock.origin);
    FM_write(WINDOW_EXTENT, FM_stock.extent);
    FM_write(WINDOW_BASE, FM_stock.address);
    FM_write(WINDOW_ROW_SKIP, FM_stock.row_skip);
    const unsigned int opacity_mask = 0xffu << OPACITY_SHIFT;
    FM_write(WINDOW_OPACITY, (FM_read(WINDOW_OPACITY) & ~opacity_mask) | FM_stock.opacity);
}

/* The caller has checked the strict gate (window_policy.h), so stock's own
 * window 0 is enabled: only its source, geometry and opacity change. */
static void FM_program_opacity(unsigned int opacity)
{
    const unsigned int mask = 0xffu << OPACITY_SHIFT;
    FM_write(WINDOW_OPACITY, (FM_read(WINDOW_OPACITY) & ~mask) |
        (opacity << OPACITY_SHIFT));
    FM_programmed_opacity = opacity;
}

static void FM_program(unsigned int address, int panel, unsigned int opacity)
{
    if (panel < 0 || panel > EVF_PANEL) return;
    const int setup_blank = FM_read(WINDOW_BASE) == (unsigned int)FM_setup_blank;
    if (!FM_owned()) FM_capture_stock();
    /* A wider window must never read from the one-pixel backing store. */
    if (setup_blank) {
        __asm__ volatile("dmb sy" ::: "memory");
        FM_write(WINDOW_BASE, address);
    }
    FM_write(WINDOW_ORIGIN, FM_panels[panel].origin_y);
    FM_write(WINDOW_EXTENT, FM_panels[panel].window_extent);
    FM_write(WINDOW_ROW_SKIP, FM_panels[panel].row_skip);
    FM_program_opacity(opacity);
    if (!setup_blank) {
        __asm__ volatile("dmb sy" ::: "memory");
        FM_write(WINDOW_BASE, address);
    }
    FM_programmed = address;
    FM_programmed_panel = panel;
}

static void FM_keep_opacity(unsigned int opacity)
{
    if (XPP_GL_HARDWARE_MENU_OPACITY &&
        ((FM_read(WINDOW_OPACITY) >> OPACITY_SHIFT) & 0xffu) != opacity)
        FM_program_opacity(opacity);
}

/* Program a transparent one-pixel window while the old frame has the
 * wrong geometry for the new panel. Keep ownership through the base so the
 * regular restore path also handles cancellation or mode retirement. */
static void FM_program_blank(unsigned int address)
{
    if (!FM_owned()) FM_capture_stock();
    FM_write_blank(address);
    FM_programmed = address;
    FM_programmed_panel = -1;
}

/* The native event-2 commit consumes the stock shadow first. Apply our
 * window after it returns, in the same interrupt. Stock keeps its own shadow
 * and owns every other window and register field. */
void FM_xpp_window_commit_stock(void);
int FM_xpp_window_commit(unsigned int *args)
{
    if (args[0] != LCD_OUTPUT) return 0;
    __atomic_store_n(&FM_controller_started, 1u, __ATOMIC_RELEASE);
    if (!FM_mode_allowed()) return 0;
    if (__atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE)) {
        /* A stock screen owns the panel: stock's commit runs as without the
         * library, and nothing of the page is captured, programmed or armed.
         * Stock's own window words are what the panel shows. A withdrawal the
         * task could not take the lock for is completed under the lock here.
         * Only a withheld screen is kept off the panel, from its first commit. */
        FM_ENTRY_ARGS_STOCK(FM_xpp_window_commit, void (unsigned int))(args[0]);
        (void)FM_note_commit();
        ++FM_xpp_window_flight.commits;
        if (!FM_take()) {
            FM_owe_commit();
            return 1;
        }
        if (FM_owned()) FM_restore();
        FM_programmed = 0;
        FM_programmed_panel = -1;
        FM_requested = 0;
        __atomic_store_n(&FM_front, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_notify_pending, 0u, __ATOMIC_RELAXED);
        __atomic_store_n(&FM_wait_boundary, 0u, __ATOMIC_RELEASE);
        __atomic_fetch_and(&FM_visibility, ~1u, __ATOMIC_RELEASE);
        if (FM_withholds_stock() && FM_stock_scan_ready(FM_read(WINDOW_FLAGS), FM_panel_now()))
            FM_program_blank((unsigned int)FM_setup_blank);
        FM_drop();
        return 1;
    }
    const int watching_cover = FM_is_visible() ||
        __atomic_load_n(&FM_wait_boundary, __ATOMIC_ACQUIRE) ||
        FM_xpp_playback_cover_armed(&FM_playback_cover);
    if (!watching_cover && !(FM_native_epoch(FM_note_commit()) & 1u)) return 0;

    FM_ENTRY_ARGS_STOCK(FM_xpp_window_commit, void (unsigned int))(args[0]);
    (void)FM_note_commit();
    ++FM_xpp_window_flight.commits;
    if (!FM_mode_allowed()) return 1;
    if (!FM_take()) {
        ++FM_xpp_window_flight.commit_owed;
        FM_owe_commit();
        return 1;
    }
    const unsigned int flags = FM_read(WINDOW_FLAGS);
    const int retiring = FM_xpp_window_retiring();
    const int panel = FM_panel_now();
    if (!watching_cover) {
        if (FM_stock_scan_ready(flags, panel) && !FM_owned()) {
            FM_capture_stock();
            (void)FM_commits_native_output(panel);
        }
        FM_drop();
        return 1;
    }
    /* Stock can disable its OSD before it commits the new timing. Keep an
     * open menu's scanout request through that first boundary as well. In
     * PLAY stock also clears its window for some 20 commits about two seconds
     * after a view-mode switch, under a page that is already up again. */
    if (!FM_settle && !retiring && (menu_open || ui_mode == MODE_PLAY) && FM_mode_covers_menu() &&
        FM_is_visible() && FM_xpp_window_front() && !FM_stock_scan_ready(flags, panel))
        FM_settle = 120;
    if (panel >= 0 && panel != FM_last_panel) {
        if (FM_last_panel >= 0) FM_settle = 120;
        FM_last_panel = panel;
        /* Stock may change timing without replacing window 0. Withdraw the
         * old frame and its outstanding request before acknowledging stock. */
        if (FM_programmed_panel != panel && FM_owned()) FM_restore();
        if (FM_requested_panel != panel) {
            FM_requested = 0;
            __atomic_store_n(&FM_notify_pending, 0u, __ATOMIC_RELAXED);
        }
        FM_programmed = 0;
    }
    const unsigned int playback = __atomic_load_n(&FM_playback_output, __ATOMIC_ACQUIRE);
    /* Stock's commit has just written its own window words unless the
     * register still holds our base (a commit with nothing to change). */
    if (!FM_owned()) FM_capture_stock();
    if (playback) {
        const int ready = FM_stock_scan_ready(flags, panel);
        const int ours = FM_owned();
        const unsigned int stock_base = __atomic_load_n(&FM_stock_base, __ATOMIC_RELAXED);
        if (!ready || playback == 1u || ours || stock_base != playback) {
            const unsigned int front = FM_xpp_window_front();
            if (ready && panel == FM_programmed_panel && front && FM_front_opaque) {
                if (!ours || FM_programmed != front) FM_program(front, panel, FULL_OPACITY);
                else FM_keep_opacity(FULL_OPACITY);
            } else if (ready) {
                /* Keep the stale stock scene out of this commit until stock
                 * stages its first playback buffer for the shared output. */
                if (!ours || FM_programmed != FM_playback_blank)
                    FM_program_blank(FM_playback_blank);
            }
            FM_drop();
            return 1;
        }
        FM_xpp_window_playback_return();
    }
    const struct FM_XppWindowPolicy policy = FM_policy_from(flags);
    const int programs = FM_window_policy_programs(&policy);
    const int scan_ready = FM_stock_scan_ready(flags, panel);
    {
        /* Leaving a stock menu, stock shows its RECSTART screen and then draws the
         * shooting screen only at its next redraw, which waits for something on it
         * to change (seconds, or much longer with a still scene). Mark the hide to
         * come, so the closed page's cover shows the live view rather than the page. */
        const unsigned int visible = __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE);
        const unsigned int screen = osd_current_screen;
        if ((visible & 1u) && screen >= XPP_GL_STOCK_MENU_COVER_FIRST &&
            screen <= XPP_GL_STOCK_MENU_COVER_LAST)
            __atomic_store_n(&FM_clear_cover_hide, visible + 1u, __ATOMIC_RELEASE);
    }
    /* A playback page provider covers stock's PLAY entry (spinner, text, then
     * the complete single-frame page) with the module's one-pixel window.
     * Stock's OSD pass is still staged into its own buffer; only the window
     * base keeps it off the panel, so no clear runs per pass. The page's own
     * first requested frame takes the window over and ends the cover, so an
     * armed cover can never keep the page itself off the panel. */
    /* The page's exit cover: stock commits its playback screen (date, file,
     * exposure line) until the mode change, then shows that screen over black
     * until it redraws for REC (emulator, um8e: ~300 ms, then ~700 ms). Those
     * commits keep the blank until stock's REC redraw; the provider also
     * drops the cover, bounded. */
    if (__atomic_load_n(&FM_playback_cover.armed, __ATOMIC_ACQUIRE) ==
            FM_XPP_PLAYBACK_COVER_EXIT && (ui_mode != MODE_PLAY || ui_mode_pending)) {
        if (ui_mode != MODE_PLAY && !ui_mode_pending) {
            /* Stock redraws for REC into the buffer that still holds its
             * playback screen (same base, emulator): two rows of it, the
             * date line and the exposure line, tell the redraw. */
            const unsigned int base = __atomic_load_n(&FM_stock_base, __ATOMIC_RELAXED);
            unsigned int sum = 1u;
            if (base >= 0x01000000u && base < 0x10000000u) {
                const volatile unsigned int *row = (const volatile unsigned int *)base;
                for (unsigned int x = 0; x < 720u; ++x)
                    sum += row[20u * 720u + x] * 3u + row[460u * 720u + x];
            }
            if (!FM_exit_base) FM_exit_base = sum | 1u;
            else if ((sum | 1u) != FM_exit_base) {
                FM_xpp_playback_cover_taken(&FM_playback_cover);
                FM_exit_base = 0;
            }
        } else FM_exit_base = 0;
        if (FM_xpp_playback_cover_armed(&FM_playback_cover)) {
            if (scan_ready) FM_program_blank((unsigned int)FM_setup_blank);
            FM_drop();
            return 1;
        }
    }
    if (FM_xpp_playback_cover_armed(&FM_playback_cover) && !retiring) {
        if (!policy.mode_covers) {
            FM_xpp_playback_cover_taken(&FM_playback_cover);
        } else {
            if (scan_ready && FM_is_visible() && FM_requested && panel == FM_requested_panel) {
                /* The page has its own frame: program it and end the entry. The
                 * boundary that acknowledges it is armed like the regular path's. */
                if (!FM_owned() || FM_programmed != FM_requested)
                    FM_program(FM_requested, panel, FM_requested_opacity);
                else FM_keep_opacity(FM_requested_opacity);
                FM_xpp_playback_cover_framed(&FM_playback_cover);
                __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
                FM_arm_boundary();
            } else {
                if (!scan_ready && FM_requested && FM_programmed == FM_requested) {
                    /* Stock switched its window off under the page's frame. As
                     * without a cover, that frame is over: the boundary tells
                     * the page, which draws it again once the window is back. */
                    if (FM_owned()) FM_restore();
                    FM_programmed = 0;
                    FM_requested = 0;
                    __atomic_fetch_and(&FM_visibility, ~1u, __ATOMIC_RELEASE);
                }
                if (!FM_is_visible() && FM_requested) {
                    /* A hidden page's request (the last frame of an earlier
                     * visit) is over: the cover owns the window and its
                     * boundary clears the front. Kept, it would never equal
                     * the front again, and the page could neither export
                     * nor queue its first frame (measured: a second PLAY
                     * visit stayed dark). */
                    FM_requested = 0;
                    __atomic_store_n(&FM_notify_pending, 0u, __ATOMIC_RELAXED);
                }
                if (scan_ready && (!FM_owned() || FM_programmed != (unsigned int)FM_setup_blank))
                    FM_program_blank((unsigned int)FM_setup_blank);
                if (FM_xpp_window_front()) {
                    __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
                    FM_arm_boundary();
                }
            }
            FM_drop();
            return 1;
        }
    }
    const unsigned int switch_blank = FM_settle && programs && FM_is_visible() ?
        FM_XppGL_scanoutBlank() : 0u;
    const unsigned int pending_mode = ui_mode_pending;
    if (!retiring && !scan_ready && !menu_open && FM_programmed &&
        panel == FM_programmed_panel && FM_mode_covers_menu() &&
        (pending_mode == MODE_REC || (!pending_mode && ui_mode == MODE_REC)) &&
        (FM_native_epoch(panel) & 1u)) {
        /* Stock starts this close by disabling window 0, before Focal's
         * task sees the close. Keep the cover ready for the next commit. */
        (void)FM_begin_hide();
    }
    const int native_ready = scan_ready && (FM_native_epoch(panel) & 1u) &&
                             FM_commits_native_output(panel);
    if (!retiring && FM_is_visible() && FM_requested &&
        panel == FM_requested_panel && programs) {
        if (!FM_owned() || FM_programmed != FM_requested)
            FM_program(FM_requested, panel, FM_requested_opacity);
        else FM_keep_opacity(FM_requested_opacity);
    } else if (switch_blank) {
        if (!FM_owned() || FM_programmed != switch_blank) FM_program_blank(switch_blank);
    } else if (!native_ready && FM_has_hidden_cover(panel)) {
        /* Never program a disabled or incompatible window. As soon as
         * stock enables it again, put the old Focal frame over any stale
         * stock base until a fresh, committed output can take its place. */
        if (scan_ready) {
            const unsigned int opacity = !menu_open &&
                __atomic_load_n(&FM_clear_cover_hide, __ATOMIC_ACQUIRE) ==
                __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE) ? 0u : FM_programmed_opacity;
            if (!FM_owned()) FM_program(FM_programmed, panel, opacity);
            else FM_keep_opacity(opacity);
        }
    } else if (FM_window_policy_keeps_request(&policy)) {
        /* The view-mode switch cleared the OSD or stock's window for a
         * commit: leave stock's words until it returns and keep the request.
         * The next stock frame wakes the page to try again. */
        if (!programs) --FM_settle;
        __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
        FM_arm_boundary();
    } else {
        if (FM_owned()) FM_restore();
        FM_programmed = 0;
        FM_requested = 0;
        __atomic_fetch_and(&FM_visibility, ~1u, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
    /* A window-only commit does not run VGLIB's frame-end registration. */
    if (!FM_programmed || FM_programmed != FM_xpp_window_front() || FM_settle ||
        __atomic_load_n(&FM_notify_pending, __ATOMIC_ACQUIRE))
        FM_arm_boundary();
    FM_drop();
    return 1;
}
FM_HOOK_ENTRY_ARGS(xpp_display_commit, FM_xpp_window_commit);

static void FM_finish_boundary(void)
{
    if (!FM_mode_allowed() || !__atomic_load_n(&FM_wait_boundary, __ATOMIC_ACQUIRE)) return;
    /* Stock owns the panel: there is no page frame to publish. */
    if (__atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE)) return;
    ++FM_xpp_window_flight.boundaries;
    if (!FM_take()) {
        ++FM_xpp_window_flight.boundary_owed;
        FM_owe_commit();
        return;
    }
    if (FM_xpp_window_playback_pending()) {
        FM_drop();
        return;
    }
    const unsigned int flags = FM_read(WINDOW_FLAGS);
    const struct FM_XppWindowPolicy policy = FM_policy_from(flags);
    const int panel = FM_panel_now();
    const unsigned int address = FM_owned() && FM_programmed_panel == panel &&
        (FM_window_policy_programs(&policy) ||
         (FM_has_hidden_cover(panel) && FM_stock_scan_ready(flags, panel))) ?
        FM_programmed : 0u;
    const int settled = address ? address == FM_requested : FM_requested == 0;
    const unsigned int prior = __atomic_exchange_n(&FM_front, address, __ATOMIC_RELEASE);
    const int owed = address && settled &&
        __atomic_exchange_n(&FM_notify_pending, 0u, __ATOMIC_ACQ_REL) != 0;
    if (prior != address || (XPP_GL_HARDWARE_MENU_OPACITY && owed)) FM_front_opaque = address && settled && FM_requested_opaque;
    if (address) FM_settle = 0;
    const int switching = FM_settle && FM_is_visible();
    /* Keep listening while stock scans out. The strict gate reopening must
     * wake the exporter even if the confirmed front was already zero. */
    const int stock_ready = switching && !address && FM_window_policy_programs(&policy);
    if (settled && !address && !switching) {
        FM_programmed = 0;
        __atomic_store_n(&FM_wait_boundary, 0u, __ATOMIC_RELEASE);
    }
    const FM_XppWindowBoundary notify = __atomic_load_n(&FM_boundary, __ATOMIC_ACQUIRE);
    FM_drop();
    if (notify && (prior != address || (settled && !address && !switching) ||
                   stock_ready || (owed && address))) {
        ++FM_xpp_window_flight.notifies;
        notify(address);
    }
}

void FM_window_frame_end_aligned(void);
__attribute__((used, noinline)) void FM_window_frame_end_aligned(void)
{
    __atomic_store_n(&FM_boundary_armed, 0u, __ATOMIC_RELEASE);
    FM_finish_boundary();
}
FM_ALIGNED_CALLBACK(FM_window_frame_end, FM_window_frame_end_aligned)

/* A full native subscription queue still delivers the shared event. */
void FM_xpp_window_boundary(unsigned int output, unsigned int event,
    unsigned int unused2, unsigned int unused3)
{
    (void)unused2;
    (void)unused3;
    if (output == LCD_OUTPUT && event == FRAME_END &&
        !__atomic_load_n(&FM_boundary_armed, __ATOMIC_ACQUIRE))
        FM_finish_boundary();
}
FM_HOOK_ENTRY_ARGS_OBSERVER(disp_frame_isr, FM_xpp_window_boundary, 0xe92d4ff0);

int FM_xpp_window_available(void)
{
    return FM_xpp_window_unavailable_reason(0) == 0;
}

unsigned int FM_xpp_window_unavailable_reason(struct FM_XppWindowRegisters *seen)
{
    const unsigned int flags = FM_read(WINDOW_FLAGS);
    const unsigned int front = FM_xpp_window_front();
    const unsigned int extent = FM_read(OUTPUT_EXTENT);
    const unsigned int control = FM_read(OUTPUT_CONTROL);
    const unsigned int format = FM_read(GROUP_FORMAT);
    const unsigned int base = FM_read(WINDOW_BASE);
    if (seen) *seen = (struct FM_XppWindowRegisters){flags, extent, control, format, base, front};
    const struct FM_XppWindowPolicy policy = FM_policy_from(flags);
    return FM_window_policy_reason(&policy);
}

int FM_xpp_window_export_ready(void)
{
    if (!FM_take()) return 0;
    const unsigned int front = FM_xpp_window_front();
    const int ready = FM_requested == front &&
        (!FM_programmed || (FM_programmed == front && FM_programmed_panel == FM_panel_now()) ||
         (FM_settle && FM_programmed == FM_XppGL_scanoutBlank()) ||
         /* The one-pixel window (the PLAY entry cover, or one a dropped cover
          * left behind) does not block the page: its first frame may be
          * exported and the commit that programs it takes the window. */
         FM_programmed == (unsigned int)FM_setup_blank);
    FM_drop_task();
    return ready;
}

void FM_xpp_window_set_boundary(FM_XppWindowBoundary boundary)
{
    __atomic_store_n(&FM_boundary, boundary, __ATOMIC_RELEASE);
}

extern void FM_XppGL_beforeCommit(void) __attribute__((weak));

int FM_xpp_window_queue(unsigned int address, int opaque, unsigned int panel,
                        unsigned int percent)
{
    if (!address || !FM_xpp_window_available() ||
        __atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE) || !FM_take()) return 0;
    if (FM_panel_now() != (int)panel || FM_xpp_window_retiring() ||
        FM_xpp_window_playback_pending() || (!menu_open && FM_has_hidden_cover((int)panel)) ||
        FM_requested != __atomic_load_n(&FM_front, __ATOMIC_ACQUIRE)) {
        FM_drop_task();
        return 0;
    }
    /* Focal replaces stock's window 0 buffer. The translucent pixels expose
     * the live image plane, so a replacement need not wait for a fresh stock
     * menu buffer. Keep tracking a skipped stock base for the later hide. */
    FM_requested = address;
    FM_requested_panel = (int)panel;
    FM_requested_opacity = XPP_GL_HARDWARE_MENU_OPACITY ?
        (percent * FULL_OPACITY + 50u) / 100u : FULL_OPACITY;
    FM_requested_opaque = opaque && FM_requested_opacity == FULL_OPACITY;
    __atomic_store_n(&FM_notify_pending, 1u, __ATOMIC_RELEASE);
    __atomic_fetch_or(&FM_visibility, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
    FM_drop();
    if (FM_XppGL_beforeCommit) FM_XppGL_beforeCommit();
    if (FM_request_commit()) return 1;
    FM_xpp_window_hide();
    return 0;
}

int FM_XppGL_coverStock(const volatile unsigned char *descriptor, int replaces_window)
{
    if (!descriptor || descriptor != vglib_current_output_descriptor ||
        disp_output_descriptor_first_byte(descriptor) == 2u ||
        !FM_is_visible() || !FM_take()) return 0;
    const unsigned int flags = FM_read(WINDOW_FLAGS);
    /* The register holds Focal's base while the window is shown. Either the
     * confirmed front or the sole queued address may scan out. A page that
     * replaces stock window 0 can leave the separate live image visible. */
    const unsigned int base = __atomic_load_n(&FM_stock_base, __ATOMIC_RELAXED);
    const int panel = FM_panel_now();
    const struct FM_XppWindowPolicy policy = FM_policy_from(flags);
    const int covered = panel >= 0 && !FM_xpp_window_retiring() &&
        FM_is_visible() &&
        (replaces_window || (FM_front_opaque && FM_requested_opaque)) &&
        FM_window_policy_covers(&policy) &&
        FM_programmed_panel == panel && FM_owned() && base &&
        FM_read(WINDOW_ORIGIN) == FM_panels[panel].origin_y &&
        FM_read(WINDOW_EXTENT) == FM_panels[panel].window_extent &&
        FM_read(WINDOW_ROW_SKIP) == FM_panels[panel].row_skip &&
        ((FM_read(WINDOW_OPACITY) >> OPACITY_SHIFT) & 0xffu) == FM_programmed_opacity;
    if (covered) FM_invalidate_native(panel);
    FM_drop();
    return covered;
}

FM_NOTICE_EVENT_DEFINE(FM_XppGraphicsAvailable);

void FM_XppGL_stockSkipped(void) { FM_XppVglib_stockPassed(); }
void FM_XppGL_graphicsAvailable(void)
{
    FM_XppVglib_stockPassed();
    FM_XppGraphicsAvailable_emit();
}

/* A stock scene was completed without a pass for a page that will not cover
 * it (a declined entry, a refused lease): ask stock for one OSD pass of the
 * screen it shows now, as the hide path does. Task context. */
void FM_XppGL_stockSceneRedraw(void)
{
    if (!FM_mode_allowed()) return;
    disp_osd_present_request();
}

void FM_XppGL_awaitStockScene(int on)
{
    __atomic_store_n(&FM_await_stock_scene, on != 0, __ATOMIC_RELEASE);
}

void FM_XppGL_stockHandoffReturned(void)
{
    FM_invalidate_native(FM_committed_panel());
}

/* VGLIB task, on every stock message (vglib.c). */
void FM_xpp_window_begin_native_request(void)
{
    FM_native_request_panel = FM_committed_panel();
    FM_native_request_epoch = FM_native_epoch(FM_native_request_panel);
    FM_native_request_screen = osd_current_screen;
    FM_native_generation = __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE);
}

/* ---- Overlay opacity (lib/screen, fm_screen_overlay_opacity.h) ----------
 * A page over live view dims only in REC, and stock's own OSD plane dims only
 * in REC, outside a menu, while no page is shown. SET-UP and playback keep
 * stock's opacity. */
unsigned int FM_xpp_page_percent(void)
{
    return ui_mode == MODE_REC ? FM_Screen_menuOpacity() : 100u;
}

void FM_xpp_alpha_scale(unsigned int address, unsigned int words, unsigned int percent)
{
    volatile unsigned int *pixel = (volatile unsigned int *)(address & ~3u);
    unsigned int index;
    if (percent >= 100u) return;
    for (index = 0; index < words; ++index) {
        const unsigned int word = pixel[index];
        const unsigned int alpha = word & 0xffu;
        if (alpha) pixel[index] = (word & ~0xffu) | ((alpha * percent + 50u) / 100u);
    }
}

static unsigned int FM_indicator_percent(void)
{
    /* menu_open is set for the native menu and for Q; a shown page already
     * owns the window, so the stock plane is not on the panel. */
    if (ui_mode != MODE_REC || menu_open || FM_is_visible() || FM_committed_owned()) return 100u;
    return FM_Screen_indicatorOpacity();
}

/* Stock's shooting overlay is one straight A,B,G,R scanout buffer in its own
 * window 0. Scale its per-pixel alpha for this stock OSD pass, before stock
 * stages the buffer: the display then blends the overlay with the live video
 * at the chosen opacity. Stock alternates its two OSD buffers and redraws the
 * scene into the destination of each pass, so one scale per pass is exact.
 * VGLIB task context (the output call), not the display interrupt. */
static void FM_stock_indicator_opacity(unsigned int base, unsigned int mode)
{
    const unsigned int percent = FM_indicator_percent();
    unsigned int width, height, pitch, row;
    if (mode != MODE_REC || percent >= 100u || !base) return;
    const unsigned int extent = __atomic_load_n(&FM_committed.window_extent, __ATOMIC_RELAXED);
    width = (extent >> 16) + 1u;
    height = (extent & 0xfffu) + 1u;
    pitch = (width + (__atomic_load_n(&FM_committed.row_skip, __ATOMIC_RELAXED) & 0x3fffu)) * 4u;
    for (row = 0; row < height; ++row)
        FM_xpp_alpha_scale(base + row * pitch, width, percent);
}

void FM_XppGL_stockWindowOutput(unsigned int base, unsigned int mode, unsigned int screen)
{
    FM_stock_indicator_opacity(base, mode);
    /* Stock can redraw the menu after clearing its open byte. The RECSTART
     * pass can also stage its previous menu buffer, especially on the EVF.
     * Wait for active shooting output to acknowledge the cover. */
    if (mode == MODE_REC && !menu_open &&
        !FM_screen_shoots(screen) && !FM_start_screen_drawn(screen)) return;
    const unsigned int generation = FM_native_generation;
    const int panel = FM_committed_panel();
    const unsigned int epoch = FM_native_request_epoch;
    if (!(epoch & 1u) || panel != FM_native_request_panel ||
        epoch != FM_native_epoch(panel) ||
        generation != __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE)) return;
    __atomic_add_fetch(&FM_native_output.sequence, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&FM_native_output.generation, generation, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_native_output.epoch, epoch, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_native_output.base, base, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_native_output.mode, mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_native_output.screen, screen, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_native_output.panel, panel, __ATOMIC_RELAXED);
    __atomic_add_fetch(&FM_native_output.sequence, 1u, __ATOMIC_RELEASE);
}

void FM_xpp_window_hide(void)
{
    ++FM_xpp_window_flight.hides;
    if (__atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE)) {
        /* A stock screen owns the panel: ask stock for one pass of the screen
         * it shows now (the request a menu close makes), never a commit of
         * ours. Stock's own commit then programs its own window. */
        if (FM_begin_hide()) disp_osd_present_request();
        return;
    }
    /* A translucent menu can leave a native menu buffer underneath it
     * without skipping any stock draws. Invalidate that buffer before hinting
     * the commit that we are hidden; only a post-hide draw can replace us. */
    const int menu_closed = !menu_open && FM_mode_covers_menu();
    if (menu_closed && FM_is_visible()) FM_invalidate_native(FM_committed_panel());
    /* A close already observed at the display boundary has its stock
     * mode-change draw queued. Only an explicit hide needs a new draw. */
    if (!FM_begin_hide() || !__atomic_load_n(&FM_wait_boundary, __ATOMIC_ACQUIRE)) return;
    if (menu_open && __atomic_load_n(&FM_await_stock_scene, __ATOMIC_ACQUIRE)) {
        /* Stock is changing to the screen the page hid for. A pass requested
         * now would draw the screen it is leaving: keep the last frame up
         * until stock draws the new one. */
        if (!(FM_native_epoch(FM_committed_panel()) & 1u)) FM_invalidate_native(FM_committed_panel());
        return;
    }
    const int refresh = FM_native_epoch(FM_committed_panel()) & 1u;
    if (refresh && ((menu_closed && ui_mode == MODE_REC && !ui_mode_pending) ||
        (menu_open && FM_mode_allowed() && FM_panel_geometry_active(FM_read(WINDOW_FLAGS))))) {
        /* A pass already queued before the hide belongs to the old
         * generation. Request the current screen after the hide. */
        __atomic_store_n(&FM_native_requested_hide, __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE),
                         __ATOMIC_RELEASE);
        ++xpp_gl_hide_requests_record[0];
        disp_osd_present_request();
    } else {
        ++xpp_gl_hide_requests_record[1];
        (void)FM_request_commit();
    }
}

/* VGLIB task, while a closed page's scanout lease waits to be released
 * (gl.c, FM_nudge_release). The hidden cover stays until stock commits a
 * freshly drawn OSD, and stock draws the shooting screen only when something
 * on it changes. `again` repeats a request stock never answered. Returns 1
 * when a redraw was requested. */
int FM_xpp_window_request_native(int again)
{
    const int panel = FM_committed_panel();
    const unsigned int hide = __atomic_load_n(&FM_visibility, __ATOMIC_ACQUIRE);
    /* Once per hide: in the emulator, repeated requests kept stock from drawing. The
     * hide asked only if stock's menu had already closed; otherwise ask now. */
    if (FM_has_hidden_cover(panel) && !menu_open && ui_mode == MODE_REC && !ui_mode_pending &&
        (again || __atomic_load_n(&FM_native_requested_hide, __ATOMIC_ACQUIRE) != hide)) {
        __atomic_store_n(&FM_native_requested_hide, hide, __ATOMIC_RELEASE);
        ++xpp_gl_hide_requests_record[2];
        disp_osd_present_request();
        return 1;
    }
    return 0;
}

int FM_xpp_window_stockDisplayActive(void)
{
    return __atomic_load_n(&FM_stock_display, __ATOMIC_ACQUIRE) != 0;
}

void FM_xpp_window_stockDisplay(unsigned int on)
{
    const unsigned int prior = __atomic_exchange_n(&FM_stock_display, on != 0,
                                                   __ATOMIC_ACQ_REL);
    if ((prior != 0) == (on != 0)) return;
    ++FM_xpp_window_flight.stock_displays;
    if (!on) return;
    /* The panel becomes stock's: withdraw the page's request and give the
     * window words back the way stock last staged them, so the stock screen
     * shows now rather than at stock's next commit. Stock's later commits
     * write their own words again (the event-2 writer passes them through
     * while the page is hidden). Task context; the commit interrupt takes the
     * same lock. */
    if (!FM_take()) return;
    if (FM_owned()) FM_restore();
    FM_programmed = 0;
    FM_programmed_panel = -1;
    FM_requested = 0;
    __atomic_store_n(&FM_front, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_notify_pending, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_wait_boundary, 0u, __ATOMIC_RELEASE);
    __atomic_fetch_and(&FM_visibility, ~1u, __ATOMIC_RELEASE);
    FM_drop_task();
}

void FM_xpp_window_stop_exports(void)
{
    __atomic_store_n(&FM_retiring, 1u, __ATOMIC_RELEASE);
}

void FM_xpp_window_playback_departure(void)
{
    if (!FM_take()) return;
    const unsigned int blank = FM_XppGL_scanoutBlank();
    if (blank && (!XPP_GL_EVF_DOUBLE_BUFFER || !FM_xpp_window_retiring()) &&
        !FM_xpp_window_playback_pending() &&
        (FM_front_opaque || !FM_xpp_window_front())) {
        FM_playback_blank = blank;
        __atomic_store_n(&FM_playback_output, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_wait_boundary, 1u, __ATOMIC_RELEASE);
    }
    FM_drop_task();
}

void FM_xpp_window_playback_return(void)
{
    __atomic_store_n(&FM_playback_output, 0u, __ATOMIC_RELEASE);
}

/* Stock's OSD passes in PLAY that began and ended on one screen, in a row. */
static struct { unsigned int began, screen, count; } FM_play_passes;

void FM_xpp_window_play_pass_begins(void)
{
    __atomic_store_n(&FM_play_passes.began, osd_current_screen, __ATOMIC_RELEASE);
}

void FM_XppGL_stockPlayPass(void)
{
    const unsigned int screen = osd_current_screen;
    if (screen != __atomic_load_n(&FM_play_passes.screen, __ATOMIC_RELAXED)) {
        __atomic_store_n(&FM_play_passes.count, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_play_passes.screen, screen, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&FM_play_passes.began, __ATOMIC_ACQUIRE) == screen)
        __atomic_fetch_add(&FM_play_passes.count, 1u, __ATOMIC_RELEASE);
}

unsigned int FM_XppGL_stockPlayPasses(unsigned int screen)
{
    return __atomic_load_n(&FM_play_passes.screen, __ATOMIC_ACQUIRE) == screen ?
        __atomic_load_n(&FM_play_passes.count, __ATOMIC_ACQUIRE) : 0u;
}

/* Stock draws in PLAY only when something on its screen changes. */
void FM_XppGL_requestStockPlayPass(void)
{
    disp_osd_present_request();
}

/* VGLIB has rendered this buffer and is about to stage it in the stock LCD
 * shadow. A display commit by itself can switch between old menu buffers. */
void FM_XppGL_stockPlaybackOutput(unsigned int base)
{
    if (base <= 1u) return;
    unsigned int pending = __atomic_load_n(&FM_playback_output, __ATOMIC_RELAXED);
    if (pending)
        (void)__atomic_compare_exchange_n(&FM_playback_output, &pending, base, 0,
                                          __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

int FM_xpp_window_playback_pending(void)
{
    return __atomic_load_n(&FM_playback_output, __ATOMIC_ACQUIRE) != 0;
}

int FM_xpp_window_retiring(void)
{
    return __atomic_load_n(&FM_retiring, __ATOMIC_ACQUIRE) != 0;
}

void FM_xpp_window_retire(void)
{
    /* A mode departure replaces the entire stock scene. It cannot wait for
     * that scene's redraw to run on the UI task that is changing modes. */
    ++FM_xpp_window_flight.retires;
    if (!FM_xpp_window_quiet()) (void)FM_request_commit();
}

void FM_xpp_window_released(void)
{
    __atomic_store_n(&FM_retiring, 0u, __ATOMIC_RELEASE);
}

unsigned int FM_xpp_window_front(void)
{
    return __atomic_load_n(&FM_front, __ATOMIC_ACQUIRE);
}

/* The page keeps its request while a view-mode switch clears stock's window
 * bits; the presentation must then wait rather than hide the page. */
int FM_xpp_window_settling(void)
{
    const struct FM_XppWindowPolicy policy = FM_policy_from(FM_read(WINDOW_FLAGS));
    return FM_window_policy_keeps_request(&policy);
}

/* The panel stock's latest commit programmed: its output extent says which
 * timing the controller is running. -1 (unknown) reports the last default.
 * Task context: the copy, not the register (FM_committed). */
unsigned int FM_xpp_window_panel(void)
{
    const int panel = FM_committed_panel();
    return panel < 0 ? (unsigned int)LCD_PANEL : (unsigned int)panel;
}

int FM_xpp_window_quiet(void)
{
    /* Playback attaches the blank under the same lock. Once retiring, no
     * new hold can start between this check and releasing the lease. */
    if (XPP_GL_EVF_DOUBLE_BUFFER && !FM_take()) return 0;
    const int quiet = !__atomic_load_n(&FM_wait_boundary, __ATOMIC_ACQUIRE);
    if (XPP_GL_EVF_DOUBLE_BUFFER) FM_drop_task();
    return quiet;
}

unsigned int FM_xpp_window_flight_state(void)
{
    unsigned int state = 0;
    if (FM_is_visible()) state |= FM_XPP_FLIGHT_VISIBLE;
    if (__atomic_load_n(&FM_retiring, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_RETIRING;
    if (__atomic_load_n(&FM_requested, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_REQUESTED;
    if (__atomic_load_n(&FM_programmed, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_PROGRAMMED;
    if (__atomic_load_n(&FM_front, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_FRONT;
    if (__atomic_load_n(&FM_lock, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_LOCKED;
    if (__atomic_load_n(&FM_wait_boundary, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_WAIT_BOUNDARY;
    if (__atomic_load_n(&FM_boundary_armed, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_ARMED;
    if (__atomic_load_n(&FM_commit_owed, __ATOMIC_ACQUIRE)) state |= FM_XPP_FLIGHT_OWED;
    if ((FM_native_epoch(FM_committed_panel()) & 1u)) state |= FM_XPP_FLIGHT_STOCK_AT_SKIP;
    if (FM_committed_owned()) state |= FM_XPP_FLIGHT_OWNED;
    if (FM_xpp_window_stockDisplayActive()) state |= FM_XPP_FLIGHT_STOCK_DISPLAY;
    return state;
}
