#ifndef FM_METERING_STATE_H
#define FM_METERING_STATE_H

/* Native producer state only; offsets are checked for the selected target. */
unsigned int FM_metering_historyCursor(void);
unsigned int FM_metering_historyCount(void);
short FM_metering_primaryAverage(void);
const short *FM_metering_primarySamples(void);

#endif
