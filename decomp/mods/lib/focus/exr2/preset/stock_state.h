/* The stock UI state the preset reads, at each body's own place. */
#ifndef FM_FOCUS_EXR2_STOCK_STATE_H
#define FM_FOCUS_EXR2_STOCK_STATE_H

#include "native_state_target.h"

/* ui_input_settings.focus_mode and disp_mode, frame_policy's UI mode and the
 * C_REC machine index sit at per-body offsets: X70 +0x54/+0xf0, +0xce08 and 70;
 * X100T +0x50/+0xe4, +0xbd3c and 74. native_state_target.h locates them from
 * the stock accessors. The record mode is at +0 on every body. */
#define SNAP_FOCUS_MODE() (*(const volatile int *)FUJIMOD_NATIVE_FOCUS_ADDRESS)       /* 0 = MF */
#define SNAP_DISPLAY_MODE() (*(const volatile int *)FUJIMOD_NATIVE_DISPLAY_ADDRESS)
#define SNAP_UI_MODE() ((unsigned int)FUJIMOD_NATIVE_MODE())                          /* 3 = REC */
#define SNAP_REC_STATE() READ(ui_current_operation_status[FUJIMOD_NATIVE_CREC_INDEX])

#endif
