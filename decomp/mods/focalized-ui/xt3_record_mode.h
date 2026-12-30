#ifndef FOCALIZED_XT3_RECORD_MODE_H
#define FOCALIZED_XT3_RECORD_MODE_H

/* Firmware-selected record-mode sync for the X-T3 menu tree
 * (xt3_record_mode.c on xt3-511, xt3_record_mode_none.c on other XP4 bodies). */
int Focalized_xt3RecordModeSync(void);
int Focalized_xt3RecordModePending(void);

#endif
