/* SAVE DATA SET-UP preferences, section save_data of SETTINGS.JSN. */
#ifndef X70_SAVE_DATA_H
#define X70_SAVE_DATA_H
#include "x70_settings.h"
extern volatile int save_data_date_folders;
extern volatile int save_data_date_card_name;
extern volatile int save_data_raw_crop_file;
extern volatile int FM_recAutoSend;
extern struct x70_settings_file save_data_settings;
/* Menu changed callbacks retain edits made before the first settings load. */
void FM_saveData_dateFoldersChanged(int);
void FM_saveData_dateCardNameChanged(int);
void FM_saveData_rawCropFileChanged(int);
void FM_saveData_recAutoSendChanged(int);
#endif
