#ifndef FM_SETTINGS_PLATFORM_H
#define FM_SETTINGS_PLATFORM_H

/* What the settings engine asks of the camera. lib/settings/camera defines
 * these for every processor; a host test links it over a fake SD card.
 * Documents are named by their index in FM_settingsDocuments. */

#include <stdbool.h>
#include <stdint.h>

#include "../fm_settings.h"

/* ---- Files on the SD card ---------------------------------------------- */

enum FM_SettingsCardState {
    FM_SETTINGS_CARD_IDLE,
    FM_SETTINGS_CARD_BUSY,
    FM_SETTINGS_CARD_DONE,
    FM_SETTINGS_CARD_FAILED,
};

/* The document's one read or write, as it is now. */
struct FM_SettingsCardJob {
    enum FM_SettingsCardState state;
    int status, handle, length;
    /* writes_refused: the write's medium is another SD card's. interrupted: stock closed storage
     * meanwhile, which says nothing about the file. */
    bool writes_refused, interrupted;
};

struct FM_SettingsCardJob FM_SettingsCard_job(unsigned int document);
/* 0 when the request was issued. The buffer stays the job's until it ends. */
int FM_SettingsCard_read(unsigned int document, const char *name, char *text, int capacity);
/* `medium` is the SD card the document came from. */
/* `previous`: what the file holds now, put back if the SD card refuses the text; 0 when that is not known. */
int FM_SettingsCard_write(unsigned int document, FM_SettingsMedium medium, const char *name, char *text, int length,
                          const char *previous, int previous_length);
/* 1 while any request holds the SD card. Asking also runs what a request
 * recorded for this task. */
int FM_SettingsCard_busy(void);
int FM_SettingsCard_ready(void);
/* While a document's job is busy: runs what its request recorded for this task, on a body whose
 * requests are issued on another one. */
void FM_SettingsCard_poll(void);
/* Settings runs until a read that failed after its quick rereads is tried again, or 0 for never. */
int FM_SettingsCard_slowReread(void);
/* 1 while stock may still read or write a buffer of a request that ended by its time limit. */
int FM_SettingsCard_transferPending(void);
/* Zero while no SD card is identified. */
FM_SettingsMedium FM_SettingsCard_medium(void);
enum FM_SettingsCardMedium {
    FM_SETTINGS_CARD_HELD,
    FM_SETTINGS_CARD_CLOSED,            /* not usable now (a sleep); it may still be the same */
    FM_SETTINGS_CARD_OTHER,             /* another SD card, or changed contents */
};
enum FM_SettingsCardMedium FM_SettingsCard_check(FM_SettingsMedium medium);
/* The document's file, and what it holds: `text`, or while the file is replaced in place the start of
 * `text` followed by the rest of `previous`. lib/cardio compares it after stock closed storage
 * (fm_cardio_folder.h). Both texts stay unchanged until they are forgotten or replaced. */
void FM_SettingsCard_watch(unsigned int document, const char *name);
/* The settings answer this one: the SD card is the same, but nothing tells whether the file still is. */
void FM_SettingsCard_readAgain(unsigned int document);
void FM_SettingsCard_knowContent(unsigned int document, const char *text, int length, const char *previous,
                                 int previous_length);
void FM_SettingsCard_forgetContent(unsigned int document);
/* Advances with each new medium. `seen` does not sample. */
unsigned int FM_SettingsCard_epoch(void);
unsigned int FM_SettingsCard_epochSeen(void);

/* ---- When document work may run ---------------------------------------- */

/* The camera shows live view with nothing in progress, so a section may
 * change shooting settings and the SD card may be written. */
int FM_SettingsGate_idle(void);
#ifdef XPP_SETTINGS_LOOK_PERIOD_MS
int FM_SettingsGate_waits(void);
#endif
/* A page open in PLAY asked to save its own changes there; 0 on a body without such pages. */
int FM_SettingsGate_play(void);
int FM_SettingsGate_inPlay(void);
#if defined(XPP_SETTINGS_BUNDLE) || (defined(FM_SETTINGS_NAMED_DOCUMENTS) && defined(XPP_TARGET))
#define FM_SETTINGS_READ_IN_MENU 1
/* A document that changes no shooting setting (the recipes bundle, MYMENU.JSN) may be read
 * while a menu is open. */
int FM_SettingsGate_read(void);
#endif
/* 0 while a shot, a closing menu or a restarting REC needs the core. */
int FM_SettingsGate_begin(void);

/* ---- Starting and pacing ------------------------------------------------ */

/* Runs on the stock task that starts an owner, before it is registered. */
void FM_SettingsPlatform_prepare(void);
/* While `loading` answers 1, `run` is called faster than the usual period. */
void FM_SettingsPlatform_pace(int (*loading)(void), void (*run)(void));
#ifdef XPP_SETTINGS_SLICE
#define XPP_SETTINGS_SLICE_MS 10
/* One call of `run` after XPP_SETTINGS_SLICE_MS; 0 when it was armed. */
int FM_SettingsPlatform_slice(void (*run)(void));
#endif

/* ---- Memory --------------------------------------------------------------- */

/* For named documents, and on X-Processor 5 for every one (settings.c, SETTINGS_BORROWED_MEMORY). */
void *FM_SettingsPlatform_allocate(unsigned int bytes);
void FM_SettingsPlatform_release(void *block);

#endif
