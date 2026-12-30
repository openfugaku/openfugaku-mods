/* A mod-owned value kept beside XP4 stock banks in SETTINGS.JSN.
 * Native saves stage values before the edit tail and publish them only
 * after confirmed stock completion. X-T3 restores unstamped extras by bank
 * number because the stock journal can skip an unchanged native save. */
#ifndef FM_CUSTOM_EXTRA_H
#define FM_CUSTOM_EXTRA_H

#include "fm_event.h"

#include <stdbool.h>

/* Maximum registered values. Legacy records include unknown keys. */
#ifndef FM_CUSTOM_EXTRAS_MAX
#define FM_CUSTOM_EXTRAS_MAX 20
#endif
#define FM_CUSTOM_SLOTS 7

struct FM_CustomExtra {
    const char *key;        /* unique settings key, lowercase snake_case */
    int fallback;           /* the value of a slot never saved with it, and after defaults */
    int (*get)(void);       /* the live value */
    void (*set)(int);       /* set the live value, as the mod's own menu row would */
    unsigned int stock;     /* the stock setting (setp_apply_row's property) whose choices this value
                             * adds to, so that choosing a stock one ends it; 0 for a setting of its own */
    /* In place of get and set, for one owner of several records: given this record. */
    int (*read)(const struct FM_CustomExtra *);
    void (*write)(const struct FM_CustomExtra *, int);
};

/* Registers the value at FM_BootScreenOn, before the settings document is read; the mod lists
 * "event" in its libs. Name the struct, then enroll it:
 *     static const struct FM_CustomExtra clarity_extra = {"clarity", 0, get, set};
 *     FM_CUSTOM_EXTRA_ENROLL(clarity_extra); */
void FM_CustomExtras_register(const struct FM_CustomExtra *extra);
#define FM_CUSTOM_EXTRA_ENROLL(name) \
    static void name##_enroll(void) { FM_CustomExtras_register(&(name)); } \
    FM_ON(FM_BootScreenOn, name##_enroll)

/* Emitted on the UI task by the stock-recall hook after stock's recall has finished and this
 * library has applied the slot's values: the one place a mod learns that a custom setting was
 * recalled (a second entry hook on custom_setting_recall would conflict with this library's).
 * slot is custom_setting_recall's argument: 0..6 for C1..C7, 7 for none. Handlers run inline
 * and do bounded work; what they change is part of the recall. */
/* Puts back the live values the last edit open (EDIT/SAVE CUSTOM SETTING > CUSTOM n) replaced
 * with its slot's; nothing before the first. UI task. */
void FM_CustomExtrasRestoreEditOpening(void);

struct FM_CustomSettingRecalled { int slot; };
FM_EVENT(FM_CustomSettingRecalled, FM_EVENT_TASK, "emitter locks", 0, 0);

/* Runs work that the recall of slot started and its handler could not finish (a file read from the SD
 * card), still as part of that recall: what it changes is slot's, not a change the user made for BASE.
 * False, and work does not run, when another slot or BASE has been selected since. On the UI task. */
bool FM_CustomExtras_finishRecall(int slot, void (*work)(void));

#endif
