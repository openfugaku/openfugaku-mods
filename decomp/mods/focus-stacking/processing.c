/* From the end of a FOCUS BKT series to stack until its stack is shown, and while a stack is made, stock's STORING
 * band across the top of playback, titled FOCUS STACKING with the shots mixed in so far, as in the drafts Chris chose
 * (H10.3, 2026-12-03); under it the stack so far, and stock's busy blocks in the middle of the screen. */
#include "fm_shooting_text.h"
#if !defined(FM_SHOOTING_TEXT_BAND) /* else processing_band.c */
#include "clay.h"
#include "focal_banners.h"
#include "focal_components.h"
#include "focal_layer_layout.h"
#include "focal_layout_text.h"
#include "focal_ui.h"
#include "focus_stacking.h"
#include "fm_work.h"
#include "x70_settings.h" /* X70_SHARED */
#include "x70_menu.h"
#include <string.h>

/* Stock's STORING band in X-E2S playback, 720 x 480: its top and height, and its text's left edge without the SD badge. */
#define BAND_TOP 24
#define BAND_HEIGHT 48
#define TEXT_LEFT 24
#define BAR_HEIGHT 3
static const Clay_Color band = {0, 0, 0, 230}, ink = {220, 220, 220, 255};

/* Stock's busy blocks (overlay_draw_status_spinner) as the X-E2S draws them while playback opens a photo, 720 x 480: a
 * ring of eight around an empty middle, here clockwise from the top left, at stock's places (xe2s-111 0x1b65098, OSD
 * x 306, 317, 328 and y 226, 237, 248). Stock's frames (0x1b6502c) give the place p the color (8 - p + frame) % 8, so the
 * brightest turns clockwise; the grays of the colors and the block size are as the camera showed them (kit 128 run B,
 * series-26.png, stock's first frame). */
#define BLOCK_WIDTH 8
#define BLOCK_HEIGHT 7
#define BLOCKS 8u
/* The blocks are a layer of their own: a step redraws only them, not the band and the preview under it. As one layer
 * with the band, each step redrew the whole screen on CPU0, which the stack shares, and at 125 ms the fit and the maps
 * took three times as long (kit 132). */
#define BLOCK_STEP_MS 125u
static const unsigned char block_place[BLOCKS][2] = {{0, 0}, {13, 0}, {25, 0}, {25, 11}, {25, 22}, {13, 22}, {0, 22}, {0, 11}};
#define BLOCKS_LEFT 344
#define BLOCKS_TOP 226
static const unsigned char color_gray[BLOCKS] = {25, 55, 60, 80, 100, 140, 160, 170};

struct progress {
    struct FocusStacking_Progress now;
    unsigned int step, revision;
    const uint32_t *preview;
};

/* The preview while it is shown, and its revision, for USB readback. */
X70_SHARED const uint32_t *volatile FocusStacking_preview;
X70_SHARED volatile unsigned int FocusStacking_previewRevision;
static volatile unsigned int step;

/* The renderer reads the preview only while the stack is made: the memory is playback's again afterward. */
static int preview_acquire(const struct Focal_LayerGLImage *image)
{
    struct FocusStacking_Progress now;
    return FocusStacking_progress(&now) == 2 && image->pixels == FocusStacking_preview && image->revision == FocusStacking_previewRevision;
}
static void preview_release(void) {}
static const struct Focal_LayerGLImageLease preview_lease = {preview_acquire, preview_release};

static void component(const void *props)
{
    const struct progress *progress = props;
    const int busy = progress->now.message == FocusStacking_Message_NONE;
    unsigned int steps;
    const unsigned int done_steps = FocusStacking_steps(&progress->now, &steps);
    char *title = Focal_layoutText(sizeof FocusStacking_title), *end;
    if (!title) return;
    end = FocusStacking_text(title, &progress->now);
    memcpy(FocusStacking_title, title, (unsigned int)(end - title));
    FocusStacking_title[end - title] = 0;
    const Clay_Dimensions screen = Focal_screenSize();
    const float scale_x = screen.width / 720.0f, scale_y = screen.height / 480.0f;
    if (progress->preview) {
        const struct Focal_LayerGLImage image = {.pixels = progress->preview, .width = FOCUS_STACKING_PREVIEW_WIDTH,
            .height = FOCUS_STACKING_PREVIEW_HEIGHT, .pitch = FOCUS_STACKING_PREVIEW_WIDTH,
            .revision = progress->revision, .lease = &preview_lease};
        CLAY(FOCAL_ID("focus-stacking-preview"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width), CLAY_SIZING_FIXED(screen.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT},
        }) {
            Focal_Image(FOCAL_ID("focus-stacking-preview-image"), &image);
        }
    }
    if (busy) FOCAL_LAYER(FOCAL_ID("focus-stacking-blocks"),
        .layout = {.sizing = {CLAY_SIZING_FIXED((25 + BLOCK_WIDTH) * scale_x), CLAY_SIZING_FIXED((22 + BLOCK_HEIGHT) * scale_y)}},
        .floating = {.offset = {BLOCKS_LEFT * scale_x, BLOCKS_TOP * scale_y}, .attachTo = CLAY_ATTACH_TO_ROOT}) {
        for (unsigned int block = 0; block < BLOCKS; ++block) {
            const unsigned char gray = color_gray[(BLOCKS - block + progress->step) % BLOCKS];
            CLAY(FOCAL_IDI("focus-stacking-block", block), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(BLOCK_WIDTH * scale_x), CLAY_SIZING_FIXED(BLOCK_HEIGHT * scale_y)}},
                .floating = {.offset = {block_place[block][0] * scale_x, block_place[block][1] * scale_y},
                             .attachTo = CLAY_ATTACH_TO_PARENT},
                .backgroundColor = {gray, gray, gray, 255},
            }) {}
        }
    }
    CLAY(FOCAL_ID("focus-stacking-band"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(Focal_screenSize().width), CLAY_SIZING_FIXED(BAND_HEIGHT)},
                   .padding = {.left = TEXT_LEFT},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.offset = {0, BAND_TOP}, .attachTo = CLAY_ATTACH_TO_ROOT},
        .backgroundColor = band,
    }) {
        CLAY_TEXT(((Clay_String){.length = (int32_t)(end - title), .chars = title}),
                  CLAY_TEXT_CONFIG({.fontSize = Focal_theme()->title_page_size, .textColor = ink,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
        /* A shot takes up to a minute on the camera (kit 132 A2): the bar also moves as each one is fitted and aligned. */
        if (steps) {
            FocusStacking_barSteps = done_steps;
            CLAY(FOCAL_ID("focus-stacking-bar"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width * (float)done_steps / (float)steps),
                                      CLAY_SIZING_FIXED(BAR_HEIGHT)}},
                .floating = {.offset = {0, BAND_HEIGHT - BAR_HEIGHT}, .attachTo = CLAY_ATTACH_TO_PARENT},
                .backgroundColor = ink,
            }) {}
        }
    }
}

static const char topic[] = "focus-stacking";

static void turn_blocks(void);
FM_WORK_DEFINE(blocks_work, turn_blocks, FM_PHASE_OVERLAYS);

void FocusStacking_previewed(const uint32_t *pixels)
{
    FocusStacking_preview = pixels;
    ++FocusStacking_previewRevision;
    FocusStacking_progressed(); /* shown now, not at the next step of the blocks */
}

void FocusStacking_progressed(void)
{
    struct FocusStacking_Progress now;
    const int state = FocusStacking_progress(&now);
    if (state != 2)
        FocusStacking_preview = 0;
    if (!state) {
        FM_Work_cancel(&blocks_work);
        Focal_bannerDismiss(topic);
        return;
    }
    if (now.message == FocusStacking_Message_NONE)
        (void)FM_Work_scheduleAfter(&blocks_work, BLOCK_STEP_MS);
    else
        FM_Work_cancel(&blocks_work);
    const struct progress progress = {now, step, FocusStacking_previewRevision, FocusStacking_preview};
    const struct Focal_Banner banner = {.topic = topic, .placement = FOCAL_BANNER_SCREEN, .component = component,
                                        .props = &progress, .props_bytes = sizeof progress, .any_screen = 1};
    (void)Focal_bannerRaise(&banner);
}

static void turn_blocks(void)
{
    ++step;
    FocusStacking_progressed();
}
#endif
