/* X-Processor 4: the REC screen follows a change of the framing (the proportion, what is outside it,
 * the guide, the stretch), whatever changed it: a menu row, a button or the X-Pro3's rear dial.
 * Stock presents the REC screen only when its own drawing changes, so a change made on the shooting
 * screen stayed unseen until another control caused a redraw (X-Pro3 camera, 2026-12-04, rear dial;
 * X-T3 5.11 emulator, 2026-12-09, a button step: the rear screen frame sequence did not move for
 * 4e9 instructions). The requests, each only posting work to stock:
 *   - disp_osd_present_request (target symbol; X-T3 5.11 0x10da3b8, X-Pro3 2.00 0x10f5790): one stock
 *     OSD pass, where framing.c and guides.c draw.
 *   - osd_overlay_redraw_flag (XP4_OSD_OVERLAY_REDRAW; X-Pro3 2.00, byte [0x19c5a98 + 0x9f5]): the
 *     overlay's OSD cycle 0x38fac44 -> 0x38fab2c asks for a full redraw (0x1125b08 mode 3, the OSD
 *     layer cleared and drawn again) when it is set. 45x (#2103, card 45w) sets it after every aspect
 *     change. Rear LCD and EVF follow on the camera.
 *   - bright_frame_refresh (XP4_OVF_BRIGHT_FRAME; X-Pro3 2.00 0x1ff6174): stock's OVF bright frame
 *     refresh on a lens change. The OVF frame layer (0x358b014) draws a stored frame
 *     ([0x18705d4] + 0x18a4 / 0x18bc / 0x18d4) that only 0x1fe45b0 recomputes (through
 *     bright_frame_project, reshaped by lib/picture-shape/xp4/bright-frame); this runs it and posts UI
 *     event 0x8043. The OVF follows on the camera.
 * Only in REC with no menu open, where the framing draws: closing a menu redraws the REC screen. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_settings_changed.h"
#include "../../include/fm_stock_display_framing.h"

/* Target symbols: the native UI mode (3 REC) and the menu-open byte. */
extern volatile unsigned char ui_mode, menu_open;
extern void disp_osd_present_request(void);
#ifdef XP4_OSD_OVERLAY_REDRAW
extern volatile unsigned char osd_overlay_redraw_flag;
#endif
#ifdef XP4_OVF_BRIGHT_FRAME
extern void bright_frame_refresh(void);
#endif

enum { UI_REC = 3 };

/* Redraws asked for (for tests and the emulator). */
X70_SHARED volatile unsigned int framing_redraws;

static struct FM_StockDisplayFraming drawn;

static bool same(const struct FM_StockDisplayFraming *a, const struct FM_StockDisplayFraming *b)
{
    return a->framed == b->framed && a->guided == b->guided && a->guide == b->guide &&
        a->outside == b->outside && a->aspect_width == b->aspect_width &&
        a->aspect_height == b->aspect_height && a->stretch == b->stretch;
}

/* A feature asks for its settings to be saved once a new value can be read, and settings read from
 * the SD card are published the same way. Most of these change no framing. */
static void framing_settings_changed(const struct FM_SettingsChanged *change)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    (void)change;
    if (same(&framing, &drawn)) return;
    drawn = framing;
    if (ui_mode != UI_REC || menu_open) return;
#ifdef XP4_OSD_OVERLAY_REDRAW
    osd_overlay_redraw_flag = 1;
#endif
    disp_osd_present_request();
#ifdef XP4_OVF_BRIGHT_FRAME
    bright_frame_refresh();
#endif
    ++framing_redraws;
}
FM_ON(FM_SettingsChanged, framing_settings_changed);
