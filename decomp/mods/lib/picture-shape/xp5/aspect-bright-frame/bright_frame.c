/* X-E5 1.12 Surround View LINE and Sports Finder. */
#include <stddef.h>
#include "api.h"
#include "fm_late_hooks.h"
#include "fm_xp5_aspect_bright_frame.h"
#include "picture_shape_xp5_aspect_bright_frame_target.generated.h"
#include "geometry.h"

/* Keep the unmodified fields of each stock picture record intact. */
struct FM_ClassicPicture {
    uint64_t stock_header[3];
    uint32_t kind;
    int16_t x, y;
    uint16_t left, top, width, height;
    uint8_t stock_style[12];
    int16_t clip_offset_x, clip_offset_y;
    uint16_t clip_width, clip_height;
    uint8_t stock_payload[44];
};

_Static_assert(offsetof(struct FM_ClassicPicture, x) == 0x1c, "Classic origin");
_Static_assert(offsetof(struct FM_ClassicPicture, left) == 0x20, "Classic position");
_Static_assert(offsetof(struct FM_ClassicPicture, clip_offset_x) == 0x34, "Classic clip");
_Static_assert(sizeof(struct FM_ClassicPicture) ==
               PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES_RECORD_BYTES,
               "Classic picture record layout");

extern void uilib_draw_widget(struct FM_ClassicPicture *item);

static const struct FM_Xp5AspectBrightFrameBinding *binding;

void FM_Xp5AspectBrightFrame_bind(const struct FM_Xp5AspectBrightFrameBinding *callbacks)
{
    __atomic_store_n(&binding, callbacks, __ATOMIC_RELEASE);
}

static const struct FM_Xp5AspectBrightFrameBinding *FM_BrightFrame_binding(void)
{
    return __atomic_load_n(&binding, __ATOMIC_ACQUIRE);
}

/* The mod's branch destinations are out of reach of a conditional branch.
 * Load the verified continuation without consuming an incoming argument. */
#define FM_RESUME(register, operand) \
    "movz " register ", #(%c[" operand "] & 0xffff)\n" \
    "movk " register ", #(%c[" operand "] >> 16), lsl #16\n"

__attribute__((naked)) static void FM_BrightFrame_stock(int x, int y, void *layout)
{
    __asm__ volatile("stp x29, x30, [sp, #-0x50]!\n"
                     FM_RESUME("w16", "resume")
                     "br x16"
                     :: [resume] "i"(PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_RESUME));
}

static const uint32_t *FM_BrightFrame_ui(void)
{
    return aspect_ui_state_pointer;
}

static int FM_BrightFrame_added(const struct FM_Xp5AspectBrightFrameBinding *callbacks,
                                unsigned int aspect)
{
    return callbacks && (aspect == callbacks->borrowed_code || aspect == callbacks->seven_six_code) &&
           !callbacks->hidden();
}

static void FM_BrightFrame_piece(void *context, int x, int y,
                                 struct FM_FrameRect clip)
{
    struct FM_ClassicPicture *item = context;
    item->x = x;
    item->y = y;
    item->clip_offset_x = clip.x;
    item->clip_offset_y = clip.y;
    item->clip_width = clip.width;
    item->clip_height = clip.height;
    uilib_draw_widget(item);
}

static void FM_BrightFrame_classic(const struct FM_Xp5AspectBrightFrameBinding *callbacks,
                                   int x, int y, const uint32_t *ui, struct FM_FrameRect frame)
{
    uint64_t contrast = callbacks->contrast();
    if (contrast >= PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES_CONTRAST_COUNT)
        return;

    const unsigned int *sizes = PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES_VARIANT_DIMENSIONS;
    enum { variants = PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES_VARIANT_COUNT };
    _Static_assert(PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES_VARIANT_DIMENSIONS_COUNT == 2 * variants, "Classic variant dimensions");
    unsigned int dtc = ui[PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_UI_STATE_DTC_OFFSET / 4];
    unsigned int variant = dtc == 1 ? 0 : dtc == 2 ? 1 : callbacks->large_classic_picture() ? 3 : 2;
    const struct FM_ClassicPicture *pictures = (const void *)(uintptr_t)PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_CLASSIC_PICTURES;
    struct FM_ClassicPicture item = pictures[variants * contrast + variant];
    item.left = x;
    item.top = y;
    item.width = sizes[2 * variant];
    item.height = sizes[2 * variant + 1];

    FM_BrightFrame_corners(frame, item.width, item.height, FM_BrightFrame_piece, &item);
}

__attribute__((used)) static void FM_BrightFrame_draw(int x, int y, void *layout, uintptr_t caller)
{
    /* Stock still sets up its layer and clears its temporary widgets even
     * when the active aspect has no bitmap. */
    FM_BrightFrame_stock(x, y, layout);
    const struct FM_Xp5AspectBrightFrameBinding *callbacks = FM_BrightFrame_binding();
    const uint32_t *ui = FM_BrightFrame_ui();
    if (!ui || !FM_BrightFrame_added(
                   callbacks, ui[PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_UI_STATE_ASPECT_OFFSET / 4]))
        return;

    unsigned int left = aspect_bright_frame_scale_x(aspect_bright_frame_rect(0));
    unsigned int top = aspect_bright_frame_scale_y(aspect_bright_frame_rect(1));
    unsigned int width = aspect_bright_frame_scale_x(aspect_bright_frame_rect(2));
    unsigned int height = aspect_bright_frame_scale_y(aspect_bright_frame_rect(3));
    if (width < 4 || height < 4)
        return;

    /* The EVF and rear display use different logical widths. Keep full-width
     * and full-height frames visible at the canvas edge. */
    unsigned int display = ui[PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_UI_STATE_DISPLAY_OFFSET / 4];
    unsigned int canvasWidth = FM_BrightFrame_canvasWidth(display);
    /* Half-press leaves the Classic HUD. The configured display mode still
     * identifies Classic Display while the half-press renderer is active. */
    const int classic = caller == PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_CLASSIC_RETURN ||
                        (caller == PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_HALF_PRESS_RETURN &&
                         ui_display_mode == PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_CLASSIC_DISPLAY_MODE);
    struct FM_FrameRect frame;
    if (!FM_BrightFrame_clip(left, top, width, height, canvasWidth, classic, &frame))
        return;
    if (classic) {
        FM_BrightFrame_classic(callbacks, x, y, ui, frame);
        return;
    }

    struct FM_FrameRect edges[4];
    if (!FM_BrightFrame_edges(frame, edges))
        return;

    for (unsigned int i = 0; i < 4; ++i)
        callbacks->draw_line(edges[i].x, edges[i].y, edges[i].width, edges[i].height);
}

__attribute__((naked)) static void FM_BrightFrame_entry(void)
{
    /* The late B leaves the stock BL's return address in x30. Pass it as
     * the fourth argument without replacing it with a new link address. */
    __asm__ volatile("mov x3, x30\n"
                     "b FM_BrightFrame_draw");
}

static void FM_BrightFrame_ratio(const struct FM_Xp5AspectBrightFrameBinding *callbacks,
                                 unsigned int aspect, unsigned short ratio[2])
{
    if (aspect == callbacks->seven_six_code) {
        ratio[0] = 7;
        ratio[1] = 6;
        return;
    }
    callbacks->applied_ratio(ratio);
    if (ratio[0] && ratio[1] && callbacks->native(ratio) < 0)
        return;
    ratio[0] = 65;
    ratio[1] = 24;
}

__attribute__((used)) static uint64_t FM_BrightFrame_sportsDimensions(void)
{
    const struct FM_Xp5AspectBrightFrameBinding *callbacks = FM_BrightFrame_binding();
    unsigned int aspect = FM_BrightFrame_ui()[PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_UI_STATE_ASPECT_OFFSET / 4];
    if (!FM_BrightFrame_added(callbacks, aspect))
        return 0;

    unsigned short ratio[2];
    FM_BrightFrame_ratio(callbacks, aspect, ratio);
    uint32_t crop[2];
    callbacks->crop(ratio, FM_BrightFrame_full, crop);
    return ((uint64_t)crop[0] << 32) | crop[1];
}

__attribute__((naked)) static void FM_BrightFrame_sportsCrop(void)
{
    /* Stock already classified the aspect in w19. Keep its normal early
     * exits and zoom calculation, supplying only the two missing dimensions. */
    __asm__ volatile("mov w26, #0\n"
                     "mov w27, #0\n"
                     "cbz w19, 1f\n"
                     "bl FM_BrightFrame_sportsDimensions\n"
                     "mov w26, w0\n"
                     "lsr x27, x0, #32\n"
                     "1:\n"
                     FM_RESUME("w16", "resume")
                     "br x16"
                     :: [resume] "i"(PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_DIMENSIONS_RESUME));
}

__attribute__((used)) static int FM_BrightFrame_sportsTall(unsigned int aspect)
{
    const struct FM_Xp5AspectBrightFrameBinding *callbacks = FM_BrightFrame_binding();
    if (!FM_BrightFrame_added(callbacks, aspect))
        return 0;
    unsigned short ratio[2];
    FM_BrightFrame_ratio(callbacks, aspect, ratio);
    return 2u * ratio[0] < 3u * ratio[1];
}

__attribute__((naked)) static void FM_BrightFrame_sportsRescale(void)
{
    /* Honor the stock condition first, and keep the four live registers
     * across the aspect predicate. */
    __asm__ volatile("b.eq 2f\n"
                     "stp x0, x1, [sp, #-32]!\n"
                     "stp x2, x3, [sp, #16]\n"
                     "bl FM_BrightFrame_sportsTall\n"
                     "mov w16, w0\n"
                     "ldp x2, x3, [sp, #16]\n"
                     "ldp x0, x1, [sp], #32\n"
                     "cbnz w16, 2f\n"
                     FM_RESUME("w16", "skip")
                     "br x16\n"
                     "2:\n"
                     FM_RESUME("w16", "apply")
                     "br x16"
                     :: [skip] "i"(PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_RESCALE_SKIP),
                        [apply] "i"(PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_RESCALE_APPLY));
}

const FM_LateHook FM_LateHook_deferred_aspect_bright_frame[] = {
    {PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_SITE,
     (uintptr_t)FM_BrightFrame_entry,
     PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_BRIGHT_FRAME_WORD, 0},
    {PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_DIMENSIONS_SITE,
     (uintptr_t)FM_BrightFrame_sportsCrop,
     PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_DIMENSIONS_WORD, 0},
    {PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_RESCALE_SITE,
     (uintptr_t)FM_BrightFrame_sportsRescale,
     PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_ASPECT_SPORTS_RESCALE_WORD, 0},
};

void FM_Xp5AspectBrightFrame_tryHooks(void)
{
    static unsigned int state;
    const struct FM_Xp5AspectBrightFrameBinding *callbacks = FM_BrightFrame_binding();
    if (!callbacks || callbacks->hidden() ||
        *(const volatile uint8_t *)(uintptr_t)PICTURE_SHAPE_XP5_ASPECT_BRIGHT_FRAME_UILIB_TEXT_READY != 1)
        return;
    unsigned int idle = 0;
    if (!__atomic_compare_exchange_n(&state, &idle, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return;

    for (unsigned int i = 0; i < sizeof FM_LateHook_deferred_aspect_bright_frame /
                                  sizeof *FM_LateHook_deferred_aspect_bright_frame; ++i) {
        FM_LateHookResult result;
        FM_LateHook_apply(&FM_LateHook_deferred_aspect_bright_frame[i], &result);
        if (result.result != FM_LateHookStatus_WRITTEN &&
            result.result != FM_LateHookStatus_ALREADY_WRITTEN) {
            __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
            return;
        }
    }
    __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
}
