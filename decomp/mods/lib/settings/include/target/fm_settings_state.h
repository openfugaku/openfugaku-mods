#ifndef FM_SETTINGS_STATE_H
#define FM_SETTINGS_STATE_H

/* The engine's shared state. lib/settings/camera places it: a document is
 * read by the tasks that request saves, and its text is a DMA buffer. */

#define FM_SETTINGS_PART
#include "fm_critical_sections.h"
#include "../x70_settings.h"

#define FM_SETTINGS_DOCUMENT_BYTES X70_SETTINGS_DOCUMENT_BYTES

#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#define NAMED_DOCUMENT_COUNT 1
#else
#define NAMED_DOCUMENT_COUNT 0
#endif
#ifdef XPP_SETTINGS_BUNDLE
/* Target switch (x100f-212): FUJIMOD\RECIPES.JSN, the recipes bundle (recipes/xpp). Its text and
 * write source are BUNDLE_CAPACITY each; everything else is the SETTINGS.JSN protocol. */
#define BUNDLE_CAPACITY 65536
#define BUNDLE_OUTPUT BUNDLE_CAPACITY
#define BUILTIN_DOCUMENTS 3
#else
#define BUILTIN_DOCUMENTS 2
#endif
#define DOCUMENTS (BUILTIN_DOCUMENTS + NAMED_DOCUMENT_COUNT)

/* One bit per registered owner (runtime file index): a save's dropped owners. Wider than 32 bits when
 * there are more owners, so no owner's bit is lost (a shift past the mask's width is undefined, and on
 * ARM it drops the bit: a section that did not fit was reported as saved). */
#if X70_SETTINGS_MAX_FILES > 32
typedef unsigned long long owner_mask;
#else
typedef unsigned int owner_mask;
#endif
_Static_assert(X70_SETTINGS_MAX_FILES <= 8 * sizeof(owner_mask), "an owner bit per registered file");
struct document {
    int state,length,valid,watchdog,error,load_error;
    /* size: bytes of the file on the card (a shorter save pads to it, so the
     * write never shortens the file). exact: the text is exactly the file's
     * bytes (as read, or as written by the last save).
     * read_complete: the current read already supplied the document.
     * dropped: owners (bits) whose section could not be written by the last
     * save; full: one of them for lack of room. */
    int size,exact,read_complete,full;owner_mask dropped, capacity_failed;
    FM_SettingsMedium medium;
    /* removed: the card left while a job was in flight; its result belongs
     * to that card. reload: the next load replaces another card's values. */
    int removed,reload;
    /* A failed card read is reread after a growing delay (settings ticks). */
    int read_retries,read_delay,rereading;
    int read_in_play;    /* the text was read in PLAY (apply_now) */
    owner_mask refresh_owners;
    int refresh_result;
    /* cardio media epoch of the card the text was read from. */
    unsigned int epoch;
    unsigned int load_sequence, save_sequence;
    /* A save of an oversized document would lose the end of the file. */
    int partial,salvaged;
    /* Already reported for this document, so it is reported once: a failed save
     * (until a save works), sections lost to damage (until the file is saved).
     * Another SD card starts over. */
    int save_reported,loss_reported;
    unsigned int captured[X70_SETTINGS_MAX_FILES];
    char *text;
#ifdef XPP_SETTINGS_BUNDLE
    /* A whole document (RECIPES.JSN): one owner decodes and encodes the entire text, held in
     * this larger buffer; the read, the write, the timer and the idle gate are the documents'.
     * is_whole marks that document (its buffer may be on the heap, and absent). */
    char *whole;int is_whole;
#endif
};

extern struct document FM_settingsDocuments[DOCUMENTS];
#ifdef XPP_SETTINGS_SLICE
/* What settings.c keeps per document while it works in slices. Beside struct document and not in it, so a
 * switch never moves the document's fields.
 * Each owner's section in the document's text (runtime file index i), found by one parse of the
 * document (x70_json_sections) when it is loaded: bit i of current says section i is. encoding: this
 * tick's encode of the whole document asked for another call (-16). */
struct document_slices {
    owner_mask current;
    int status[X70_SETTINGS_MAX_FILES],start[X70_SETTINGS_MAX_FILES],size[X70_SETTINGS_MAX_FILES];
    int encoding;
};
extern struct document_slices FM_settingsSlices[DOCUMENTS];
#endif
/* What a save writes from. X-Processor 5 has none: it takes one from stock's heap while a save is pending. */
extern char FM_settingsOutput[FM_SETTINGS_DOCUMENT_BYTES];
extern FM_CriticalLock FM_settingsTicketLock;
#ifdef XPP_SETTINGS_BUNDLE
#ifdef XPP_SETTINGS_BUNDLE_HEAP
extern char *bundle_text, *bundle_output;
#else
extern char bundle_text[BUNDLE_CAPACITY], bundle_output[BUNDLE_OUTPUT];
#endif
#endif

#endif
