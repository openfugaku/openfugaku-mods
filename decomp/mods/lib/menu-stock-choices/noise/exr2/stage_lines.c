/* NOISE REDUCTION option list: two lines under the highlighted row naming
 * every stage that row runs, with the values stock uses at the current ISO
 * setting. Stage values:
 *
 * - ISO class = floor((sensitivity - 500) / 100), sensitivity 100 per stop
 *   with ISO 100 = 500 (RAF context 0xad6). ISO 3200 lands in class 4 or 5.
 * - Luma texture strength (FFF44010) = base[class] * factor[class][NR] / 64,
 *   cfgdata keys of scan_extended_gain_base / scan_extended_gain_kind; NR 0
 *   uses 64. generate.py copies the keys; the values are read from cfgdata.
 * - Classes 4+ run the second wide chroma pass and turn both dithers off;
 *   +1/+2 also turn the luma dither off.
 * - Wide chroma fields: cfgdata keys of scan_component_lower_keys[class]. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "x70_menu.h"
#include "ui/record/ui_input_settings.h"
#include "ui/menus/selection_renderer_views.h"
#include "noise_reduction_setting.generated.h"
#include "ui/render/ov48b_state.h"
#include "fm_decimal.h"
#include "target/fm_noise_floor_port.h"
#include <string.h>
#include "fm_ui_input.h"

extern unsigned int ov48u_panel_font;

static const unsigned short base_keys[10] = NOISE_REDUCTION_TEXTURE_BASE_KEYS;
static const unsigned short factor_keys[50] = NOISE_REDUCTION_TEXTURE_FACTOR_KEYS;
static const unsigned short field_keys[10] = NOISE_REDUCTION_WIDE_FIELD_KEYS;

#define KEY_COLOR_LOW ((unsigned int)FM_NOISE_EXR2_COLOR_LOW)
#define KEY_SPECKLE ((unsigned int)FM_NOISE_EXR2_SPECKLE)
#define KEY_OFF ((unsigned int)FM_NOISE_EXR2_OFF)
#define TWO_PASS_CLASS 4
#define WEAKEST_FIELD 63
#define LINE_HEIGHT 20            /* OSD units; two lines fill the 48-unit strip */
#define STRIP_LEFT 12
#define STRIP_WIDTH 616
#define STRIP_TOP 432             /* grid row 19 */
#define LCD_WIDTH 720

/* ISO class range for each FM_UI_INPUT(iso) value (MODE_ISO_*). AUTO
 * values span ISO 200 to their maximum; plain AUTO is taken to reach 6400. */
static const unsigned char class_low[30] = {
    1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 9 };
static const unsigned char class_high[30] = {
    6, 2, 3, 3, 5, 6, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 5, 6, 6, 7, 8, 9 };

static unsigned int texture(unsigned int class, unsigned int nr)
{
    /* nr is the stock choice key: 0 (-2) .. 4 (+2); key 2 (0) is unscaled. */
    unsigned int factor = nr == 2 ? 64 : read_cfgdata_byte(factor_keys[class + nr * 10]);
    return read_cfgdata_byte(base_keys[class]) * factor / 64;
}

static char *put(char *out, const char *text)
{ while (*text) *out++ = *text++; *out = 0; return out; }

/* "57", or "28-45" when the class range gives different values. */
static char *range(char *out, unsigned int low, unsigned int high)
{
    out = FM_putDecimal(out, low);
    if (high != low) { out = put(out, "-"); out = FM_putDecimal(out, high); }
    return out;
}

static char *blotch(char *out, unsigned int class)
{
    out = FM_putDecimal(out, read_cfgdata_byte(field_keys[class]));
    if (class >= TWO_PASS_CLASS) {
        out = put(out, "+");
        out = FM_putDecimal(out, read_cfgdata_byte(field_keys[class]));
    }
    return out;
}

static const char *dither(unsigned int class, unsigned int nr)
{
    int luma = class < TWO_PASS_CLASS && nr <= 2, chroma = class < TWO_PASS_CLASS;
    return luma ? "ON" : chroma ? "CHROMA ONLY" : "OFF";
}

static void lines(unsigned int key, char *luma, char *chroma)
{
    unsigned int iso = (unsigned int)FM_UI_INPUT(iso), low, high, nr;
    char *out;
    if (iso >= 30) iso = 0;
    low = class_low[iso]; high = class_high[iso];
    nr = key <= 4 ? key : 0;               /* the new rows run on stock -2 */

    out = put(luma, "LUMA NR: TEXTURE ");
    if (key <= 4) {
        unsigned int a = texture(low, nr), b = texture(high, nr);
        out = range(out, a < b ? a : b, a < b ? b : a);
    } else out = put(out, "OFF");
    out = put(out, key <= 4 ? " · DEMOSAIC SMOOTH" : " · DEMOSAIC DETAILED");
    out = put(out, " · DITHER ");
    out = put(out, dither(low, nr));
    if (dither(high, nr) != dither(low, nr)) { out = put(out, " OR "); out = put(out, dither(high, nr)); }

    out = put(chroma, "CHROMA NR: KEEP BLOTCH ");
    if (key == KEY_COLOR_LOW) out = FM_putDecimal(out, WEAKEST_FIELD);
    else if (key >= KEY_SPECKLE) out = put(out, "ALL");      /* both wide passes off */
    else {
        out = blotch(out, low);
        if ((low >= TWO_PASS_CLASS) != (high >= TWO_PASS_CLASS) ||
            read_cfgdata_byte(field_keys[low]) != read_cfgdata_byte(field_keys[high])) {
            out = put(out, " OR "); out = blotch(out, high);
        }
    }
    out = put(out, key == KEY_OFF ? " · SPECKLE OFF" : " · SPECKLE ON");
    out = put(out, key >= KEY_SPECKLE ? " · BLUR OFF" : " · BLUR ON");
}

X70_SHARED unsigned int noise_reduction_lines_status;
/* The last lines drawn, for walkthroughs. */
X70_SHARED char noise_reduction_lines_text[2][96];

static int shows_lines(unsigned int key)
{
    return key <= KEY_OFF && key != 5 && !FM_NoiseFloor_hidden();
}

static const char *describe(unsigned int key)
{
    static char text[2 * sizeof noise_reduction_lines_text[0]];
    char chroma[sizeof noise_reduction_lines_text[0]];
    if (!shows_lines(key)) return 0;
    lines(key, text, chroma);
    put(put(text + strlen(text), "\n"), chroma);
    return text;
}

static void draw(const struct ov48u_selection_value_request *request)
{
    char luma[96], chroma[96];
    unsigned int key = (unsigned int)request->value, i, font;
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    /* A hidden feature draws no lines: the popup keeps stock's strip. */
    if (!shows_lines(key)) return;
    lines(key, luma, chroma);
    for (i = 0; i < 96; ++i) {
        noise_reduction_lines_text[0][i] = luma[i];
        noise_reduction_lines_text[1][i] = chroma[i];
    }
    /* The list keeps drawing rows after the highlighted one: restore the
     * font, palette and positioning state they rely on. */
    font = ov48u_panel_font; palette = ov48b_palette; halfwords = ov48b_halfwords;
    overlay_fill_grid_cell_box(1, 0x13, 0x20, 0x14, 0x11, 7, 0xcc);  /* stock's note strip */
    overlay_select_panel_font(0xf);
    overlay_set_palette_components(0, 0xff, 0, 0);
    x70_text_native_small_fit_current(STRIP_LEFT, STRIP_TOP + 3, luma, LINE_HEIGHT, STRIP_WIDTH);
    x70_text_native_small_fit_current(STRIP_LEFT, STRIP_TOP + 3 + LINE_HEIGHT + 2, chroma, LINE_HEIGHT, STRIP_WIDTH);
    /* The lines span the help bar: the FujiMod footer must not draw over them. */
    x70_menu_footer_cover(0, LCD_WIDTH);
    overlay_select_panel_font(font);
    ov48b_palette = palette; ov48b_halfwords = halfwords;
}

static void register_lines(void)
{
    noise_reduction_lines_status = (unsigned int)x70_resources_popup_footer_add(
        NOISE_REDUCTION_SETTING, draw, describe);
}
FM_ON(FM_BootScreenOn, register_lines);
