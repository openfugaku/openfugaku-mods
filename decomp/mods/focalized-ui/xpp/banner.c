#include "stock_text.h"
/* Stock shows the display in use in a white toast when the view mode changes
 * (UI_SETP_DISPLAY_REC 0x325, the property stock's own toast follows; its
 * messages are the captions stock calls 0x014c7074 with, resources
 * 0x366 LCD ONLY, 0x367 EVF ONLY and 0x369 eye icon + EYE SENSOR). Focal's
 * page owns the OSD window that toast is drawn in, so it draws stock's toast
 * itself: stock's own caption for the new value, the bar geometry measured
 * from stock's toast on both panels, and stock's colours.
 *
 * Measured on the X-T20 2.11 graph board (probe stock_toast.py, stock image):
 * LCD bar x 90..629, y 298..329 (540x32), text cap height 19, white #FFFFFF,
 * black text; EVF bar x 128..895, y 477..527 (768x51), cap height 30. In the
 * EVF's logical 720x540 that is x 90, y 335, 540x36 (the panel scale is
 * 1024/720). The bar lives from stock's first toast frame to its removal:
 * 3.35 s measured on the LCD (4.12 s on the EVF; the difference is stock's
 * redraw latency in the emulator), so Focal uses 3.35 s.
 *
 * Duration and geometry are stock facts for this body; the text is stock's
 * resource, so wording and language follow the camera. */
#include "banner.h"
#include "focal_components.h"
#include "focal_layout_text.h"
#include "focal_ui.h"
#include "fm_focal_host.h"
#include "x70_lifetime.h"
#include "xpp_gl.h"
#include <string.h>

struct banner_metrics {
    float x, y, width, height;
    unsigned int font_size;
};
static const struct banner_metrics banner_lcd = XPP_FOCAL_BANNER_LCD_METRICS;
static const struct banner_metrics banner_evf = XPP_FOCAL_BANNER_EVF_METRICS;

extern unsigned int xpp_menu_effective_key(unsigned int property);

volatile unsigned int FM_XppFocal_bannerShows;
volatile char FM_XppFocal_bannerText[XPP_FOCAL_BANNER_TEXT_BYTES];
static unsigned int banner_value, banner_ready, banner_active;
static unsigned int recipe_saved_pending __attribute__((unused)), recipe_saved_banner;
/* The receiver's "SAVED TO MY RECIPES" lands as a toast of its own. */
#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
void FM_ReceiveBySound_saved(void)
{
    recipe_saved_pending = 1;
    FM_FocalHost_schedule();
}
#endif
static char banner_text[XPP_FOCAL_BANNER_TEXT_BYTES];
static struct x70_timer banner_timer;
static volatile unsigned int banner_timer_armed;

static void banner_text_set(const char *source)
{
    unsigned int length = 0;
    if (source) while (length + 1u < sizeof banner_text && source[length]) ++length;
    if (length) memcpy(banner_text, source, length);
    banner_text[length] = 0;
    memcpy((char *)FM_XppFocal_bannerText, banner_text, length + 1u);
}

/* Stock's caption for the display state `value`; 0 when stock shows no toast
 * for it (the switch transient). */
static int banner_text_for(unsigned int value)
{
    unsigned int resource;
    char text[XPP_FOCAL_BANNER_TEXT_BYTES];
    switch (value) {
    case XPP_FOCAL_DISPLAY_REC_LCD: resource = XPP_FOCAL_BANNER_LCD_CAPTION; break;
    case XPP_FOCAL_DISPLAY_REC_EVF: resource = XPP_FOCAL_BANNER_EVF_CAPTION; break;
    case XPP_FOCAL_DISPLAY_REC_EYE: resource = XPP_FOCAL_BANNER_EYE_CAPTION; break;
    default: return 0;
    }
    if (!FM_XppFocal_valueText(resource, text, sizeof text)) return 0;
    banner_text_set(text);
    return banner_text[0] != 0;
}

/* The banner's end must reach the screen: the page's content is otherwise
 * unchanged, so a plain schedule would leave the white bar in the scanout
 * buffer. */
static void banner_end(void)
{
    banner_active = 0;
    recipe_saved_banner = 0;
    FM_FocalHost_redraw();
}

/* The toasts' captions must not appear with glyphs still missing: the first
 * frame of a caption on a page that never drew those letters (the Q grid
 * draws stock artwork) drew "L ONLY" for "LCD ONLY" until the atlas caught
 * up. Queue every caption at both panel sizes whenever the page opens or a
 * banner starts; the prefetch runs inside the layout pass. */
static unsigned int banner_prefetch_pending;

static void banner_prefetch_captions(void)
{
    static const unsigned int captions[3] = {
        XPP_FOCAL_BANNER_LCD_CAPTION, XPP_FOCAL_BANNER_EVF_CAPTION, XPP_FOCAL_BANNER_EYE_CAPTION};
    const unsigned int sizes[2] = {banner_lcd.font_size, banner_evf.font_size};
    char text[XPP_FOCAL_BANNER_TEXT_BYTES];
    unsigned int i, j;
    for (i = 0; i < 3; ++i) {
        if (!FM_XppFocal_valueText(captions[i], text, sizeof text) || !text[0]) continue;
        for (j = 0; j < 2; ++j) {
            const Clay_TextElementConfig config = {.fontSize = (uint16_t)sizes[j]};
            Focal_prefetchText((Clay_StringSlice){.length = (int32_t)strlen(text),
                                                  .chars = text}, &config);
        }
    }
}

static void banner_timer_fire(void)
{
    __atomic_store_n(&banner_timer_armed, 0u, __ATOMIC_RELEASE);
    banner_end();
}

static void banner_arm(void)
{
    if (__atomic_exchange_n(&banner_timer_armed, 1u, __ATOMIC_ACQ_REL)) return;
    if (x70_timer_start(&banner_timer, X70_TIMER_ONESHOT, XPP_FOCAL_BANNER_MS,
                        banner_timer_fire))
        __atomic_store_n(&banner_timer_armed, 0u, __ATOMIC_RELEASE);
}

void FM_XppFocal_bannerPrepare(void)
{
    banner_value = xpp_menu_effective_key(XPP_FOCAL_PROP_DISPLAY_REC);
    banner_ready = 1;
    banner_active = 0;
    recipe_saved_banner = 0;
    banner_prefetch_pending = 1;
}

void FM_XppFocal_bannerStep(void)
{
    unsigned int value;
    if (!banner_ready) {
        FM_XppFocal_bannerPrepare();
        return;
    }
    value = xpp_menu_effective_key(XPP_FOCAL_PROP_DISPLAY_REC);
    if (value != banner_value) {
        banner_value = value;
        recipe_saved_banner = 0;
        banner_active = (unsigned int)banner_text_for(value);
        if (banner_active) {
            ++FM_XppFocal_bannerShows;
            banner_prefetch_pending = 1;
            banner_arm();
        }
    }
#if (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
    if (recipe_saved_pending && !banner_active &&
        !__atomic_load_n(&banner_timer_armed, __ATOMIC_ACQUIRE)) {
        recipe_saved_pending = 0;
        recipe_saved_banner = banner_active = 1;
        banner_text_set("SAVED TO MY RECIPES");
        ++FM_XppFocal_bannerShows;
        banner_arm();
    }
#endif
}

void FM_XppFocal_bannerScreen(void)
{
    const Clay_FloatingAttachPoints top_left = {
        .element = CLAY_ATTACH_POINT_LEFT_TOP,
        .parent = CLAY_ATTACH_POINT_LEFT_TOP};
    if (banner_prefetch_pending) {
        banner_prefetch_pending = 0;
        banner_prefetch_captions();
    }
    if (!banner_active || !banner_text[0]) return;
    /* Stock's toast first shows on the display that took over: while the
     * window still scans the old panel for a frame or two, wait for it. */
    if (!recipe_saved_banner && ((banner_value == XPP_FOCAL_DISPLAY_REC_LCD && FM_xpp_window_panel() != FM_XPP_PANEL_LCD) ||
        (banner_value == XPP_FOCAL_DISPLAY_REC_EVF && FM_xpp_window_panel() != FM_XPP_PANEL_EVF)))
        return;
    const struct banner_metrics *metrics = FM_xpp_window_panel() == FM_XPP_PANEL_EVF ? &banner_evf : &banner_lcd;
    FOCAL_LAYER(FOCAL_ID("focalized-xt20-banner"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(metrics->width), CLAY_SIZING_FIXED(metrics->height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.zIndex = 1000, .offset = {metrics->x, metrics->y}, .attachPoints = top_left,
                     .attachTo = CLAY_ATTACH_TO_PARENT},
        .backgroundColor = (Clay_Color){255, 255, 255, 255}) {
        CLAY_TEXT(((Clay_String){.length = (int32_t)strlen(banner_text),
                                 .chars = banner_text}),
            CLAY_TEXT_CONFIG({.fontSize = (uint16_t)metrics->font_size,
                              .textColor = (Clay_Color){7, 7, 7, 255},
                              .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}
