/* Stock's MENU key entry for the X-T3 shooting screen, run for the Focal page. The key filter
 * consumes MENU and BACK, so the stock UI state function (0x01b6a8a4, event 0x8029) never runs the
 * actions that cancel the camera's AF/tracking request and release the half-press lock keep. With
 * them skipped, AF tracking goes on under the page and its frame is drawn over it. The calls and
 * their order are those of the stock branch. */
#include "xt3_stock_menu_entry.h"

extern unsigned int setp_get(unsigned int setting, unsigned int index);
extern void ui_af_api_cancel(unsigned int request);
extern void ui_s1_lock_keep_release(void);
extern volatile unsigned char ui_af_gate_flag;
extern volatile unsigned int ui_af_gate_count;
extern volatile unsigned char input_record_mode;

/* The setting, its two gated values and the record mode stock's branch compares. The defaults are
 * X-T3 5.11's (UI_SETP_PCSHOOT_MODE 0xf0, values 1 and 2, mode 0x2c); another body's target gives its
 * own. X-S10 3.11: 0x01ecfc84..0x01ecfcf8 reads setting 0x1a8, takes 2 and 3, and compares 0x2d. */
#ifndef FOCAL_XT3_AF_GATE_SETTING
#define FOCAL_XT3_AF_GATE_SETTING 0xf0u
#define FOCAL_XT3_AF_GATE_VALUE_FIRST 1u
#define FOCAL_XT3_AF_GATE_VALUE_LAST 2u
#define FOCAL_XT3_AF_GATE_RECORD_MODE 0x2cu
#endif

void Focalized_xt3StockMenuEntry(void)
{
    unsigned int gated = setp_get(FOCAL_XT3_AF_GATE_SETTING, 0);
    unsigned int count = ui_af_gate_count;
    /* Stock skips the cancel only under the gate, and under it only for a count of two or more. */
    if (gated >= FOCAL_XT3_AF_GATE_VALUE_FIRST && gated <= FOCAL_XT3_AF_GATE_VALUE_LAST &&
        ui_af_gate_flag == 1u && input_record_mode == FOCAL_XT3_AF_GATE_RECORD_MODE && count != 0u) {
        if (count < 2u) ui_af_api_cancel(0);
    } else {
        ui_af_api_cancel(0);
    }
    ui_s1_lock_keep_release();
}
