#include "fm_hook.h"

extern volatile unsigned char ui_mode, ui_mode_pending;
extern volatile unsigned char uilib_clock_mark_active;
extern volatile unsigned int FM_XppStill_processing;
extern unsigned int dispatch_current_task(void);
extern void ui_request_uilib(unsigned int command, const void *data);

enum {
    MODE_REC = 3,
    MODE_PLAY = 4,
    MODE_SETUP_PLAY = 6,
    PRIMARY_SCREEN = 0x4000,
    SCREEN_CLOCK_MARK_ON = 0x5001,
    SCREEN_CLOCK_MARK_OFF = 0x5002,
    UI_LIB_CLOCK_MARK_ON = 0x904,
    UI_LIB_CLOCK_MARK_OFF = 0x905,
};

X70_SHARED static volatile unsigned int notice_owned;
static unsigned int sending;

int FM_XppStill_playbackWaitVisible(void)
{
    return notice_owned != 0;
}

/* Stock requests the REC blank-information screen once it has accepted PLAY.
 * The stock PLAY clock mark comes later, after comp releases the still. Start
 * the same animation for that extra wait and release it at the next screen
 * after REC-to-PLAY ends. The UI task owns both requests. */
void FM_XppStill_playbackWaitScreen(unsigned int request, unsigned int a1,
                                  unsigned int a2, unsigned int a3)
{
    unsigned int mode = ui_mode;
    unsigned int screen, waiting, show;
    (void)a1;
    (void)a2;
    (void)a3;
    if (mode < MODE_REC || mode > MODE_SETUP_PLAY ||
        dispatch_current_task() != FM_CAMERA_UI_TASK || sending)
        return;
    screen = *(const unsigned short *)request;
    if (screen == SCREEN_CLOCK_MARK_ON || screen == SCREEN_CLOCK_MARK_OFF) {
        notice_owned = 0;
        return;
    }
    if ((screen & 0xf000u) != PRIMARY_SCREEN)
        return;
    waiting = mode == MODE_REC && ui_mode_pending == MODE_PLAY;
    show = waiting && screen == XPP_SCREEN_OSD_OFF &&
           FM_XppStill_processing && !uilib_clock_mark_active;
    if ((!notice_owned && !show) || (notice_owned && waiting))
        return;
    notice_owned = show;
    sending = 1;
    ui_request_uilib(show ? UI_LIB_CLOCK_MARK_ON : UI_LIB_CLOCK_MARK_OFF, 0);
    sending = 0;
}

FM_HOOK_ENTRY_ARGS_OBSERVER(ui_screen_request_send, FM_XppStill_playbackWaitScreen,
                   FM_STOCK_WORD(ui_screen_request_send));
