/* lib/menu/screen-overlays on the X-T4 2.12: the painters run when stock programs an LCD controller.
 *
 * The X-T4's vglib does not call osd_present_display per frame (camera, 2026-11-28: the present
 * hook of ../xp4/overlay.c ran 0 times over a minute of shooting screen and menu; the stock
 * present ran only during boot). Its displays scan the picture layer the LCD controllers point
 * at, and stock programs each controller from a RAM image of its registers every frame, also
 * after the camera wakes. For each controller whose picture layer is a 900x600 (rear screen, rows
 * padded to 912 pixels; the X-T3's is 720x480) or 1280x960 (viewfinder) A,B,G,R surface, the
 * painters draw into the surface the image names before the controller is pointed at it, paced by
 * a stock timer (SILENT_PROGRAMMINGS). What a pass no longer draws is taken back
 * (screen_overlay_draw), and the changed pixels are cleaned from the data cache. Painting from the
 * display frame interrupt (line 80) hung the camera late in boot (painters are not interrupt-safe),
 * and reading the controllers' own registers stalled it at boot. */
#include <stdint.h>
#include "x70mod.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "x70_osd_frame.h"
#include "x70_screen_overlay.h"
#include "../registry.h"
#include "own_layer.h"
#include "fm_elapsed.h"

#ifndef FM_OWN_LAYER
#define FM_OWN_LAYER 1
#endif

#define LCD_WIDTH 900
#define LCD_HEIGHT 600
#define EVF_WIDTH 1280
#define EVF_HEIGHT 960
#define CACHE_LINE 32u
#define TICK_MS 50
#define UI_MODE_REC 3

extern volatile unsigned char ui_mode, menu_open;

/* Switching between some menu categories clears menu_open for about 160 ms while the menu stays on
 * screen (camera, 240 fps video, 2026-11-28: into SET UP from FLASH SETTING, into MY MENU). Passes
 * in that time saw live view: the BUILD OVERLAY identity jumped to its live-view place, and the
 * take-back made the menu footer's pixels transparent, a hole in the menu that showed live view
 * (stock did not repaint there during the switch, so the hashes still matched). Entering live view
 * (REC with no menu) therefore runs no pass for MENU_SETTLE_TICKS ticks of the pacing timer (0.4 s):
 * a switch back to the menu within that time finds what the last pass drew still in place. Closing
 * a menu repaints the whole surface, so the identity shows in live view 0.4 s later. Camera,
 * 2026-11-28: the rear screen's menu footer stays in place through the switches; the viewfinder's
 * still glitches on them. While the timer is starved, MENU_SETTLE_PROGRAMMINGS ends the wait. */
#define MENU_SETTLE_TICKS 8
#define MENU_SETTLE_PROGRAMMINGS 240
static volatile unsigned int screen_overlay_ticks;
static unsigned int screen_overlay_menu_tick, screen_overlay_settle;
/* Diagnostics: programmings without a pass while entering live view. */
volatile unsigned int screen_overlay_settle_skips;

static int screen_overlay_settling(void)
{
    if (ui_mode != UI_MODE_REC || menu_open) {
        screen_overlay_menu_tick = screen_overlay_ticks;
        screen_overlay_settle = MENU_SETTLE_PROGRAMMINGS;
        return 0;
    }
    if (!screen_overlay_settle) return 0;
    if (FM_Elapsed_waited(screen_overlay_ticks, screen_overlay_menu_tick, MENU_SETTLE_TICKS)) {
        screen_overlay_settle = 0;
        return 0;
    }
    screen_overlay_settle--;
    screen_overlay_settle_skips++;
    return 1;
}

/* Diagnostics: draws per display, flips per controller. */
volatile unsigned int screen_overlay_frame_ticks[2];
volatile unsigned int screen_overlay_flips[2];
X70_SHARED static struct x70_timer screen_overlay_timer;

/* Held while the painters draw (the frame state of lib/osd-image is one global). The X-T3's
 * present hook (xp4/overlay.c), linked here too, draws nothing while this is defined. */
volatile const unsigned char x70_screen_overlay_frame_hooks = 1;
/* Held while the painters draw (the frame state of lib/osd-image is one global). */
static unsigned int screen_overlay_busy;

static int screen_overlay_lock(void)
{
    unsigned int value, failed;
    __asm__ volatile("ldrex %0, [%2]\n\tcmp %0, #0\n\tmovne %1, #1\n\tstrexeq %1, %3, [%2]\n\tclrex"
                     : "=&r"(value), "=&r"(failed) : "r"(&screen_overlay_busy), "r"(1u) : "cc", "memory");
    if (failed) return 0;
    __asm__ volatile("dmb" : : : "memory");
    return 1;
}

static void screen_overlay_unlock(void)
{
    __asm__ volatile("dmb" : : : "memory");
    *(volatile unsigned int *)&screen_overlay_busy = 0;
}


/* What the last pass left in a surface, so the next pass can take back what it no longer draws:
 * stock repaints only the parts of a surface whose own objects changed, so pixels the painters
 * stop drawing (a message that went away, the identity hidden under a message) would stay.
 * The drawn rectangle is kept as pieces of up to PIECE pixels of a row, each with a hash of its
 * pixels after the pass. A piece whose pixels still hash the same was not repainted by stock;
 * where the next pass does not draw, it becomes transparent (what stock leaves where it has no
 * objects). A piece stock repainted keeps stock's pixels. */
#define PIECE 16
#define TRACKED_PIECES 4096
/* Stock programs the rear screen about 61 times a second (camera, 2026-11-28). A pass with the
 * installer's message drawn and hashed on every programming starved the stock tasks below the
 * display task: the installer never got to its write and the dials stopped while live view ran.
 * The stock timer task, which the installer and the dials share, resets a count of programmings
 * on every TICK_MS tick. While it has ticked within SILENT_PROGRAMMINGS (about 10 s) every
 * programming is drawn: the timer may be busy for seconds (the installer reads block 0 at every
 * boot and writes it on an install), and drawing less often then let stock repaint the overlays
 * away (they flickered; camera, 2026-11-28). After that long without a tick (the timer starved, or
 * never started) a surface is drawn every BACKOFF_PROGRAMMINGS programmings, a rate that left the
 * dials responsive on the camera. A foreground painter appearing or going is drawn at once. */
#define SILENT_PROGRAMMINGS 600
#define BACKOFF_PROGRAMMINGS 8
static volatile unsigned int screen_overlay_since_tick;
/* A pass hashes what it drew (for the next pass's take-back) when its rectangle changed, and
 * otherwise every HASH_DRAWS draws: hashing reads the surface, drawing the message only writes it. */
#define HASH_DRAWS 16
/* A pass whose rectangle is too large for pieces (crop bands, a ghost image: full-frame painters, see
 * x70_screen_overlay_register_full_frame) is tracked per row instead, one hash for each row it drew into.
 * Rows are looked up in a bit mask (lib/osd-image x70_osd_frame_row_dirty, rows 0..ROW_WORDS * 32 - 1). Reading
 * those rows is up to two megabytes of uncached OSD, so while the same rows are drawn again each pass hashes
 * only every HASH_DRAWS_ROWS-th row, one row further down each time: all of them in HASH_DRAWS_ROWS passes. */
#define ROW_WORDS 32
#define HASH_DRAWS_ROWS 128
#define TRACKED_SURFACES 4

struct screen_overlay_drawn {
    uint32_t address, stride;          /* address 0: unused */
    int left, top, right, bottom;      /* empty while top >= bottom */
    unsigned int skipped;              /* controller programmings since the last pass */
    unsigned int unhashed;             /* passes since the hashes were taken; rows: the first row hashed last */
    int foreground;                    /* FM_ScreenOverlay_foregroundVisible at the last pass */
    /* 1: the last pass's rectangle was too large for pieces; hash[row] then holds a hash of the columns
     * [left, right) of each row in row_bits (the rows the pass drew into) instead of pieces. */
    int rows;
    uint32_t row_bits[ROW_WORDS];
    uint32_t hash[TRACKED_PIECES];
};

static struct screen_overlay_drawn screen_overlay_drawn[TRACKED_SURFACES] X70_DATA_REGION_BULK(screen_overlay_drawn);
static unsigned int screen_overlay_drawn_next;
static int screen_overlay_row(const uint32_t *bits, int row)
{
    return row >= 0 && row < ROW_WORDS * 32 && (bits[row >> 5] >> (row & 31) & 1u);
}
/* Diagnostics: pieces taken back, pieces stock had repainted. */
volatile unsigned int screen_overlay_erased[2];
/* Diagnostics: passes drawn per display (screen_overlay_frame_ticks counts the programmings seen). */
volatile unsigned int screen_overlay_passes_drawn[2];

/* A surface a pass has drawn into, with this row stride. */
static int screen_overlay_known(uint32_t address, uint32_t stride)
{
    for (unsigned int i = 0; i < TRACKED_SURFACES; i++)
        if (screen_overlay_drawn[i].address == address) return screen_overlay_drawn[i].stride == stride;
    return 0;
}

static struct screen_overlay_drawn *screen_overlay_record(uint32_t address)
{
    struct screen_overlay_drawn *record;
    for (unsigned int i = 0; i < TRACKED_SURFACES; i++)
        if (screen_overlay_drawn[i].address == address) return &screen_overlay_drawn[i];
    record = &screen_overlay_drawn[screen_overlay_drawn_next++ % TRACKED_SURFACES];
    record->address = address;
    record->stride = 0;
    record->top = record->bottom = 0;
    record->rows = 0;
    record->skipped = BACKOFF_PROGRAMMINGS;
    return record;
}

static uint32_t screen_overlay_hash(const uint32_t *pixel, int count)
{
    uint32_t hash = 2166136261u;
    while (count-- > 0) hash = (hash ^ *pixel++) * 16777619u;
    return hash;
}

static int screen_overlay_pieces(int left, int top, int right, int bottom)
{
    int per_row = (right - left + PIECE - 1) / PIECE;
    if (top >= bottom || per_row <= 0 || bottom - top > TRACKED_PIECES / per_row) return 0;
    return per_row * (bottom - top);
}

/* The rows the current pass drew into (draw_cur), and the rows to write back to memory (draw_clean); the lock
 * screen_overlay_lock serializes the passes, so they need no stack. */
static uint32_t screen_overlay_draw_cur[ROW_WORDS], screen_overlay_draw_clean[ROW_WORDS];

/* paint 0: no painters, so the pass only takes back what the last one left. */
static void screen_overlay_draw(uint32_t address, uint32_t width, uint32_t height, uint32_t stride, unsigned int display,
                                int throttle, int paint)
{
    struct screen_overlay_drawn *record = screen_overlay_record(address);
    uint32_t *pixels = (uint32_t *)(uintptr_t)address, words = stride / 4u;
    int left, top, right, bottom, first, last, column_first, column_last, per_row, erased = 0;
    int foreground = FM_ScreenOverlay_foregroundVisible() != 0;
    int old_pieces, rows_mode = 0, rows_same = 0, pieces_erased = 0;

    if (throttle) {
        ++record->skipped;
        if (screen_overlay_since_tick++ >= SILENT_PROGRAMMINGS &&
            record->foreground == foreground && record->skipped < BACKOFF_PROGRAMMINGS) return;
    }
    record->skipped = 0;
    record->foreground = foreground;
    screen_overlay_passes_drawn[display]++;
    old_pieces = record->stride == stride && !record->rows
        ? screen_overlay_pieces(record->left, record->top, record->right, record->bottom) : 0;

    per_row = old_pieces ? (record->right - record->left + PIECE - 1) / PIECE : 0;
    left = top = right = bottom = 0;
    if (paint) {
        x70_osd_frame_begin((void *)(uintptr_t)address, width, height, display);
        x70_osd_frame_stride(words);
        /* The viewfinder shows the rear screen's menu stretched to its frame. */
        if (width == EVF_WIDTH && menu_open) x70_osd_frame_layout(LCD_WIDTH, LCD_HEIGHT);
        x70_screen_overlay_run();
        x70_osd_frame_dirty_rect(&left, &top, &right, &bottom);
        /* A rectangle too large for pieces: track the rows the painters drew into (full-frame painters). */
        if (top < bottom && left < right && bottom <= ROW_WORDS * 32 && !screen_overlay_pieces(left, top, right, bottom)) {
            rows_mode = 1;
            for (int i = 0; i < ROW_WORDS; i++) screen_overlay_draw_cur[i] = 0;
            for (int row = top; row < bottom; row++)
                if (x70_osd_frame_row_dirty(row)) screen_overlay_draw_cur[row >> 5] |= 1u << (row & 31);
        }
        x70_osd_frame_end();
    }

    /* Take back the pieces of the last pass that lie wholly outside this one's rectangle (this pass
     * did not touch them) and still hold what that pass left; a piece partly inside it stays. The
     * steady state, the same rectangle drawn again, reads nothing here. */
    if (old_pieces && (record->left != left || record->top != top || record->right != right || record->bottom != bottom)) {
        for (int i = 0; i < old_pieces; i++) {
            int row = record->top + i / per_row, column = record->left + i % per_row * PIECE;
            int end = record->right - column < PIECE ? record->right : column + PIECE;
            uint32_t *line = pixels + (uint32_t)row * words;
            if (top < bottom && row >= top && row < bottom && end > left && column < right) continue;
            if (screen_overlay_hash(line + column, end - column) != record->hash[i]) { screen_overlay_erased[1]++; continue; }
            for (int x = column; x < end; x++) line[x] = 0;
            screen_overlay_erased[0]++;
            erased = pieces_erased = 1;
        }
    }

    /* The same for a last pass tracked per row: a row it drew into that this pass did not, and that still hashes as
     * the pass left it, becomes transparent over the columns it drew. */
    for (int i = 0; i < ROW_WORDS; i++) screen_overlay_draw_clean[i] = 0;
    if (record->rows && record->stride == stride) {
        rows_same = rows_mode && record->left == left && record->top == top && record->right == right &&
                    record->bottom == bottom;
        for (int i = 0; rows_same && i < ROW_WORDS; i++)
            if (record->row_bits[i] != screen_overlay_draw_cur[i]) rows_same = 0;
        for (int row = record->top; !rows_same && row < record->bottom; row++) {
            uint32_t *line = pixels + (uint32_t)row * words;
            if (!screen_overlay_row(record->row_bits, row)) continue;
            if (rows_mode && screen_overlay_row(screen_overlay_draw_cur, row)) continue;
            if (screen_overlay_hash(line + record->left, record->right - record->left) != record->hash[row]) {
                screen_overlay_erased[1]++;
                continue;
            }
            for (int x = record->left; x < record->right; x++) line[x] = 0;
            screen_overlay_erased[0]++;
            erased = 1;
            screen_overlay_draw_clean[row >> 5] |= 1u << (row & 31);
        }
    }

    /* Remember this pass. */
    record->stride = stride;
    first = top;
    last = bottom;
    column_first = left;
    column_last = right;
    if (erased) {
        if (top >= bottom || record->top < first) first = record->top;
        if (top >= bottom || record->bottom > last) last = record->bottom;
        if (top >= bottom || record->left < column_first) column_first = record->left;
        if (top >= bottom || record->right > column_last) column_last = record->right;
    }
    if (rows_mode) {
        for (int i = 0; i < ROW_WORDS; i++) screen_overlay_draw_clean[i] |= screen_overlay_draw_cur[i];
        if (rows_same) {
            record->unhashed = (record->unhashed + 1u) % HASH_DRAWS_ROWS;
            for (int row = (int)record->unhashed; row < bottom; row += HASH_DRAWS_ROWS)
                if (screen_overlay_row(record->row_bits, row))
                    record->hash[row] = screen_overlay_hash(pixels + (uint32_t)row * words + left, right - left);
            goto clean;
        }
        record->unhashed = 0;
        record->rows = 1;
        record->left = left;
        record->top = top;
        record->right = right;
        record->bottom = bottom;
        for (int i = 0; i < ROW_WORDS; i++) record->row_bits[i] = screen_overlay_draw_cur[i];
        for (int row = top; row < bottom; row++)
            if (screen_overlay_row(record->row_bits, row))
                record->hash[row] = screen_overlay_hash(pixels + (uint32_t)row * words + left, right - left);
        goto clean;
    }
    record->rows = 0;
    if (record->left == left && record->top == top && record->right == right && record->bottom == bottom &&
        ++record->unhashed < HASH_DRAWS)
        goto clean;
    record->unhashed = 0;
    record->left = left;
    record->top = top;
    record->right = right;
    record->bottom = bottom;
    per_row = (right - left + PIECE - 1) / PIECE;
    old_pieces = screen_overlay_pieces(left, top, right, bottom);
    for (int i = 0; i < old_pieces; i++) {
        int row = top + i / per_row, column = left + i % per_row * PIECE;
        int count = right - column < PIECE ? right - column : PIECE;
        record->hash[i] = screen_overlay_hash(pixels + (uint32_t)row * words + column, count);
    }

clean:
    if (first >= last || column_first >= column_last) return;
    for (int row = first; row < last; row++) {
        uint32_t start = address + (uint32_t)row * stride, end = start + (uint32_t)column_last * 4u;
        /* A row-tracked pass, or one that only took rows back, writes back only the rows it drew into or took back. */
        if ((rows_mode || top >= bottom) && !pieces_erased && !screen_overlay_row(screen_overlay_draw_clean, row)) continue;
        for (uint32_t line = (start + (uint32_t)column_first * 4u) & ~(CACHE_LINE - 1u); line < end; line += CACHE_LINE)
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(line) : "memory");
    }
    __asm__ volatile("dsb" : : : "memory");
}

/* Stock keeps a RAM image of each LCD controller's registers and writes them out from it
 * (0x0122e66c: controller i at LCDC_STATE + i * LCDC_STATE_STRIDE + LCDC_SHADOW; i 0 is
 * 0xfff7a000, i 1 0xfffa9000). The painters read only that image: reading a controller's own
 * registers before the display is up stalled the camera at boot (2026-11-28). */
#define LCDC_STATE 0x01ac853cu
#define LCDC_STATE_STRIDE 0xb24u
#define LCDC_SHADOW 0x6e8u
/* Register +0x40 (address high word) is held at +0x30 of the image, +0x44 at +0x34, +0x4c at
 * +0x3c, +0x50 at +0x40 and +0x54 at +0x44. */
#define SHADOW_HIGH 0x30u
#define SHADOW_ADDRESS 0x34u
#define SHADOW_ALTERNATE 0x3cu
#define SHADOW_STRIDE 0x40u
#define SHADOW_SIZE 0x44u
#define SHADOW_SCALE 0x50u
/* A controller's state before the image: +4 is 1 while its requests changed since it was last
 * programmed (0x0122e66c applies them and clears it), and the picture layer's requests, which
 * 0x0122e66c copies into the image (+0xc0 bits 0-1 to the high word, +0xc4 to the address,
 * +0x1d6 to the stride, +0x1cc and +0x1ce to the size). */
#define LCDC_PENDING 0x4u
#define REQUEST_HIGH 0xc0u
#define REQUEST_ADDRESS 0xc4u
#define REQUEST_ALTERNATE 0xccu
#define REQUEST_WIDTH 0x1ccu
#define REQUEST_HEIGHT 0x1ceu
#define REQUEST_STRIDE 0x1d6u
/* The picture layer's scaler requests, 4096-relative: a 900x600 (stride 912) source scaled by
 * 0x0b40/0x0a00 fills a 1280x960 frame exactly. */
#define REQUEST_SCALE_H 0x1d0u
#define REQUEST_SCALE_V 0x1d2u
#define XT4_FOCAL_LCD_STRIDE 912u
#define XT4_EVF_SCALE_H 0x0b40u   /* 900 * 4096 / 1280 = 2880 exact */
#define XT4_EVF_SCALE_V 0x0a00u   /* 600 * 4096 / 960  = 2560 exact */
/* Controller 0 (the viewfinder) shows controller 1's picture layers while its byte +0x48 reads
 * LCDC_MIRRORED (the menus in the viewfinder): 0x0122e66c then assembles a state at
 * LCDC_MIRROR_STATE from controller 0's own fields and controller 1's requests and image, and
 * programs controller 0 from that, never from controller 0's own image. Reading the own image
 * there drew into a viewfinder surface no longer scanned (camera, 2026-11-28: the viewfinder's
 * menu glitched on category switches where the rear screen's did not). */
#define LCDC_MODE 0x48u
#define LCDC_MIRRORED 2u
#define LCDC_MIRROR_STATE 0x01bca228u

static uintptr_t screen_overlay_state(unsigned int slot)
{
    return LCDC_STATE + slot * LCDC_STATE_STRIDE;
}

static int screen_overlay_mirrored(unsigned int slot)
{
    return slot == 0 && *(volatile const unsigned char *)(screen_overlay_state(0) + LCDC_MODE) == LCDC_MIRRORED;
}

/* The display a surface of this size and stride is (0 rear screen, 1 viewfinder), or -1. */
static int screen_overlay_display(uint32_t high, uint32_t address, uint32_t width, uint32_t height, uint32_t stride)
{
    if (high || !address || stride < width * 4u) return -1;
    if (width == LCD_WIDTH && height == LCD_HEIGHT) return 0;
    if (width == EVF_WIDTH && height == EVF_HEIGHT) return 1;
    return -1;
}

/* Optional private double-buffer surface from xpp-osd-publish (weak: 0 when Focal UI is absent). */
extern unsigned int xpp_osd_publish_xt4_surface(unsigned int width, unsigned int height, unsigned int stride_words)
    __attribute__((weak));
/* 1 while an open Focal page's frame hides the live image (weak like the above). */
extern unsigned int xpp_osd_publish_xt4_solid(void) __attribute__((weak));
/* The size fields of a picture layer: of its requests, and of the register image. */
struct xt4_layer_shape {
    uint16_t width, height, scale_h, scale_v, stride; /* stride in pixels */
};
static unsigned char xt4_focal_active[2];
/* The focal surface each controller is programmed with (0: stock's own) and its shape, one decision before every
 * programming, and the surface and shape stock's request named then. A programming that arrives in a state the decision
 * may not run in keeps the last one. */
static volatile uint32_t xt4_focal_scan[2];
static struct xt4_layer_shape xt4_focal_shape[2];
static uint32_t xt4_focal_requested[2];
static struct xt4_layer_shape xt4_focal_requested_shape[2];
/* Diagnostics: programmings in which stock had flipped its own surface since the decision, before 0x0122e66c's copy;
 * those in which stock had changed a size, scale or stride since then; programmings that arrived outside system mode
 * or with interrupts disabled. */
volatile unsigned int screen_overlay_focal_late_flips[2], screen_overlay_focal_late_shapes[2];
volatile unsigned int screen_overlay_focal_undecided[2];

/* A switch between viewfinder and rear screen with a page open: stock starts the live image on the other screen two or
 * three refreshes before its OSD layer, so the live image flashed up at full brightness before the menu (camera, 60 fps
 * video, 2026-12-25). Until the page's frame is on a controller, that controller's image gets no layers
 * (screen_overlay_scan_frames), and the first picture is the menu. Not for longer than BLANK_PROGRAMMINGS, about a
 * second on the rear screen, should stock keep its OSD off for a reason of its own; then not again before a page's frame
 * was shown. */
#define BLANK_PROGRAMMINGS 60u
static unsigned char xt4_blanked[2];
static unsigned int xt4_blanked_for[2];
/* Diagnostics: programmings without layers. */
volatile unsigned int screen_overlay_focal_blanks[2];

static int screen_overlay_focal_solid(void)
{
    return xpp_osd_publish_xt4_solid && xpp_osd_publish_xt4_solid();
}

/* Before a programming: a controller without layers is built anew when it may have them again. Stock's own changes and
 * the redirect ask for that themselves. */
static void screen_overlay_pending_blank(unsigned int controller)
{
    if (!xt4_blanked[controller]) return;
    screen_overlay_focal_blanks[controller]++;
    if (++xt4_blanked_for[controller] >= BLANK_PROGRAMMINGS || !screen_overlay_focal_solid())
        *(volatile unsigned char *)(screen_overlay_state(controller) + LCDC_PENDING) = 1;
}

/* The surface the pending pass drew into before each controller was programmed; 0: none. */
static uint32_t screen_overlay_predrawn[2];

/* Live view (REC with no menu) without a foreground painter: the painters draw into LABEL, a
 * window at the frame's top-left corner (lib/osd-image x70_osd_frame_window), and what they drew
 * is shown on the controller's own picture layer (own_layer.c, between live view and stock's OSD)
 * instead of in stock's surface. Drawn into stock's surface, the identity flickered in the
 * viewfinder in every performance mode while PIC0's bars beside it held (camera, 240 fps video,
 * 2026-11-29): stock's surface and the controller's scan race, PIC0 is FujiMod's alone. Menus and
 * playback draw into stock's surface as before (the menu's OSD is opaque over PIC0), and so do
 * foreground painters (the installer's message is wider than the window). A painter drawing
 * outside the window in live view is clipped: the X-T4's live-view painters are the identity
 * (word at 5,14, version at 5,52 on the rear screen and in the viewfinder). */
#define LABEL_WIDTH 128
#define LABEL_HEIGHT 72
/* PIC0 rows are LABEL_WIDTH pixels apart (a multiple of 32); the box around what was drawn. */
#define LABEL_MARGIN 4
/* Format 0 has no alpha per pixel: the drawn rectangle is a dark box with the painters' pixels
 * composed over black, and the whole layer blends with this alpha: see-through, unless
 * FM_ScreenOverlay_opaqueLabel asked for an opaque box. */
#define LABEL_ALPHA 0xc0
#define LABEL_ALPHA_OPAQUE 0xff
static unsigned char label_opaque;
/* The identity changes rarely: a label pass runs every LABEL_PROGRAMMINGS programmings of a
 * controller (about 15 a second). */
#define LABEL_PROGRAMMINGS 4
static uint32_t label_frame[LABEL_WIDTH * LABEL_HEIGHT] X70_DATA_REGION_BULK(label_frame);                       /* frame pixels A,B,G,R */
/* Both controllers show this one buffer: in live view the identity is drawn at the same frame
 * position and size on the rear screen and in the viewfinder (the data region holds no second). */
static uint32_t label_pixels[LABEL_WIDTH * LABEL_HEIGHT / 2] __attribute__((aligned(32))) X70_DATA_REGION_BULK(label_pixels); /* Y,Y,Cb,Cr */
static int label_left, label_top, label_right, label_bottom;   /* drawn in label_frame by the last pass */
static uint32_t label_converted;        /* hash of what label_pixels holds; 0: nothing */
static uint32_t label_hash[2];          /* of what each controller's layer shows; 0: off */
static unsigned int label_wait[2];
/* A label pass's result reaches the layer only when the controller's next label pass agrees: what
 * the last pass drew, as label_hash (0: nothing), and whether that is still unconfirmed. In the
 * viewfinder single passes came out short, and the layer showed them until the next pass: the
 * identity vanished, box and all, or lost its last characters and the box's right end, for one
 * pass each (camera, 240 fps video through the eyepiece, 2026-11-29: about 46 ms each, twice in
 * 13 s; the rear screen held). */
static uint32_t label_seen[2];
static unsigned char label_unconfirmed[2];
/* Leaving live view turns the layer off after LABEL_OFF_PROGRAMMINGS programmings in a row
 * outside it, so a state that blinks for a programming does not blank the identity for a pass. The
 * layer it leaves on meanwhile lies under a menu's opaque OSD. */
#define LABEL_OFF_PROGRAMMINGS 3
static unsigned int label_outside[2];
/* Diagnostics: label passes, conversions, layers turned off; results that differed from what the
 * layer shows, and those of them the next pass confirmed (the rest were single short passes). */
volatile unsigned int screen_overlay_label_passes[2], screen_overlay_label_converts[2], screen_overlay_label_offs[2];
volatile unsigned int screen_overlay_label_changes[2], screen_overlay_label_confirms[2];

/* Painters that need the whole frame in live view (x70_screen_overlay_register_full_frame): while one of their
 * callbacks returns nonzero the painters draw into stock's surface, as in menus, not into LABEL. */
#define FULL_FRAME_PAINTERS 4
static int (*volatile screen_overlay_full_frame[FULL_FRAME_PAINTERS])(void);
/* Diagnostics: programmings of live view that drew full-frame (per display). */
volatile unsigned int screen_overlay_full_frame_passes[2];

int x70_screen_overlay_register_full_frame(int (*wanted)(void))
{
    if (!wanted) return -22;
    for (unsigned int i = 0; i < FULL_FRAME_PAINTERS; i++) {
        if (screen_overlay_full_frame[i] == wanted) return 0;
        if (!screen_overlay_full_frame[i]) {
            screen_overlay_full_frame[i] = wanted;
            return 0;
        }
    }
    return -28;
}

void FM_ScreenOverlay_opaqueLabel(void)
{
    label_opaque = 1;
}

static int screen_overlay_full_frame_wanted(void)
{
    for (unsigned int i = 0; i < FULL_FRAME_PAINTERS; i++) {
        int (*wanted)(void) = screen_overlay_full_frame[i];
        if (wanted && wanted()) return 1;
    }
    return 0;
}

static int screen_overlay_live(void)
{
    return FM_OWN_LAYER && ui_mode == UI_MODE_REC && !menu_open && !FM_ScreenOverlay_foregroundVisible() &&
           !screen_overlay_full_frame_wanted();
}

static void screen_overlay_label_off(unsigned int slot)
{
    struct own_layer off = {0};
    if (!label_hash[slot]) return;
    own_layer_set(slot, &off);
    label_hash[slot] = 0;
    screen_overlay_label_offs[slot]++;
}

static uint8_t label_clamp(int value) { return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value); }

/* Rows [top, bottom) of columns [left, right) (left and right even) of label_frame into label_pixels
 * from its first pixel, rows LABEL_WIDTH apart: the premultiplied pixels over black, as full-range
 * Y,Y,Cb,Cr pairs. */
static void screen_overlay_label_convert(int left, int top, int right, int bottom)
{
    uint32_t *out = label_pixels;
    for (int row = top; row < bottom; row++) {
        const uint32_t *in = label_frame + (unsigned int)row * LABEL_WIDTH;
        uint32_t *line = out + (unsigned int)(row - top) * (LABEL_WIDTH / 2);
        for (int x = left; x < right; x += 2) {
            int y[2], cb = 0, cr = 0;
            for (int k = 0; k < 2; k++) {
                uint32_t pixel = in[x + k];       /* A,B,G,R bytes: red in bits 24..31 */
                int red = (int)(pixel >> 24), green = (int)(pixel >> 16 & 255), blue = (int)(pixel >> 8 & 255);
                y[k] = (77 * red + 150 * green + 29 * blue) >> 8;
                cb += (-43 * red - 85 * green + 128 * blue) >> 8;
                cr += (128 * red - 107 * green - 21 * blue) >> 8;
            }
            line[(x - left) / 2] = (uint32_t)label_clamp(128 + cr / 2) << 24 | (uint32_t)label_clamp(128 + cb / 2) << 16 |
                                   (uint32_t)label_clamp(y[1]) << 8 | label_clamp(y[0]);
        }
    }
    for (uintptr_t line = (uintptr_t)out & ~(CACHE_LINE - 1u);
         line < (uintptr_t)(out + (unsigned int)(bottom - top) * (LABEL_WIDTH / 2)); line += CACHE_LINE)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(line) : "memory");
    __asm__ volatile("dsb" : : : "memory");
}

/* A label pass for controller slot, whose frame is width x height (display: 0 rear screen, 1 viewfinder). */
static void screen_overlay_label(unsigned int slot, unsigned int display, uint32_t width, uint32_t height)
{
    int left, top, right, bottom;
    uint32_t hash;
    struct own_layer layer = {0};

    if (++label_wait[slot] < LABEL_PROGRAMMINGS) return;
    label_wait[slot] = 0;
    screen_overlay_label_passes[slot]++;
    for (int row = label_top; row < label_bottom; row++)
        for (int column = label_left; column < label_right; column++) label_frame[row * LABEL_WIDTH + column] = 0;
    x70_osd_frame_begin(label_frame, width, height, display);
    x70_osd_frame_window(label_frame, 0, 0, LABEL_WIDTH, LABEL_HEIGHT);
    x70_screen_overlay_run();
    x70_osd_frame_dirty_rect(&left, &top, &right, &bottom);
    x70_osd_frame_end();
    label_left = left;
    label_top = top;
    label_right = right;
    label_bottom = bottom;
    hash = 0;
    if (top < bottom && left < right) {
        left = left - LABEL_MARGIN < 0 ? 0 : (left - LABEL_MARGIN) & ~1;
        top = top - LABEL_MARGIN < 0 ? 0 : top - LABEL_MARGIN;
        right = right + LABEL_MARGIN > LABEL_WIDTH ? LABEL_WIDTH : (right + LABEL_MARGIN + 1) & ~1;
        bottom = bottom + LABEL_MARGIN > LABEL_HEIGHT ? LABEL_HEIGHT : bottom + LABEL_MARGIN;
        hash = 2166136261u;
        hash = (hash ^ (uint32_t)left) * 16777619u;
        hash = (hash ^ (uint32_t)top) * 16777619u;
        hash = (hash ^ (uint32_t)right) * 16777619u;
        hash = (hash ^ (uint32_t)bottom) * 16777619u;
        for (int row = top; row < bottom; row++)
            hash = (hash ^ screen_overlay_hash(label_frame + (unsigned int)row * LABEL_WIDTH + left, right - left)) * 16777619u;
        if (!hash) hash = 1;
    }
    if (hash == label_hash[slot]) {
        label_unconfirmed[slot] = 0;
        return;
    }
    /* A result unlike the layer's waits for the next pass (label_seen). */
    if (!label_unconfirmed[slot] || hash != label_seen[slot]) {
        label_seen[slot] = hash;
        label_unconfirmed[slot] = 1;
        screen_overlay_label_changes[slot]++;
        return;
    }
    label_unconfirmed[slot] = 0;
    screen_overlay_label_confirms[slot]++;
    if (!hash) {
        screen_overlay_label_off(slot);
        return;
    }
    if (hash != label_converted) {
        screen_overlay_label_convert(left, top, right, bottom);
        label_converted = hash;
        screen_overlay_label_converts[slot]++;
    }
    layer.address = (uint32_t)(uintptr_t)label_pixels;
    layer.x = (int16_t)left;
    layer.y = (int16_t)top;
    layer.width = (uint16_t)(right - left);
    layer.height = (uint16_t)(bottom - top);
    layer.pitch = LABEL_WIDTH;
    layer.step_x = layer.step_y = 0x1000;
    layer.alpha = label_opaque ? LABEL_ALPHA_OPAQUE : LABEL_ALPHA;
    own_layer_set(slot, &layer);
    label_hash[slot] = hash;
}

#define FULL_FRAME_PROGRAMMINGS 4
static uint32_t full_frame_last[2];
static unsigned int full_frame_wait[2];

/* Whether a pass left pixels in this surface that the next pass could take back. */
static int screen_overlay_left_pixels(uint32_t address)
{
    for (unsigned int i = 0; i < TRACKED_SURFACES; i++)
        if (screen_overlay_drawn[i].address == address) return screen_overlay_drawn[i].top < screen_overlay_drawn[i].bottom;
    return 0;
}

/* Draws into the surface controller slot is about to scan. */
static void screen_overlay_layer(unsigned int slot)
{
    uintptr_t shadow = (screen_overlay_mirrored(slot) ? LCDC_MIRROR_STATE : screen_overlay_state(slot)) + LCDC_SHADOW;
    volatile const uint32_t *word = (volatile const uint32_t *)shadow;
    uint32_t high = word[SHADOW_HIGH / 4], address = word[SHADOW_ADDRESS / 4];
    uint32_t stride = (word[SHADOW_STRIDE / 4] & 0xfffu) * 4u, size = word[SHADOW_SIZE / 4];
    uint32_t width = size & 0xfffu, height = (size >> 16) & 0xfffu;
    int display = screen_overlay_display(high, address, width, height, stride);
    uint32_t predrawn = screen_overlay_predrawn[slot];
    int live = screen_overlay_live();
    screen_overlay_predrawn[slot] = 0;
    if (live) label_outside[slot] = 0;
    else if (label_outside[slot] < LABEL_OFF_PROGRAMMINGS && ++label_outside[slot] == LABEL_OFF_PROGRAMMINGS) {
        screen_overlay_label_off(slot);
        label_unconfirmed[slot] = 0;
    }
    if (display < 0) return;
    screen_overlay_frame_ticks[display]++;
    if (screen_overlay_settling()) return;
    if (live) {
        /* What an earlier pass drew into stock's surface (a message that went away) goes. */
        if (screen_overlay_left_pixels(address)) screen_overlay_draw(address, width, height, stride, display, 0, 0);
        screen_overlay_label(slot, (unsigned int)display, width, height);
        return;
    }
    /* Drawn a moment ago, before the controller was pointed at it. */
    if (address == predrawn) return;
    /* Live view with a full-frame painter: a pass writes up to two megabytes, and what it draws is static, so a
     * surface drawn into before is redrawn every FULL_FRAME_PROGRAMMINGS programmings (about 15 a second); a surface
     * not seen yet at once. */
    if (ui_mode == UI_MODE_REC && !menu_open && !FM_ScreenOverlay_foregroundVisible() && FM_OWN_LAYER) {
        if (address != full_frame_last[slot]) {
            full_frame_last[slot] = address;
            full_frame_wait[slot] = 0;
        } else if (++full_frame_wait[slot] < FULL_FRAME_PROGRAMMINGS) {
            return;
        } else {
            full_frame_wait[slot] = 0;
        }
        screen_overlay_full_frame_passes[display]++;
    }
    screen_overlay_draw(address, width, height, stride, display, 1, 1);
}

/* Diagnostics: passes drawn into a controller's next surface before it was programmed. */
volatile unsigned int screen_overlay_predraws[2];

/* Before a controller is programmed with a changed surface, draws into that surface, so the frame
 * it scans first already holds the overlays.
 * - Controller 0 (the viewfinder): drawn after the programming (the rear screen's old order), the
 *   viewfinder scanned some frames while the painters were still drawing: the identity showed cut
 *   after a few characters or with its lower rows missing, in every performance mode (camera,
 *   240 fps video through the eyepiece, 2026-11-28). Its changed surface is pending (state `+4`
 *   reads 1) and named by its layer requests, or by controller 1's while it mirrors them.
 * - Controller 1 (the rear screen, and the viewfinder in menus, which mirrors its layers): stock
 *   draws a menu change into the surface not scanned, sets the layer request to it and commits it
 *   at the next 60 Hz tick (0x0122c2b0 from 0x01219dc8); the programming that follows switches
 *   the controller to it. Drawn only after that programming, the surface was scanned without the
 *   overlays first (emulated X-T4 2.12, 2026-11-29: at every menu flip the new surface lacked the
 *   BUILD OVERLAY footer until the pass after the programming). Its request names a new surface
 *   when it differs from the image's.
 * Only a surface a pass has already found in the image is drawn into before it is scanned; any
 * other (a first surface, an address offset by the scaling path of 0x0122e66c) waits for the pass
 * after the programming. */
static void screen_overlay_pending_layer(unsigned int slot)
{
    uintptr_t state = screen_overlay_state(slot), request = screen_overlay_mirrored(slot) ? screen_overlay_state(1) : state;
    uint32_t high, address, width, height, stride;
    int display;
    if (slot == 0 && *(volatile const unsigned char *)(state + LCDC_PENDING) != 1) return;
    high = *(volatile const unsigned char *)(request + REQUEST_HIGH) & 3u;
    address = *(volatile const uint32_t *)(request + REQUEST_ADDRESS);
    if (slot == 1 && address == *(volatile const uint32_t *)(state + LCDC_SHADOW + SHADOW_ADDRESS)) return;
    width = *(volatile const uint16_t *)(request + REQUEST_WIDTH) & 0xfffu;
    height = *(volatile const uint16_t *)(request + REQUEST_HEIGHT) & 0xfffu;
    stride = (*(volatile const uint16_t *)(request + REQUEST_STRIDE) & 0xfffu) * 4u;
    display = screen_overlay_display(high, address, width, height, stride);
    if (display < 0 || !screen_overlay_known(address, stride)) return;
    /* Entering live view: the pass after the programming decides (screen_overlay_settling). */
    if (ui_mode == UI_MODE_REC && !menu_open && screen_overlay_settle) return;
    /* Live view draws on PIC0, not into stock's surface (screen_overlay_label). */
    if (screen_overlay_live()) return;
    screen_overlay_predraws[slot]++;
    screen_overlay_draw(address, width, height, stride, (unsigned int)display, 1, 1);
    screen_overlay_predrawn[slot] = address;
}

/* Stock programs an LCD controller from its RAM image with 0x0122e66c (r0: controller index), in
 * system mode with interrupts enabled, called only by two wrappers: 0x012333c8 for controller 0 and
 * 0x012333dc for controller 1 (emulated X-T4: 60 Hz for controller 1 in live view, menus and playback).
 * That is not a task: a probe mod (emulated, 2026-12-01; not in the tree) saw every call on core 3, on the kernel's
 * system stack (0x87f50, outside the stack of the thread the core was running) with whichever thread
 * was interrupted current (idle3, calc1, timer, keytimer, lenscom, or none): a nested interrupt
 * callback. The viewfinder's controller 0 cannot be run in the emulator.
 * The painters run when the wrapper returns: on a flip that function itself switches the image to
 * the new surface, so at its entry the image still names the old one, and drawing there left every
 * flip's first frame without the overlays (they blinked; emulated X-T4 2.12, 2026-11-28). After it,
 * the image names the surface now scanned. Each wrapper's `pop {r11, pc}` runs the painters first. */
__asm__(".global screen_overlay_programmed_0\n.set screen_overlay_programmed_0, 0x012333d8\n"
        ".global screen_overlay_programmed_1\n.set screen_overlay_programmed_1, 0x012333ec\n");
extern char screen_overlay_programmed_0[], screen_overlay_programmed_1[];
#define POP_R11_PC 0xe8bd8800u

static void screen_overlay_request_shape(uintptr_t request, struct xt4_layer_shape *shape)
{
    shape->width = *(volatile const uint16_t *)(request + REQUEST_WIDTH) & 0xfffu;
    shape->height = *(volatile const uint16_t *)(request + REQUEST_HEIGHT) & 0xfffu;
    shape->scale_h = *(volatile const uint16_t *)(request + REQUEST_SCALE_H) & 0x7fffu;
    shape->scale_v = *(volatile const uint16_t *)(request + REQUEST_SCALE_V) & 0x7fffu;
    shape->stride = *(volatile const uint16_t *)(request + REQUEST_STRIDE) & 0xfffu;
}

/* Has the controller about to be programmed scan the private focal surface instead of the one its
 * picture layer request names, so the display shows the Focal frame: 0x0122e66c's copy takes the address
 * (screen_overlay_scan_address) and the shape (screen_overlay_scan_shape) decided here. The request
 * stays stock's: its setters run in tasks on other cores and take no lock.
 * Returns 1 when handled: the caller then skips the osd-image layer pass, whose surface is no longer
 * scanned.
 *
 * Controller 0 mirrored (the menus in the viewfinder) follows controller 1's request and reads the
 * state 0x0122e66c assembles from it (LCDC_MIRROR_STATE).
 *
 * For a 1280x960 (viewfinder) request the focal 900x600 (stride 912) shape carries the hardware
 * scale factors, so the LCDC scaler stretches the focal frame instead of the GPU compositor (which
 * never redraws it here). */
static int screen_overlay_pending_focal(unsigned int controller)
{
    uintptr_t state, request, shadow_base;
    struct xt4_layer_shape asked, *shape;
    volatile const uint32_t *shadow;
    uint32_t focal_addr;

    if (controller >= 2u || !xpp_osd_publish_xt4_surface) return 0;
    state = screen_overlay_state(controller);
    request = screen_overlay_mirrored(controller) ? screen_overlay_state(1) : state;
    shadow_base = screen_overlay_mirrored(controller) ? LCDC_MIRROR_STATE : state;
    screen_overlay_request_shape(request, &asked);
    focal_addr = xpp_osd_publish_xt4_surface(asked.width, asked.height, asked.stride);
    if (focal_addr) {
        xt4_focal_requested[controller] = *(volatile const uint32_t *)(request + REQUEST_ADDRESS);
        xt4_focal_requested_shape[controller] = asked;
        shape = &xt4_focal_shape[controller];
        *shape = asked;
        if (asked.width == EVF_WIDTH && asked.height == EVF_HEIGHT) {
            shape->width = LCD_WIDTH;
            shape->height = LCD_HEIGHT;
            shape->scale_h = XT4_EVF_SCALE_H;
            shape->scale_v = XT4_EVF_SCALE_V;
            shape->stride = XT4_FOCAL_LCD_STRIDE;
        }
        shadow = (volatile const uint32_t *)(shadow_base + LCDC_SHADOW);
        if (shadow[SHADOW_ADDRESS / 4] != focal_addr ||
            shadow[SHADOW_ALTERNATE / 4] != focal_addr ||
            (shadow[SHADOW_SIZE / 4] & 0x0fff0fffu) != ((uint32_t)shape->height << 16 | shape->width) ||
            (shadow[SHADOW_STRIDE / 4] & 0xfffu) != shape->stride)
            *(volatile unsigned char *)(state + LCDC_PENDING) = 1;
        xt4_focal_active[controller] = 1;
        xt4_focal_scan[controller] = focal_addr;
        return 1;
    }
    xt4_focal_scan[controller] = 0;
    if (xt4_focal_active[controller]) {
        xt4_focal_active[controller] = 0;
        *(volatile unsigned char *)(state + LCDC_PENDING) = 1;
    }
    return 0;
}

__attribute__((used)) void screen_overlay_flip(unsigned int controller)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    /* System mode with interrupts enabled (the nested display interrupt callback) only. */
    if (controller >= 2 || (cpsr & 0x9fu) != 0x1fu) return;
    screen_overlay_flips[controller]++;
    /* The focal surface is scanned: no painter draws into it. */
    if (xt4_focal_active[controller]) return;
    if (!screen_overlay_lock()) return;
    screen_overlay_layer(controller);
    screen_overlay_unlock();
}

__attribute__((naked, used)) void screen_overlay_programmed_entry_0(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #0\n"
        "bl screen_overlay_flip\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "pop {r11, pc}\n");
}

__attribute__((naked, used)) void screen_overlay_programmed_entry_1(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #1\n"
        "bl screen_overlay_flip\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "pop {r11, pc}\n");
}

FM_HOOK_INSN(screen_overlay_programmed_0, screen_overlay_programmed_entry_0, POP_R11_PC);
FM_HOOK_INSN(screen_overlay_programmed_1, screen_overlay_programmed_entry_1, POP_R11_PC);

/* Each wrapper loads its controller's index right before it calls 0x0122e66c (`mov r0, #0` at
 * 0x012333d0, `mov r0, #1` at 0x012333e4): the pending pass runs there, then the thunk replays the
 * load and resumes at the call. */
__asm__(".global screen_overlay_programming_0\n.set screen_overlay_programming_0, 0x012333d0\n"
        ".global screen_overlay_programming_1\n.set screen_overlay_programming_1, 0x012333e4\n");
extern char screen_overlay_programming_0[], screen_overlay_programming_1[];
#define MOV_R0_0 0xe3a00000u
#define MOV_R0_1 0xe3a00001u

__attribute__((used)) void screen_overlay_pending(unsigned int controller)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    if (controller >= 2) return;
    if ((cpsr & 0x9fu) != 0x1fu) {
        screen_overlay_focal_undecided[controller]++;
        return;
    }
    /* PIC0's requests (own_layer.c), applied before 0x0122e66c reads them. */
    own_layer_programming(controller);
    screen_overlay_pending_blank(controller);
    /* Before the lock: a redirected viewfinder or rear screen takes no osd-image pass, so it must
     * not be skipped when a pass elsewhere holds the lock. */
    if (screen_overlay_pending_focal(controller)) return;

    if (!screen_overlay_lock()) return;
    screen_overlay_pending_layer(controller);
    screen_overlay_unlock();
}

/* The thunks below load pc from a literal word of their own. In Thumb code its address must be a multiple of 4 (the
 * load is UNPREDICTABLE otherwise), hence the .balign in each. */
__attribute__((naked, used)) void screen_overlay_programming_entry_0(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #0\n"
        "bl screen_overlay_pending\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #0\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_programming_0 + 4\n");
}

__attribute__((naked, used)) void screen_overlay_programming_entry_1(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #1\n"
        "bl screen_overlay_pending\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, #1\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_programming_1 + 4\n");
}

FM_HOOK_INSN(screen_overlay_programming_0, screen_overlay_programming_entry_0, MOV_R0_0);
FM_HOOK_INSN(screen_overlay_programming_1, screen_overlay_programming_entry_1, MOV_R0_1);

/* The timer only paces: it never draws. A timer callback cut off by sleep never runs again, so a
 * lock it held would stay held (the overlays were gone after waking, camera 2026-11-28). */
static void screen_overlay_frame_tick(void)
{
    screen_overlay_since_tick = 0;
    screen_overlay_ticks++;
}

static void screen_overlay_frame_start(void)
{
    x70_timer_start(&screen_overlay_timer, X70_TIMER_PERIODIC, TICK_MS, screen_overlay_frame_tick);
}
FM_ON(FM_BootBackground, screen_overlay_frame_start);

/* 0x0122e66c copies the request's surface into the register image. The address takes two loads, the address
 * (`ldr r3, [sl, #0xc4]` at 0x0122fa30) and the alternate (`ldr r3, [sl, #0xcc]` at 0x0122fa4c); while a redirect is in
 * force both answer with the focal surface. Writing it into the request before the call was not enough: stock's setter
 * (0x0122c5e0, called from a task on any core, no lock) could put stock's next surface there before the copy, and that
 * refresh showed stock's live view instead of the menu. sl: the state being programmed, a controller's own or
 * LCDC_MIRROR_STATE (controller 0). */
__asm__(".global screen_overlay_copy_address\n.set screen_overlay_copy_address, 0x0122fa30\n"
        ".global screen_overlay_copy_alternate\n.set screen_overlay_copy_alternate, 0x0122fa4c\n");
extern char screen_overlay_copy_address[], screen_overlay_copy_alternate[];
#define LDR_R3_SL_ADDRESS 0xe59a30c4u
#define LDR_R3_SL_ALTERNATE 0xe59a30ccu

__attribute__((used)) uint32_t screen_overlay_scan_address(uintptr_t state, uint32_t offset)
{
    unsigned int controller = state == screen_overlay_state(1);
    uint32_t requested = *(volatile const uint32_t *)(state + offset), focal = xt4_focal_scan[controller];
    if (!focal) return requested;
    if (offset == REQUEST_ADDRESS && requested != xt4_focal_requested[controller])
        screen_overlay_focal_late_flips[controller]++;
    return focal;
}

/* The copy of the request's shape follows the addresses': stride (0x0122fa60), width (0x0122faac), height
 * (0x0122fac0) and the scale factors (0x0122fadc, 0x0122faf0). Right behind it the hook at 0x0122fafc puts the shape
 * that belongs to the focal surface over it in the image. Narrowing the request before the call was not enough: stock's
 * lcdcSetOSDParam (0x0122c6cc, called from a task like the setter above) writes all of these fields at once, and
 * between the narrowing and the copy that left the focal address with stock's 1280x960, stride 1280: the viewfinder
 * showed skewed rows to 44 % of its height and white below for one refresh (camera, 120 fps video, 2026-12-24).
 * The code behind the hook scales the image's fields further where an output needs it, as it does with stock's. */
__asm__(".global screen_overlay_copied_shape\n.set screen_overlay_copied_shape, 0x0122fafc\n");
extern char screen_overlay_copied_shape[];
#define LDRB_R3_SL_1EE 0xe5da31eeu

static void screen_overlay_image_field(uint32_t address, uint32_t mask, uint32_t value)
{
    volatile uint16_t *field = (volatile uint16_t *)(uintptr_t)address;
    *field = (uint16_t)((*field & ~mask) | (value & mask));
}

__attribute__((used)) void screen_overlay_scan_shape(uintptr_t state)
{
    unsigned int controller = state == screen_overlay_state(1);
    const struct xt4_layer_shape *shape = &xt4_focal_shape[controller], *before = &xt4_focal_requested_shape[controller];
    struct xt4_layer_shape now;
    uint32_t image = state + LCDC_SHADOW;
    if (!xt4_focal_scan[controller]) return;
    screen_overlay_request_shape(state, &now);
    if (now.width != before->width || now.height != before->height || now.stride != before->stride ||
        now.scale_h != before->scale_h || now.scale_v != before->scale_v)
        screen_overlay_focal_late_shapes[controller]++;
    screen_overlay_image_field(image + SHADOW_STRIDE, 0xfffu, shape->stride);
    screen_overlay_image_field(image + SHADOW_SIZE, 0xfffu, shape->width);
    screen_overlay_image_field(image + SHADOW_SIZE + 2u, 0xfffu, shape->height);
    screen_overlay_image_field(image + SHADOW_SCALE, 0x7fffu, shape->scale_h);
    screen_overlay_image_field(image + SHADOW_SCALE + 2u, 0x7fffu, shape->scale_v);
}

__attribute__((naked, used)) void screen_overlay_copied_shape_entry(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, sl\n"
        "bl screen_overlay_scan_shape\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "ldrb r3, [sl, #0x1ee]\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_copied_shape + 4\n");
}

__attribute__((naked, used)) void screen_overlay_copy_address_entry(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, sl\n"
        "mov r1, #0xc4\n"
        "bl screen_overlay_scan_address\n"
        "str r0, [sp, #12]\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_copy_address + 4\n");
}

__attribute__((naked, used)) void screen_overlay_copy_alternate_entry(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, sl\n"
        "mov r1, #0xcc\n"
        "bl screen_overlay_scan_address\n"
        "str r0, [sp, #12]\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_copy_alternate + 4\n");
}

FM_HOOK_INSN(screen_overlay_copy_address, screen_overlay_copy_address_entry, LDR_R3_SL_ADDRESS);
FM_HOOK_INSN(screen_overlay_copy_alternate, screen_overlay_copy_alternate_entry, LDR_R3_SL_ALTERNATE);
FM_HOOK_INSN(screen_overlay_copied_shape, screen_overlay_copied_shape_entry, LDRB_R3_SL_1EE);

/* The controller draws frames of its own above all layers: 20 rectangles, two corner frames and four marks, for the
 * AF area, faces and tracking. Stock's shooting code keeps them up to date from a task for as long as no menu of its own
 * is open, so they lay over Focal's pages (camera, 2026-12-25). One word of the requests enables them, copied into the
 * image by one load, `ldr r3, [sl, #0xfc]` at 0x0122e888: while the focal surface is scanned it answers 0. The request keeps
 * stock's word, so the frames are back in the programming that shows stock's surface again, and AF never notices. */
#define REQUEST_FRAMES 0xfcu
__asm__(".global screen_overlay_copy_frames\n.set screen_overlay_copy_frames, 0x0122e888\n");
extern char screen_overlay_copy_frames[];
/* The layers' enable bits, copied into the image just before that load: PIC1 (bits 0 and 4 of +0xf8), PIC0 and the OSD
 * (bits 0 and 4 of +0xf9). */
#define REQUEST_LAYERS 0xf8u
#define SHADOW_LAYERS 0x8u
#define LAYERS_ALL 0x1111u
#define LAYERS_OSD 0x1000u
#define LDR_R3_SL_FRAMES 0xe59a30fcu

__attribute__((used)) uint32_t screen_overlay_scan_frames(uintptr_t state)
{
    unsigned int controller = state == screen_overlay_state(1);
    uint32_t layers = *(volatile const uint16_t *)(state + REQUEST_LAYERS) & LAYERS_ALL;
    int shown = xt4_focal_scan[controller] && (layers & LAYERS_OSD);
    xt4_blanked[controller] = 0;
    if (shown || !screen_overlay_focal_solid()) xt4_blanked_for[controller] = 0;
    else if ((layers & ~LAYERS_OSD) && xt4_blanked_for[controller] < BLANK_PROGRAMMINGS) {
        volatile uint16_t *image = (volatile uint16_t *)(state + LCDC_SHADOW + SHADOW_LAYERS);
        *image = (uint16_t)(*image & ~LAYERS_ALL);
        xt4_blanked[controller] = 1;
        return 0;
    }
    return xt4_focal_scan[controller] ? 0 : *(volatile const uint32_t *)(state + REQUEST_FRAMES);
}

__attribute__((naked, used)) void screen_overlay_copy_frames_entry(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r12, lr}\n"
        "mov r0, sl\n"
        "bl screen_overlay_scan_frames\n"
        "str r0, [sp, #12]\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "ldr pc, 1f\n"
        ".balign 4\n"
        "1: .word screen_overlay_copy_frames + 4\n");
}

FM_HOOK_INSN(screen_overlay_copy_frames, screen_overlay_copy_frames_entry, LDR_R3_SL_FRAMES);
