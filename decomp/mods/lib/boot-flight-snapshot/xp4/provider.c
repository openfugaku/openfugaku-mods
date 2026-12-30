/* X-Processor 4 boot-flight snapshot provider (X-T30 2.01). The X70
 * UI/REC/SYS arrays, TCB tables and scheduler words are not mapped here,
 * so those fields stay zero (the recorder zeroes the record first) and
 * every record keeps the same 4096-byte ABI. Sample the located XP4
 * symbols instead: the current task id in header word 10 and machine 24
 * of the 165-entry UI transition table in word 11 (record_transition_state,
 * an alias of ui_current_operation_status), not a REC sample. Header
 * word 25 carries the XP4 layout value so the decoder reads words 10
 * and 11 as current task / UI transition state instead of guessing.
 * There are no boot checkpoints here: the X70 boot-request, configuration
 * and storage names have no located XP4 twins to hook, and the recorder's
 * FM boot events still bracket settings and screen-on. */
#include "../include/fm_flight_snapshot.h"

extern unsigned short record_transition_state[];
extern unsigned int dispatch_current_task(void);

void FM_FlightSnapshot_sample(struct FM_FlightSnapshot *out)
{
    out->header[FM_FLIGHT_LAYOUT_WORD] = FM_FLIGHT_LAYOUT_XP4;
    out->header[10] = dispatch_current_task();
    out->header[11] = record_transition_state[24];
}
