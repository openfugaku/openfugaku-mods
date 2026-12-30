/* Stock's storing spinner (X70 1.10 ov48 overlay_draw_status_spinner, large
 * form): eight 6 pixel squares around an empty center on an 11 pixel pitch.
 * Their gray shades step one square clockwise every two 125 ms ticks of
 * overlay_start_tick_timer. */
#include "Spinner.h"
#include "components_internal.h"
#include "focal_content.h"
#include "fm_elapsed.h"

#define STEP_MS 250u
#define SQUARE 6.0f
#define GAP ((FOCAL_SPINNER_SIZE - 3.0f * SQUARE) / 2.0f)
#define EMPTY 0xff

/* overlay_spinner_large (0x1b437e8) frame 0, row by row; frame n adds n. */
static const unsigned char first_frame[9] = {0, 7, 6, 1, EMPTY, 5, 2, 3, 4};
/* overlay_spinner_colors (0x1b437c8): palette 0x9c..0xa3 of g_01b416d8. */
static const unsigned char grays[8] = {0x19, 0x37, 0x3c, 0x50, 0x64, 0x8c, 0xa0, 0xaa};

static void frame(unsigned int step)
{
    FOCAL_COMPONENT(SpinnerFrame) {
        unsigned int row, column;
        CLAY(FOCAL_ID("spinner"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_SPINNER_SIZE),
                                  CLAY_SIZING_FIXED(FOCAL_SPINNER_SIZE)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = GAP},
        }) {
            for (row = 0; row < 3; ++row) {
                CLAY(FOCAL_IDI("row", row), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(SQUARE)},
                               .childGap = GAP},
                }) {
                    for (column = 0; column < 3; ++column) {
                        const unsigned char shade = first_frame[row * 3u + column];
                        const float gray = shade == EMPTY ? 0.0f : grays[(shade + step) & 7u];
                        CLAY(FOCAL_IDI("square", row * 3u + column), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(SQUARE),
                                                  CLAY_SIZING_FIXED(SQUARE)}},
                            .backgroundColor = {gray, gray, gray, shade == EMPTY ? 0.0f : 255.0f},
                        }) {}
                    }
                }
            }
        }
    }
}

struct spinner_state {
    double started_ms;
    uint32_t content;
    unsigned int step;
    uint8_t started;
};

static void content(const void *context)
{
    const struct spinner_state *state = context;
    frame(state->step);
}

static int move(void *context, uint16_t layer, double now_ms)
{
    struct spinner_state *state = context;
    const double elapsed = FM_Elapsed_sinceMs(now_ms, state->started_ms);
    const unsigned int step = ((uint32_t)elapsed / STEP_MS) & 7u;
    if (step != state->step) {
        state->step = step;
        Focal_Content_refresh(state->content);
    }
    /* The shades hold until the next step: no frame until then. */
    Focal_startMotionAt(layer, now_ms + (double)(STEP_MS - (uint32_t)elapsed % STEP_MS));
    return 0;
}

static int place(void *context, uint16_t layer, double now_ms)
{
    struct spinner_state *state = context;
    if (!state->started) {
        state->started = 1;
        state->started_ms = now_ms;
    }
    Focal_startMotion(layer);
    return 0;
}

void Focal_Spinner(void)
{
    FOCAL_COMPONENT(Spinner) {
        struct spinner_state *state = FOCAL_STATE(struct spinner_state);
        const Clay_ElementId clock = FOCAL_ID("clock"), box = FOCAL_ID("content");
        const Clay_Sizing size = {CLAY_SIZING_FIXED(FOCAL_SPINNER_SIZE),
                                  CLAY_SIZING_FIXED(FOCAL_SPINNER_SIZE)};
        if (!state) return;
        state->content = box.id;
        FOCAL_LAYER(clock, .layout = {.sizing = size}) {
            Focal_Content(box, content, state,
                          (Clay_ElementDeclaration){.layout = {.sizing = size}});
        }
        Focal_own(clock.id, 0, move, place, state);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Spinner",
              .description = "Each frame of the storing spinner, a quarter second apart.", .height = 120) {
    unsigned int step;
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("frames", 48, .childGap = 24) {
            for (step = 0; step < 8; ++step)
                FOCAL_KEYED(step) frame(step);
        }
    }
}
#endif
