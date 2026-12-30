/* HIGHLIGHT (PHOTOMETRY value 3) and RAW HIGHLIGHT (4) in stock's names, rows
 * and status icons. photometry_tables.py writes the tables and call sites. */
#include "api.h"
#include "fm_camera_model.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "x70_menu.h"
#include "fm_stock_display.h"
#include "../../include/fm_exposure_added_photometry.h"
#include "highlight_gen.h"

#include <stddef.h>
#include <string.h>
#include "ui/menus/overlay_menu_ui_state.h"
#include "ui/panels/sprites/sprite_record.h"

/* The feature hides HIGHLIGHT: its row leaves the list, and a saved one shows
 * as stock MULTI. Read on stock's display task. */
static X70_SHARED volatile unsigned int highlight_hidden;

/* These are render-only adapters. UI state, storage and capture snapshots
 * continue carrying 3. Only existing status selectors see Multi's value. */
long long highlight_status_value(unsigned int setting)
{
    long long value = overlay_setting_value_with_overrides(setting);
    return setting == HIGHLIGHT_PHOTOMETRY_SETTING
        && (value == 3 || (HIGHLIGHT_HAS_RAW_HIGHLIGHT && value == 4)) ? 0 : value;
}

unsigned int highlight_display_resource(unsigned int resource)
{
    /* Hidden, a saved HIGHLIGHT meters and shows as stock MULTI. */
    if (highlight_hidden) return resource;
    if (resource == X70_STOCK_BITMAP(0x51) && ov48_ui.value && ov48_ui.value->photometry == 3)
        return HIGHLIGHT_ICON_STATUS;
    if (resource == X70_STOCK_BITMAP(0x1ec) && overlay_menu_option194_matches(5))
        return HIGHLIGHT_ICON_PLAYBACK;
#if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    if (resource == X70_STOCK_BITMAP(0x51) && ov48_ui.value && ov48_ui.value->photometry == 4)
        return HIGHLIGHT_ICON_RAW_HIGHLIGHT_STATUS;
    if (resource == X70_STOCK_BITMAP(0x1ec) && overlay_menu_option194_matches(6))
        return HIGHLIGHT_ICON_RAW_HIGHLIGHT_PLAYBACK;
#endif
    return resource;
}

/* The copy lives in this helper's frame only for a remapped icon; other
 * packets tail-call the chain with no frame of ours left on UILIB's stack. */
static void __attribute__((noinline)) highlight_draw_remapped(const struct ov48_sprite *packet, unsigned int resource,
                                                              const struct FM_StockDisplayChain *next)
{
    struct ov48_sprite copy = *packet;
    copy.image_04 = resource;
    FM_StockDisplay_next(&copy, next);
}

static void highlight_draw_canvas_packet(void *source, const struct FM_StockDisplayChain *next)
{
    const struct ov48_sprite *packet = source;
    unsigned int resource = highlight_display_resource(packet->image_04);
    if (resource != (unsigned int)packet->image_04)
        highlight_draw_remapped(packet, resource, next);
    else FM_StockDisplay_next(source, next);
}
FM_STOCK_DISPLAY_FILTER(200, highlight_draw_canvas_packet);

/* The photo's metering is a session field whose offset differs by body (X70
 * +0x194, X-E2S +0x190), so only stock's own reader reads it. */
int highlight_playback_meter_matches(int expected)
{
    if (expected == 3 && overlay_menu_option194_matches(5)) return 1;
#if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    if (expected == 3 && overlay_menu_option194_matches(6)) return 1;
#endif
    return overlay_menu_option194_matches(expected);
}

/* The TIFF parser stores Make at raw metadata+0xbc, Model at +0xdc.
 * PlaybackExifMetadata starts 0x54 bytes into that record, as confirmed by
 * MeteringMode raw+0x340 becoming source+0x2ec in the importer. Bound every
 * read to the tags' fixed-size 32/128-byte storage. */
int highlight_is_own_source(const void *source)
{
    /* Importer record at the FRAME_MET hook: a real X70 JPEG in emulator
     * playback (2026-10-13) holds "FUJIFILM" at +0x65 and "X70" at +0x85
     * (the parser's 32-byte Make field precedes Model). The earlier
     * +0x68/+0x88 inference read "IFILM" and "". */
    const unsigned char *make = (const unsigned char *)source + 0x65;
    const char *model = (const char *)source + 0x85;
    return make[0]=='F' && make[1]=='U' && make[2]=='J' && make[3]=='I' &&
        make[4]=='F' && make[5]=='I' && make[6]=='L' && make[7]=='M' && make[8]==0 &&
        !strncmp(model, FM_CameraModel_name, 32);
}

const char *ui_name_mode_photometry(int value)
{
    switch (value) {
    case 0: return "MODE_PHOTOMETRY_MULTI";
    case 1: return "MODE_PHOTOMETRY_SPOT";
    case 2: return "MODE_PHOTOMETRY_AVERAGE";
    case 3: return "MODE_PHOTOMETRY_HIGHLIGHT";
    #if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    case 4: return "MODE_PHOTOMETRY_RAW_HIGHLIGHT";
    case 5: return "MODE_PHOTOMETRY_NUM";
#else
    case 4: return "MODE_PHOTOMETRY_NUM";
#endif
    default: return 0;
    }
}
FM_OVERRIDE(ui_name_mode_photometry);

const char *ui_name_bkup_photometry(int value)
{
    switch (value) {
    case 0: return "BKUP_PHOTOMETRY_MULTI";
    case 1: return "BKUP_PHOTOMETRY_SPOT";
    case 2: return "BKUP_PHOTOMETRY_AVERAGE";
    case 3: return "BKUP_PHOTOMETRY_HIGHLIGHT";
#if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    case 4: return "BKUP_PHOTOMETRY_RAW_HIGHLIGHT";
#endif
    default: return 0;
    }
}
FM_OVERRIDE(ui_name_bkup_photometry);

/* Stock PHOTOMETRY has three rows; HIGHLIGHT (and RAW HIGHLIGHT) follow
 * them while the feature is shown. */
extern unsigned int highlight_children[];

void FM_Exposure_offerHighlightPhotometry(bool offered)
{
    highlight_hidden = !offered;
    highlight_children[3 * 2] = offered ? 3 : X70_MENU_CHILD_END_KEY;
}

enum FM_AddedPhotometry FM_Exposure_requestedPhotometry(void)
{
    int cfg;
    /* A request taken with value 4 carries its mark from stock's own snapshot
     * (lib/metering), so only HIGHLIGHT is reported. */
    if (ui_setting_current_value(HIGHLIGHT_PHOTOMETRY_SETTING) != 3) return FM_ADDED_PHOTOMETRY_NONE;
    cfg = read_cfgdata_byte(0x6000);
    if (cfg >= 1 && cfg <= 3) return FM_ADDED_PHOTOMETRY_NONE;
    return FM_ADDED_PHOTOMETRY_HIGHLIGHT;
}
FM_CORE1_CODE(FM_Exposure_requestedPhotometry);
