#include "FM_metering_state.h"
#include "metering_readers.generated.h"
extern unsigned char FM_metering_runtime[] __asm__("processor_runtime");
unsigned int FM_metering_historyCursor(void) { return FM_metering_runtime[FM_METERING_CURSOR_OFFSET]; }
unsigned int FM_metering_historyCount(void) { return FM_metering_runtime[FM_METERING_COUNT_OFFSET]; }
short FM_metering_primaryAverage(void) { return *(const short *)(FM_metering_runtime + FM_METERING_PRIMARY_AVERAGE_OFFSET); }
const short *FM_metering_primarySamples(void) { return *(const short *const *)(FM_metering_runtime + FM_METERING_PRIMARY_SAMPLES_OFFSET); }
