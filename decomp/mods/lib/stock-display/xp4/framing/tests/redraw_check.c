/* Host check: a changed framing asks stock for one redraw, in REC with no menu open. */
#include <assert.h>
#include "fm_event_host.h"
#include "fm_settings_changed.h"
#include "fm_stock_display_framing.h"

FM_EVENT_DEFINE(FM_SettingsChanged);

volatile unsigned char ui_mode = 3, menu_open, osd_overlay_redraw_flag;
extern volatile unsigned int framing_redraws;
static unsigned int presents, bright_frames;
static struct FM_StockDisplayFraming framing = {.aspect_width = 3, .aspect_height = 2, .stretch = 100};

void disp_osd_present_request(void) { ++presents; }
void bright_frame_refresh(void) { ++bright_frames; }
static void answer(const struct FM_StockDisplayFramingQuery *query)
{
    assert(!query->picker);
    *query->framing = framing;
}
FM_ON(FM_StockDisplayFramingQuery, answer);

static unsigned int redraws(void)
{
    const unsigned int before = framing_redraws;
    osd_overlay_redraw_flag = 0;
    FM_SettingsChanged_emit(&(struct FM_SettingsChanged){0});
    assert(presents == framing_redraws && bright_frames == framing_redraws);
    assert(osd_overlay_redraw_flag == (framing_redraws != before));
    return framing_redraws - before;
}

int main(void)
{
    (void)redraws();
    assert(redraws() == 0);                         /* another section's change */
    framing.framed = true, framing.aspect_width = 65, framing.aspect_height = 24;
    assert(redraws() == 1 && redraws() == 0);
    framing.outside = FM_STOCK_DISPLAY_OUTSIDE_LINE;
    assert(redraws() == 1);
    framing.guided = true, framing.guide = FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO;
    assert(redraws() == 1);
    framing.stretch = 133;
    assert(redraws() == 1);
    menu_open = 1, framing.stretch = 150;           /* closing the menu redraws */
    assert(redraws() == 0);
    menu_open = 0;
    assert(redraws() == 0);
    ui_mode = 4, framing.stretch = 200;
    assert(redraws() == 0);
    return 0;
}
