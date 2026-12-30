/* ULTRAFINE in place of stock's FINE artwork. */
#include "api.h"
#include "jpeg_max_display.generated.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "../../include/fm_stock_display.h"
#include "../../include/fm_stock_display_packet.h"
#include "../../include/fm_stock_display_ultrafine.h"
#include "x70_resources.h"
#include "fm_native_state.h"
#include "ui/render/ui_presets.h"
#include "ui/render/ov48b_state.h"
#include "ui/menus/menu_session.h"

#define JPEG_MAX_ARTWORK_EXTERN(name) extern const struct x70_bitmap_resource name;
JPEG_MAX_DISPLAY_ARTWORK(JPEG_MAX_ARTWORK_EXTERN)
#undef JPEG_MAX_ARTWORK_EXTERN
/* Asked for each drawn quality item, on stock's display task. */
X70_SHARED static bool (*volatile taking_ultrafine)(void);
X70_SHARED static bool (*volatile playing_ultrafine)(void);

void FM_StockDisplay_markUltrafine(bool (*taking)(void), bool (*playing)(void))
{
    taking_ultrafine = taking;
    playing_ultrafine = playing;
}

static bool answers(bool (*ask)(void)) { return ask && ask(); }

static long long render_quality_setting(unsigned int setting)
{
    /* Stock presentation switches retain their FINE branch. The extra menu
     * key stays private to Menu/Fn/Q; the canvas filter changes its artwork. */
    if (setting == JPEG_MAX_QUALITY_SETTING && answers(taking_ultrafine)) return 0;
    return FM_STOCK(overlay_setting_value_with_overrides)(setting);
}
FM_HOOK_ENTRY(overlay_setting_value_with_overrides, render_quality_setting);

static int jpeg_quality_display_active(void)
{
    int mode = FM_NativeState_mode();
    return mode == 4 ? answers(playing_ultrafine) : mode == 3 && answers(taking_ultrafine);
}

/* The selected body's stock canvas packet, copied whole; only its resource
 * id and style words are read or replaced (fm_stock_display_packet.h). */
struct jpeg_packet { unsigned int word[FM_STOCK_DISPLAY_PACKET_BYTES / 4]; };
typedef char jpeg_packet_stride[FM_STOCK_DISPLAY_PACKET_BYTES % 4 == 0 ? 1 : -1];
#define PACKET_ID(packet) ((packet)->word[FM_STOCK_DISPLAY_PACKET_ID / 4])
#define PACKET_STYLE(packet) ((packet)->word[FM_STOCK_DISPLAY_PACKET_STYLE / 4])

/* The IMAGE QUALITY rows of lib/menu-shooting/quality name the same texts. */
X70_TEXT_RESOURCE(jpeg_max_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="ULTRAFINE"};
X70_TEXT_RESOURCE(jpeg_max_raw_label) = {.magic=X70_TEXT_RESOURCE_MAGIC, .text="ULTRAFINE+RAW"};
#ifdef JPEG_MAX_FN_CAPTION_FINE
static unsigned short *jpeg_fn_caption(unsigned int resource, int variant)
{
    static unsigned short ultra[] = {'U','L','T','R','A','F','I','N','E',0};
    static unsigned short ultra_raw[] = {'U','L','T','R','A','F','I','N','E','+','R','A','W',0};
    (void)variant;
    if (resource == JPEG_MAX_FN_CAPTION_FINE) return ultra;
    if (resource == JPEG_MAX_FN_CAPTION_FINE_RAW) return ultra_raw;
    return 0;
}
#endif

/* Every packet copy lives in one of these helpers' frames, only while the
 * packet it replaces draws; unchanged packets tail-call the chain with no
 * frame of ours left on UILIB's stack (lib/stock-display README). */
#ifdef JPEG_MAX_FN_CAPTION_FINE
static void __attribute__((noinline)) jpeg_fn_caption_packet(const struct jpeg_packet *original,
                                                             const struct FM_StockDisplayChain *next)
{
    /* Fn's selected caption needs a stock font/fit template plus a
     * scoped native glyph offer; raw mod text IDs have no catalog font. */
    struct jpeg_packet packet = *original;
    unsigned short *(*previous)(unsigned int, int) = x70_resources_catalog_offer;
    unsigned char flags = ov48b_palette.flags;
    int reuse = ov48b_palette.reuse_disabled;
    PACKET_ID(&packet) = PACKET_ID(original) == X70_RESOURCE_ID(jpeg_max_label) ?
        JPEG_MAX_FN_CAPTION_FINE : JPEG_MAX_FN_CAPTION_FINE_RAW;
    ov48b_palette.flags = flags | 0x40;
    ov48b_palette.reuse_disabled = 1;
    x70_resources_catalog_offer = jpeg_fn_caption;
    FM_StockDisplay_next(&packet, next);
    x70_resources_catalog_offer = previous;
    ov48b_palette.flags = flags;
    ov48b_palette.reuse_disabled = reuse;
}
#endif

#ifdef JPEG_MAX_INFO_PLATE
/* The info screen's QUAL plate exists only in the X70 packet layout. */
typedef char jpeg_info_plate_layout[FM_STOCK_DISPLAY_PACKET_TYPE_WORD ? 1 : -1];
extern const struct overlay_canvas_packet jpeg_quality_info_plate, jpeg_quality_info_value;

/* dx, dy: the plate's offset, read before the plate itself draws. */
static void __attribute__((noinline)) jpeg_quality_value_packet(int dx, int dy, const struct FM_StockDisplayChain *next)
{
    struct overlay_canvas_packet value = jpeg_quality_info_value;
    value.id = X70_RESOURCE_ID(jpeg_ultra_fine_message);
    value.x += dx;
    value.y += dy;
    FM_StockDisplay_next(&value, next);
}

/* 1 when stock draws no QUAL value on the information screen, so ULTRAFINE
 * needs its own. In REC the screen classifies IMAGE SIZE 0..11 as L, M or S
 * (X70 ov48b_draw_landscape_status_panel); in playback the image's dimension
 * class 3..8 has a value (status_panel_01ae11a8). menu_session is the
 * playback image's context and reads 0 in REC. */
static int jpeg_quality_value_missing(void)
{
    if (FM_NativeState_mode() == FM_NATIVE_STATE_PLAY)
        return (unsigned int)(menu_session.value->kind_a8 - 3) > 5;
    return (unsigned int)fm_stock_overlay_setting_value_with_overrides(JPEG_MAX_PIXEL_SETTING) > 11;
}
#endif

/* box: draw in the artwork's own box instead of the stock packet's, for a
 * word wider than the stock artwork it replaces. */
static void __attribute__((noinline)) jpeg_replaced_packet(const struct jpeg_packet *original,
                                                           const struct x70_bitmap_resource *replacement,
                                                           int box, const struct FM_StockDisplayChain *next)
{
    struct jpeg_packet packet = *original;
    PACKET_ID(&packet) = X70_RESOURCE_ID(*replacement);
    PACKET_STYLE(&packet) = 5;
    if (box)
        packet.word[FM_STOCK_DISPLAY_PACKET_SIZE / 4] = replacement->width | (unsigned int)replacement->height << 16;
    FM_StockDisplay_next(&packet, next);
}

static void jpeg_quality_packet(void *data, const struct FM_StockDisplayChain *next)
{
    const struct jpeg_packet *original = data;
    unsigned int id = PACKET_ID(original);
    const struct x70_bitmap_resource *replacement = 0;
    int box = 0;
#ifdef JPEG_MAX_FN_CAPTION_FINE
    if (id == X70_RESOURCE_ID(jpeg_max_label) || id == X70_RESOURCE_ID(jpeg_max_raw_label)) {
        jpeg_fn_caption_packet(original, next);
        return;
    }
#endif
    if (jpeg_quality_display_active()) {
#ifdef JPEG_MAX_INFO_PLATE
        if (PACKET_STYLE(original) == 6 && id == JPEG_MAX_INFO_PLATE && jpeg_quality_value_missing()) {
            /* A size stock does not classify has no combined size/quality
             * value. Retain QUAL's native plate and draw the actual quality
             * in its normal value slot. */
            const struct overlay_canvas_packet *plate = data;
            int dx = plate->x - jpeg_quality_info_plate.x, dy = plate->y - jpeg_quality_info_plate.y;
            FM_StockDisplay_next(data, next);
            jpeg_quality_value_packet(dx, dy, next);
            return;
        }
#endif
        /* The body's reviewed FINE artwork. */
#define JPEG_MAX_REPLACE(stock, artwork, artwork_box) \
        if (id == (stock)) { replacement = &(artwork); box = (artwork_box); } else
        JPEG_MAX_DISPLAY_REPLACEMENTS(JPEG_MAX_REPLACE) {}
#undef JPEG_MAX_REPLACE
    }
    if (!replacement) { FM_StockDisplay_next(data, next); return; }
    jpeg_replaced_packet(original, replacement, box, next);
}
FM_STOCK_DISPLAY_FILTER(210, jpeg_quality_packet);
