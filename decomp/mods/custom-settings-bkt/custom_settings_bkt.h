#ifndef FM_CUSTOM_SETTINGS_BKT_H
#define FM_CUSTOM_SETTINGS_BKT_H

#include "x70_settings.h"

#define FM_CUSTOM_SETTINGS_BKT_SLOTS 2

struct FM_CustomSettingsBkt_State {
    char file[FM_CUSTOM_SETTINGS_BKT_SLOTS][13];
    int index[FM_CUSTOM_SETTINGS_BKT_SLOTS];
    unsigned int generation;
    int ready;
};

/* The storage guide reads these fields by offset. */
typedef char FM_CustomSettingsBkt_layout[
    __builtin_offsetof(struct FM_CustomSettingsBkt_State, index) == 28 &&
    __builtin_offsetof(struct FM_CustomSettingsBkt_State, generation) == 36 &&
    __builtin_offsetof(struct FM_CustomSettingsBkt_State, ready) == 40 &&
    sizeof(struct FM_CustomSettingsBkt_State) == 44 ? 1 : -1];

struct recipes_file;
struct recipe;

extern struct FM_CustomSettingsBkt_State FM_customSettingsBkt_state;
extern struct x70_settings_file FM_customSettingsBkt_settings;

/* 1..2; -1 when the slot is empty, missing or hidden. */
int FM_customSettingsBkt_slot(int slot);
const struct recipes_file *FM_customSettingsBkt_slotFile(int slot);
int FM_customSettingsBkt_frameCount(void);
/* The slot developed as `frame` (0 is CURRENT SETTINGS, 1..2 a bracket slot
 * in order); 0 for CURRENT and -1 when the frame has no slot. */
int FM_customSettingsBkt_frameSlot(unsigned int frame);
const struct recipe *FM_customSettingsBkt_frameRecipe(unsigned int frame);
/* The applied settings snapshot and film for a filled slot, or 0/-1 until the
 * prefetch has decoded that slot's recipe. */
const unsigned char *FM_customSettingsBkt_slotSettings(int slot);
const struct recipe *FM_customSettingsBkt_slotRecipe(int slot);
int FM_customSettingsBkt_slotFilm(int slot);
/* The capture plan's frame count for the next shot: the number of JPEGs. */
unsigned int FM_customSettingsBkt_frames(void);
extern int FM_customSettingsBkt_drive;
extern int FM_customSettingsBkt_prefetched;
extern unsigned int FM_customSettingsBkt_slotStorage;
/* Lease or release the slot snapshot storage with the drive mode. */
void FM_customSettingsBkt_driveChanged(int active);
void FM_customSettingsBkt_resync(void);
int FM_customSettingsBkt_assign(int slot, const char *file);
int FM_customSettingsBkt_remove(int slot);

#endif
