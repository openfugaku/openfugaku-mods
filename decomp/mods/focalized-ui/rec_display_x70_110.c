/* X70 1.10: the shooting display Focal draws before stock's first frame
 * (rec_display.h).
 *
 * Each indicator is the canvas packet stock's bottom-row routine draws,
 * ov48_draw_state_sprites_01ab988c
 * (sprite_table[n],
 * aliased as stock_rec_sprites in lib/stock-display/exr2/rec-sprites), copied and chosen as that routine chooses
 * it. The packets pass the stock display filter chain, so lib/films' film
 * icon and HUD LAYOUT's moves apply as in stock's own draw.
 *
 * Stock's helpers (ov48_descriptor_setting_enabled,
 * overlay_setting_value_with_overrides, overlay_ui_value488) read
 * ov48_ui.value / ov48_parameters, the snapshot
 * service_update_copy_overlay_parameters takes only when stock redraws the
 * display, so before stock's first draw they cannot answer: this file reads
 * the same settings live with ui_setting_current_value and
 * ui_input_settings.
 *
 * Stopped at the pilot (REC_DISPLAY.md): the information background, the
 * exposure mode, the photometry anchor and the battery. The display is not
 * complete, so Focalized_recDraw draws what it has and returns 0: the bridge
 * never shows it. */
#include "rec_display.h"
#include "fm_osd_capture.h"

#ifndef FM_FOCALIZED_UI_NATIVE_REC
#define FM_FOCALIZED_UI_NATIVE_REC 0
#endif

#if FM_FOCALIZED_UI_NATIVE_REC
#include "stock_screen.h"
#include "ui/panels/sprites/sprite_state.h"
#include "ui/record/ui_input_settings.h"
#include "ui/render/ui_presets.h"
#include "x70_menu.h"
#include "x70mod.h"

extern unsigned int ui_setting_current_value(unsigned int setting);
extern int overlay_current_override_column(void);
extern unsigned int overlay_current_override_level(void);
extern int ov48b_bitmap_width(unsigned int resource);
extern int ov48b_bitmap_height(unsigned int resource);

/* sprite_table of ov48_draw_state_sprites_01ab988c. */
extern const struct overlay_canvas_packet stock_rec_sprites[170];

enum {
    /* ov48_descriptor_setting_enabled(selector) for the LCD reads DISP.
     * CUSTOM setting 0x236 + selector; 0 shows. */
    SETTING_LCD_SELECTOR_BASE = 0x236,
    SELECTOR_PHOTOMETRY = 7,
    SELECTOR_BATTERY = 0x10,
    SELECTOR_EXPOSURE_MODE = 0x13,
    SELECTOR_BACKGROUND = 0x14,
    SETTING_EXPOSURE_MODE = 0x15e,
    SETTING_PHOTOMETRY = 0x280,
    SETTING_PHOTOMETRY_SPOT = 0x29a,
    SETTING_PHOTOMETRY_LINKED = 0x2c7,
    /* ui_input_settings.disp_mode: the standard display. */
    DISPLAY_STANDARD = 8,
    /* Stock's packet for a box of one color. */
    SOLID_ARTWORK = 0xff000000u,
    STYLE_ARTWORK = 5,
};

static int shown(unsigned int selector)
{
    return ui_setting_current_value(SETTING_LCD_SELECTOR_BASE + selector) == 0;
}

static void draw(unsigned int index)
{
    struct overlay_canvas_packet packet = stock_rec_sprites[index];
    /* OV48_DRAW_POSITIONED_SPRITE(sprite, 0, 0): the routine's origin. */
    packet.unknown_14 = 0;
    packet.unknown_16 = 0;
    Focalized_recPacket(&packet);
}

static void exposure_mode(void)
{
    unsigned int mode;
    if (!shown(SELECTOR_EXPOSURE_MODE)) return;
    draw(14);
    mode = ui_setting_current_value(SETTING_EXPOSURE_MODE);
    if (mode >= 0x1b && mode <= 0x1e) draw(15 + (mode - 0x1b));
}

/* sprite_table[19..26]: eye AF's three icons, else the photometry. */
static void photometry(void)
{
    const int eye = READ(ui_input_settings.eye_af);
    const unsigned int linked = ui_setting_current_value(SETTING_PHOTOMETRY_LINKED);
    const int layout = ov48_mode_state->layout_enabled;
    unsigned int metering;
    if (!shown(SELECTOR_PHOTOMETRY)) return;
    if (eye >= 1 && eye <= 3) {
        draw(22 - (unsigned int)eye);
        return;
    }
    if (linked == 0 && layout != 2) {
        const unsigned int spot = ui_setting_current_value(SETTING_PHOTOMETRY_SPOT);
        if (spot <= 1) draw(23 - spot);
        return;
    }
    if (linked > 1) return;
    metering = ui_setting_current_value(SETTING_PHOTOMETRY);
    if (metering <= 2) draw(24 + metering);
}

/* sprite_table[161..169]. */
static void battery(void)
{
    const unsigned int level = overlay_current_override_level();
    const int column = overlay_current_override_column();
    if (level == 0) {
        if (column >= 2 && column <= 4) {
            if (shown(SELECTOR_BATTERY)) draw(161 + (unsigned int)(4 - column));
            return;
        }
        if (column == 1) draw(164);
        return;
    }
    if (ov48_screen_state->display_selector == 3) return;
    if (level >= 2 && level <= 4) draw(165 + level);
}

int Focalized_recDraw(void)
{
    struct Focalized_StockState stock;

    Focalized_stockClassify(&stock);
    if (stock.mode != FOCALIZED_STOCK_MODE_RECORD || stock.screen != FOCALIZED_STOCK_SHOOTING ||
        READ(ui_input_settings.disp_mode) != DISPLAY_STANDARD)
        return 0;
    if (shown(SELECTOR_BACKGROUND)) draw(13);
    exposure_mode();
    photometry();
    battery();
    return 0;
}

/* Stock's color word: red, green, blue, then opacity in percent. */
static struct FM_OSDColor color(unsigned int word)
{
    const unsigned int percent = word & 0xffu;
    struct FM_OSDColor out = {(unsigned char)(word >> 24), (unsigned char)(word >> 16),
                              (unsigned char)(word >> 8),
                              (unsigned char)((percent > 100u ? 100u : percent) * 255u / 100u)};
    return out;
}

/* Alignment 0 places at the box's start, 1 centers, 2 at its end. */
static int place(int start, int box, int size, int alignment)
{
    return alignment == 1 ? start + (box - size) / 2 : alignment == 2 ? start + box - size : start;
}

int Focalized_recItem(const void *data, struct FM_OSDItem *item)
{
    const struct overlay_canvas_packet *packet = data;
    struct FM_OSDItem out = {0};
    const int x = packet->x + packet->unknown_14, y = packet->y + packet->unknown_16;

    if (packet->type || packet->style != STYLE_ARTWORK) return -1;
    if (!packet->width || !packet->height) return 0;
    out.colors[0] = color(packet->primary_color);
    out.colors[1] = color(packet->secondary_color);
    out.colors[2] = color(packet->tertiary_color);
    if (packet->id == SOLID_ARTWORK) {
        if (!out.colors[0].a) return 0;
        out.type = FM_OSD_SOLID;
        out.x = (short)x;
        out.y = (short)y;
        out.width = packet->width;
        out.height = packet->height;
    } else {
        const int width = ov48b_bitmap_width(packet->id), height = ov48b_bitmap_height(packet->id);
        if (width <= 0 || height <= 0) return -1;
        out.type = FM_OSD_ARTWORK;
        out.source = packet->id;
        out.x = (short)place(x, packet->width, width, packet->horizontal_alignment);
        out.y = (short)place(y, packet->height, height, packet->vertical_alignment);
        out.width = (unsigned short)width;
        out.height = (unsigned short)height;
    }
    out.tag = STYLE_ARTWORK;
    if (packet->clip_width && packet->clip_height) {
        out.clip_left = packet->clip_x;
        out.clip_top = packet->clip_y;
        out.clip_right = (short)(packet->clip_x + packet->clip_width);
        out.clip_bottom = (short)(packet->clip_y + packet->clip_height);
    } else {
        out.clip_left = out.x;
        out.clip_top = out.y;
        out.clip_right = (short)(out.x + out.width);
        out.clip_bottom = (short)(out.y + out.height);
    }
    *item = out;
    return 1;
}
#endif
