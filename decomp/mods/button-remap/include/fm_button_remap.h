/* Button Remap (Feature 2): intercept AE-L (event 8226) in live view and rewrite it to
 * Movie REC (event 44) through the XP4 UI event-delivery filter (ui_next_event). */
#ifndef FM_BUTTON_REMAP_H
#define FM_BUTTON_REMAP_H

enum FM_ButtonRemap_Action {
    FM_BUTTON_REMAP_DEFAULT = 0,
    FM_BUTTON_REMAP_MOVIE_REC = 1,
    FM_BUTTON_REMAP_ACTION_COUNT = 2
};

/* Stock Fujifilm XP4 UI key event codes (control-ids.generated.json / facts.json). */
#define FM_KEY_AE_LOCK 8226u   /* 0x2022 */
#define FM_KEY_MOVIE_REC 44u   /* 0x002c */

/* Observable state for emulator walkthroughs and host tests. */
struct FM_ButtonRemap_Probe {
    unsigned int registered;
    unsigned int press_rewrites;
    unsigned int release_consumes;   /* keys/runtime.c: repeats and releases kept from stock */
    unsigned int passthrough_ael;
    unsigned int last_code;
    unsigned int last_phase;
    int last_result;
};

extern volatile struct FM_ButtonRemap_Probe FM_buttonRemapProbe;

/* The AE-L setting; a menu row writes it, then reports settingsChanged. */
extern volatile int FM_buttonRemapAeLock;

/* Settings getters and setters (persisted in FUJIMOD/SETTINGS.JSN section "button_remap"). */
unsigned int FM_ButtonRemap_aeLock(void);
void FM_ButtonRemap_setAeLock(unsigned int action);

/* Restore all remapped buttons to stock defaults. */
void FM_ButtonRemap_restoreDefaults(void);

/* Internal hooks between settings, core filter, and platform runtime. */
void FM_ButtonRemap_settingsChanged(void);
/* 1 while an AE-L press becomes movie record; `shooting` while the camera shows
 * the shooting display. */
int FM_ButtonRemap_remaps(int shooting, int menu_open, int focal_open, int feature_hidden);
int FM_ButtonRemap_filterEvent(unsigned int code, unsigned int phase,
                               int ui_mode, int menu_open, int focal_open,
                               int feature_hidden);

#endif
