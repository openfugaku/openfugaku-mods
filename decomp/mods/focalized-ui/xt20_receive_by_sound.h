#ifndef FOCALIZED_XT20_RECEIVE_BY_SOUND_H
#define FOCALIZED_XT20_RECEIVE_BY_SOUND_H

/* RECEIVE BY SOUND on the X-T20: the acoustic receiver's Focal page, opened
 * from the RECIPES page's row (recipes/xpp/menu.c). The receiver itself is
 * the acoustic modem lib's; the audio blocks are lib/audio-capture's;
 * the recipe decode, review rows and import are recipes/receive.c. */

#include <stdint.h>

struct Focal_Event;

/* 1 when this build can receive (the receiver, the audio source and the
 * recipes import are all linked). The RECIPES row is shown only then. */
int FM_ReceiveBySound_available(void);

/* Opens the page and starts the capture: 1 when this page took the row. */
int FM_ReceiveBySound_open(void);

/* IMPORT RECIPE: the same page with a SOUND | QR CODE switch (LEFT/RIGHT
 * while waiting). QR mode scans recipe share URLs through
 * recipe-qr-import's backend (FM_RecipeQrScan_*, linked weak); a recipe
 * from either source goes through the same review and import. */
enum {
    FM_RECIPE_IMPORT_NONE = -2,
    FM_RECIPE_IMPORT_SOUND = 0,
    FM_RECIPE_IMPORT_QR = 1,
};
/* 1 when this build can scan QR codes (backend and URL review linked). */
int FM_RecipeImport_qrAvailable(void);
/* Opens the page in `mode` (or switches an open page to it): 1 when taken. */
int FM_RecipeImport_open(int mode);
/* The same once Focal shows the open menu (a menu route's last press);
 * dropped when the menu closes first. */
int FM_RecipeImport_openWhenShown(int mode);
/* Focal's step: the pending open, with the menu open and Focal's page up. */
void Focalized_xt20ReceiveBySoundPending(int menu_open, int shown);

int Focalized_xt20ReceiveBySoundActive(void);
void Focalized_xt20ReceiveBySoundScreen(void);
/* A key while the page is open: 1 when the page took it. */
int Focalized_xt20ReceiveBySoundKey(const struct Focal_Event *event);
/* The page's state is dropped (menu closed, mode change, page reset). */
void Focalized_xt20ReceiveBySoundReset(void);

/* For the checks: what the page shows and what it has done. */
enum Focalized_XT20ReceivePhase {
    FOCALIZED_XT20_RECEIVE_CLOSED,
    FOCALIZED_XT20_RECEIVE_LISTENING,
    FOCALIZED_XT20_RECEIVE_SYNC,
    FOCALIZED_XT20_RECEIVE_RECEIVING,
    FOCALIZED_XT20_RECEIVE_FAILED,
    FOCALIZED_XT20_RECEIVE_REVIEW,
    FOCALIZED_XT20_RECEIVE_FLASH,
    FOCALIZED_XT20_RECEIVE_SONG,    /* song mode: the staff fills with notes */
    FOCALIZED_XT20_RECEIVE_LEARNED, /* song mode: the recipe-learned effect */
    FOCALIZED_XT20_RECEIVE_SCANNING, /* QR mode: the preview and reticle */
};
struct Focalized_XT20ReceiveProbe {
    unsigned int phase;      /* enum Focalized_XT20ReceivePhase */
    unsigned int open;       /* the page is up */
    unsigned int level;      /* the bar, percent */
    unsigned int progress;   /* the bar, percent */
    unsigned int rows;       /* the review's rows */
    unsigned int row_top;    /* the review's first visible row */
    unsigned int focused;    /* 0 IMPORT, 1 DISCARD */
    unsigned int starts, stops, imports, results, payloads;
    unsigned int passes, polls, feeds, keys, last_kind, last_direction, last_key;
    int filter;              /* FM_Input_keyFilterRegisterFeature's answer */
    int last_result;         /* the card op's last result */
    char name[64];           /* the reviewed recipe's name */
    char status[48];         /* the page's status line */
    int song_style;          /* AS_STYLE_* of the song being read, -1 none */
    unsigned int song_notes; /* notes on the staff */
    unsigned int songs;      /* songs that decoded */
    unsigned int full;       /* ultrasonic frames completed under a song */
    unsigned int full_used;  /* songs that took the frame's full recipe */
    unsigned int mode;       /* FM_RECIPE_IMPORT_SOUND or FM_RECIPE_IMPORT_QR */
    unsigned int switches;   /* mode switches on the open page */
    unsigned int qr_results; /* URLs the scanner returned */
    int qr_review;           /* recipes_receive_review_url's last answer */
    unsigned int areas;      /* times the area the scanner reads was new to the page */
};
extern volatile struct Focalized_XT20ReceiveProbe Focalized_xt20ReceiveProbe;

#endif
