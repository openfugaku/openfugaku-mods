/* Actions completed by calling stock's routines directly, so GL does not walk
 * stock's screens. Each function runs on the UI task, from GL's frame step (the
 * key-packet read), and refuses (returns FOCALIZED_DIRECT_REFUSED, changing
 * nothing) when its precondition does not hold. The body's implementation
 * names the stock routines; the emulator checks in tests/test_stock_*_direct.py
 * compare each against stock's own key path. */
#ifndef FOCALIZED_DIRECT_ACTIONS_H
#define FOCALIZED_DIRECT_ACTIONS_H

enum Focalized_DirectStatus {
    FOCALIZED_DIRECT_REFUSED = 0,  /* precondition failed; nothing was called */
    FOCALIZED_DIRECT_DONE = 1,     /* the stock routine was called */
    FOCALIZED_DIRECT_PENDING = 2,  /* a first step ran; call again from a later frame */
    FOCALIZED_DIRECT_DECLINED = 3, /* stock's own path ran and declined: it opened nothing */
};

/* An operation GL's confirmation completes. */
enum Focalized_DirectConfirmation {
    FOCALIZED_DIRECT_FORMAT,
    FOCALIZED_DIRECT_RESET_WIRELESS,
    FOCALIZED_DIRECT_ERASE_ALL,        /* every frame on the card */
    FOCALIZED_DIRECT_PROTECT_ALL,      /* PROTECT > SET ALL */
    FOCALIZED_DIRECT_UNPROTECT_ALL,    /* PROTECT > RESET ALL */
    FOCALIZED_DIRECT_RED_EYE,          /* RED EYE REMOVAL of the frame playback shows */
};

enum Focalized_DirectMove { FOCALIZED_DIRECT_LEFT, FOCALIZED_DIRECT_RIGHT, FOCALIZED_DIRECT_UP, FOCALIZED_DIRECT_DOWN };

/* A stock screen GL opens by stock's own request from the shooting display,
 * after GL and stock's menu have closed. */
enum Focalized_DirectOpening {
    FOCALIZED_DIRECT_OPENING_NONE,
    FOCALIZED_DIRECT_OPENING_FOCUS_AREA,   /* AUTOFOCUS SETTING > FOCUS AREA's grid */
    FOCALIZED_DIRECT_OPENING_WIRELESS,
    FOCALIZED_DIRECT_OPENING_PC_SAVE_SETUP,
    FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK,
    FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_ROUTER,
    FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_SSID,
    FOCALIZED_DIRECT_OPENING_INSTAX,
};

static inline int Focalized_directPcSetup(enum Focalized_DirectOpening opening)
{
    return opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_SETUP ||
        opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_ROUTER ||
        opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_SSID;
}

struct x70_menu_node;

/* The frame stock's playback display shows. */
enum Focalized_DirectFrame {
    FOCALIZED_DIRECT_FRAME_PREVIOUS,
    FOCALIZED_DIRECT_FRAME_NEXT,
    FOCALIZED_DIRECT_FRAME_ERASE,    /* refused on a protected frame; the next frame shows */
    FOCALIZED_DIRECT_FRAME_PROTECT,  /* protects or unprotects it; the next frame shows */
};
struct Focalized_PlaybackFrames {
    unsigned int index, count;   /* the shown frame, from 0 */
    unsigned char protected_frame;
    unsigned char busy;          /* a playback operation runs: stock takes no change */
};

/* LCD BRIGHTNESS (0x35) and COLOR (0x38) slider, with no stock screen open.
 * Levels are stock's 0..10 with 5 at the center. Refused for another setting
 * or level, or while a recording parameter change is pending. The caller keeps
 * the entry level it read. */
int Focalized_directSliderStep(unsigned int setting, unsigned int level);
/* Applies `level` (the stepped level to accept, the entry level to cancel) and
 * commits it as stock's OK does (saved image and backup). Same refusals. */
int Focalized_directSliderFinish(unsigned int setting, unsigned int level);

/* A live picker row or shift axis: stock's focus apply (machine 28) of `key`
 * to `setting`. Refused, calling nothing, outside REC or while a recording
 * parameter change is pending (at most one apply per frame). */
int Focalized_directLiveApply(unsigned int setting, unsigned int key);
int Focalized_directFnCycle(unsigned int setting, unsigned int key, unsigned int role);

/* Performs an accepted operation; a canceled one needs no call. The SET-UP
 * operations need stock in REC, the playback ones (ERASE ALL, SET ALL,
 * RESET ALL, RED EYE) playback (GL's menu open over either, or closed).
 * Refused while a recording parameter change is pending, as stock's handlers
 * refuse, and RED EYE when stock cannot detect the frame
 * (Focalized_directRedEyeDetectable). */
int Focalized_directConfirm(enum Focalized_DirectConfirmation operation);

/* Whether stock can remove red-eye from the frame playback shows: its file
 * records faces and a fired flash. Stock asks REMOVAL OK? only then, and
 * shows CANNOT DETECT otherwise. */
int Focalized_directRedEyeDetectable(void);

/* Change the aspect ratio of HDMI Playback with its stock cursor closed. */
int Focalized_directPlaybackAspect(unsigned int key);

/* Q grid focus (events 0x48..0x4b on node 0xad). Precondition: stock's Q
 * controller is active. */
int Focalized_directQMove(enum Focalized_DirectMove direction);
/* Opens stock's Q from the shooting display and leaves it live for Q's app,
 * by the execution request stock's short-press release runs (Q's node, the
 * REC executor). A press held past stock's 1.5 s timer instead posts
 * FOCALIZED_UI_EVENT_Q_HOLD, whose stock handler opens stock's own Q editor;
 * GL takes that event and calls this in its place. REFUSED when stock does
 * not show the shooting display, a recording-parameter change is pending,
 * the Q button is a function key, or the executor declines. */
int Focalized_directQOpen(void);
/* Q value change on the tile stock's Q cursor holds, as stock's dial step
 * (direction > 0 the next value). Stock's Q must stay live: its value handler
 * faults with Q closed. REFUSED when stock is not in Q or its pending-change
 * gate declines. */
int Focalized_directQAdjust(int direction);
/* Leaves Q for REC as a short Q press does, committing Q's transaction.
 * REFUSED when stock is not in Q or its pending-change gate declines. */
int Focalized_directQClose(void);

/* Interval timer START, stock's OK on its waiting-time page, after GL's
 * editors wrote the interval settings. Stock leaves its menu for REC and
 * arms the deadline from its own REC start messages. Precondition: stock's
 * context is REC or its shooting menu. REFUSED when its pending-change gate
 * or executor declined; nothing is left started then. */
int Focalized_directIntervalStart(void);

/* Playback (GL's menu open over it, or closed): the shown frame, its
 * protection and the frame count. 0 outside playback. */
int Focalized_directFramesRead(struct Focalized_PlaybackFrames *out);
/* Steps to, erases or protects the shown frame, as LEFT, RIGHT and stock's
 * ERASE and PROTECT FRAME dialogs do. Refused outside playback, while a
 * playback operation runs, and (ERASE) on a protected frame. */
int Focalized_DirectFrame(enum Focalized_DirectFrame operation);
/* Delivers a later playback dispatch while a frame operation is in flight. */
int Focalized_DirectFrame_progress(void);

/* Rebuilds the record settings snapshot after a SET-UP write made while stock
 * stays in REC: ui_apply_record_mode_settings(ui_input_settings.record_mode, 1)
 * (0x009112e4), which stock's category return reaches through
 * ui_refresh_record_settings_for_changed_mode (0x009118bc). Refused unless
 * stock's context is REC, or while a recording-parameter change is pending
 * (ui_record_parameter_has_pending_change(0x56), the gate at 0x00fd957c). */
int Focalized_directRecordSettingsRefresh(void);

/* Request the native REC/SET-UP mode change. Stock completes it asynchronously.
 * menu_destination is true when an intentional native menu session owns it. */
enum Focalized_DirectRoot {
    FOCALIZED_DIRECT_ROOT_SHOOTING,
    FOCALIZED_DIRECT_ROOT_SETUP,
    FOCALIZED_DIRECT_ROOT_PLAYBACK,
};
int Focalized_directRootMode(enum Focalized_DirectRoot root, int menu_destination);

/* Opens a stock screen the way stock's Fn function does from REC with no menu
 * open (ui_u_dispatch_record_operation565, selector case 0xe), with its
 * eligibility: nothing while an interval timer shooting runs
 * (UI_SETP_INTERVAL_STATUS 1); in the multi-mode focus group, the current
 * focus area's eligibility check, in manual focus the fixed area's. When
 * the dispatcher's key is function-assigned (ui_key_is_function_assigned),
 * stock starts its direction refresh instead and opens nothing: GL makes
 * the same calls and returns DECLINED. Otherwise ui_request_execution_89()
 * (UI_EXE_REC_AF_AREA_START) or _8e() (UI_EXE_REC_MF_AREA_START), then the
 * REC executor: DONE. Refused unless stock shows the shooting display, or
 * while a recording parameter change is pending. Stock returns to the
 * shooting display from the grid on OK or BACK. */
int Focalized_directOpen(enum Focalized_DirectOpening opening);

/* CUSTOM WB uses Fuji's REC controller and measurement screen. */
int Focalized_directCustomWbOpen(void);
int Focalized_directCustomWbAnswer(int accept);
int Focalized_directCustomWbClose(void);

#endif
