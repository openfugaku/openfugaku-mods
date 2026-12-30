#ifndef FOCALIZED_XP5_STYLE_H
#define FOCALIZED_XP5_STYLE_H

/* MENU STYLE and the way to stock's own menu on X-Processor 5 bodies
 * (style.c): which menu MENU/OK opens, and stock's menu opened once for the
 * app. Every function runs on stock's UI task. */
#include <stdint.h>

/* The camera part's first display update (camera.c): start the style's
 * settings section and watch MENU/OK. */
void Focalized_xp5StyleStart(void);
/* 1 while MENU STYLE is FUJIMOD (the default, and what a missing or
 * unreadable SD card file means). */
int Focalized_xp5StyleFujimod(void);
/* 1 once the saved style was read or cannot be (no SD card, a damaged
 * file), 0 before. */
int Focalized_xp5StyleKnown(void);
/* A MENU/OK press (at_rest: at the shooting display at rest): 1 when the
 * app opens on it, 0 when stock gets it (elsewhere, the camera set to
 * movies, MENU STYLE STOCK, the saved style not read yet, the press posted
 * for stock, or an app that cannot open now). */
int Focalized_xp5MenuKeyOpens(int at_rest);
/* The session's frame step (session.c's Focalized_stepStyle). */
void Focalized_xp5StyleStep(void);
/* Stock's menu for once, by the STOCK MENU path: the app closes, and one
 * MENU/OK goes to stock once the user's key is up (the handoff of a row
 * stock draws itself, session.c). */
void Focalized_xp5StockMenuAsk(void);
/* The app opens on a MENU/OK press (style.c): stock's remembered menu
 * position from before the last handoff is put back (session.c). */
void Focalized_xp5HandoffRestore(void);

/* For checks and emulator runs. */
struct Focalized_Xp5StyleState {
    /* 1 FUJIMOD, 0 STOCK: what MENU/OK opens. */
    uint32_t fujimod;
    /* x70_settings_start's answer (0x7fffffff before it ran), the section's
     * decodes, and the task each ran on (FM_Tasks_current; 0 unknown). */
    int32_t start_status;
    uint32_t start_task, decodes, decode_task, encodes, encode_task;
    /* MENU/OK presses at the shooting display: the app opened, stock got
     * them, and why stock got them. */
    uint32_t opened, to_stock;
    uint32_t elsewhere, style_stock, not_loaded, posted_press, unregistered, standby, display, storage;
    /* Stock's menu asked for by the app (STOCK MENU, MENU STYLE set to
     * STOCK inside the app, an entry that failed after it took the key),
     * posted to stock, and posts refused. */
    uint32_t stock_menu_asked, stock_menu_posted, stock_menu_refused, late_failures;
    /* MENU/OK presses stock got because the camera was set to movies. */
    uint32_t movie;
    /* MENU/OK presses stock got because the camera's language is one the
     * app cannot draw (Focalized_xp5ComplexScript). */
    uint32_t complex_script;
};
extern struct Focalized_Xp5StyleState Focalized_xp5StyleState;

/* The FUJIMOD page (features.c): at the camera part's first display update,
 * stock's FUJIMOD entry is configured with the projection (MENU STYLE kept
 * whatever else is linked), and a feature mod's saved hidden set is read. */
void Focalized_xp5FeaturesStart(void);
struct Focalized_Xp5FeaturesState {
    /* FM_MenuStock_configureWith's answer (0x7fffffff before it ran; 0 the
     * projection is stock's FUJIMOD entry, 1 stock had configured before),
     * the features linked, and SHOW/HIDE rows changed in the app. */
    int32_t configure_result;
    uint32_t features, changes;
};
extern struct Focalized_Xp5FeaturesState Focalized_xp5FeaturesState;

#endif
